#include <kernel.h>

#define STACK_SIZE (16 * 1024)

extern void switch_context(u32 *old_esp, u32 new_esp);

static task_t tasks[TASK_MAX];
static u32 task_count;
u32 ticks;
u32 next_pid = 1;
task_t *current_task;

static task_t boot_task;

static const char *state_name(u32 s)
{
    switch (s) {
    case TASK_RUNNING: return "running";
    case TASK_READY: return "ready";
    case TASK_SLEEPING: return "sleep";
    default: return "dead";
    }
}

static void idle_entry(void)
{
    for (;;) hlt();
}

static void task_trampoline(task_t *t)
{
    current_task = t;
    t->state = TASK_RUNNING;
    sti();
    t->entry();
    task_exit();
}

task_t *task_create(void (*entry)(void), const char *name)
{
    if (task_count >= TASK_MAX) return NULL;
    task_t *t = &tasks[task_count++];
    memset(t, 0, sizeof(*t));
    t->pid = next_pid++;
    t->entry = entry;
    t->state = TASK_READY;
    strncpy(t->name, name, sizeof(t->name) - 1);

    u32 stack = (u32)kmalloc(STACK_SIZE);
    if (!stack) panic("task_create: out of heap for stack");
    t->stack_base = stack;
    u32 *sp = (u32 *)(stack + STACK_SIZE - 16);
    *--sp = (u32)t;                    /* argument: [esp+4] after ret */
    *--sp = (u32)0;                    /* dummy return address for trampoline */
    *--sp = (u32)task_trampoline;      /* consumed by switch_context's ret */
    *--sp = 0;                         /* ebp */
    *--sp = 0;                         /* ebx */
    *--sp = 0;                         /* esi */
    *--sp = 0;                         /* edi */
    t->esp = (u32)sp;
    log_printf("task: created pid=%d '%s'", t->pid, name);
    return t;
}

void task_init(void)
{
    task_count = 0;
    next_pid = 1;
    memset(&boot_task, 0, sizeof(boot_task));
    boot_task.pid = 0;
    strcpy(boot_task.name, "boot");
    boot_task.state = TASK_RUNNING;
    current_task = &boot_task;
    task_create(shell_task_entry, "sh");
    task_create(net_task_entry, "net");
    task_create(idle_entry, "idle");
}

static task_t *pick_next(void)
{
    u32 idx = 0;
    for (u32 i = 0; i < task_count; i++) {
        if (&tasks[i] == current_task) { idx = i + 1; break; }
    }
    for (u32 n = 0; n < task_count; n++) {
        task_t *t = &tasks[(idx + n) % task_count];
        if (t == current_task) continue;
        if (t->state == TASK_SLEEPING && ticks >= t->sleep_until)
            t->state = TASK_READY;
        if (t->state == TASK_READY || t->state == TASK_RUNNING) return t;
    }
    return current_task;
}

void task_schedule(void)
{
    task_t *old = current_task;
    task_t *next = pick_next();
    if (next == old) return;
    cli();
    switch_context(&old->esp, next->esp);
    /* reached again when this task is scheduled back in */
    current_task = old;
}

void task_yield(void)
{
    task_schedule();
}

void task_sleep(u32 t)
{
    current_task->state = TASK_SLEEPING;
    current_task->sleep_until = ticks + t;
    task_schedule();
}

void task_exit(void)
{
    cli();
    current_task->state = TASK_DEAD;
    kfree((void *)current_task->stack_base);
    task_schedule();
    for (;;) hlt();
}

void task_ps(void)
{
    out_printf("  PID  STATE    TICKS  NAME\n");
    for (u32 i = 0; i < task_count; i++) {
        task_t *t = &tasks[i];
        out_printf("  %3d  %-8s %5d  %s%s\n", t->pid, state_name(t->state),
                   t->ticks, t->name, t == current_task ? " *" : "");
    }
    out_printf("  %3d  %-8s %5d  %s%s\n", boot_task.pid,
               state_name(boot_task.state), 0, boot_task.name,
               current_task == &boot_task ? " *" : "");
}
