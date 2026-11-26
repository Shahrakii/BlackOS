#include <kernel.h>

/* int 0x80 syscall ABI
 * eax = syscall number, ebx/ecx/edx = arguments, eax = return value
 *  0 write(fd, buf, len)   1 read(fd, buf, len)
 *  2 getpid()              3 yield()            4 sleep(ticks)
 *  5 exit()                6 uptime()           7 heap_used()
 */
void syscall_init(void)
{
    log_printf("syscalls: int 0x80 installed (write/read/getpid/yield/sleep/exit)");
}

void syscall_handler(registers_t *r)
{
    switch (r->eax) {
    case 0: {                        /* write */
        const char *s = (const char *)r->ecx;
        u32 len = r->edx;
        if (r->ebx == 2) {
            for (u32 i = 0; i < len && s[i]; i++) serial_putc(s[i]);
        } else {
            for (u32 i = 0; i < len && s[i]; i++) out_putc(s[i]);
        }
        r->eax = len;
        break;
    }
    case 1: {                        /* read */
        char *dst = (char *)r->ecx;
        u32 len = r->edx;
        for (u32 i = 0; i < len; i++) dst[i] = kb_getc();
        r->eax = len;
        break;
    }
    case 2:
        r->eax = current_task ? current_task->pid : 0;
        break;
    case 3:
        task_yield();
        r->eax = 0;
        break;
    case 4:
        task_sleep(r->ebx);
        r->eax = 0;
        break;
    case 5:
        task_exit();
        break;
    case 6:
        r->eax = ticks;
        break;
    case 7:
        r->eax = heap_used();
        break;
    default:
        r->eax = (u32)-1;
        break;
    }
}
