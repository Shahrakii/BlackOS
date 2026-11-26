#ifndef BLACKOS_KERNEL_H
#define BLACKOS_KERNEL_H

#include <types.h>
#include <io.h>
#include <fs.h>
#include <net.h>

typedef __builtin_va_list va_list;
#define va_start(ap, last) __builtin_va_start(ap, last)
#define va_arg(ap, type)   __builtin_va_arg(ap, type)
#define va_end(ap)         __builtin_va_end(ap)

/* ---------------- boot information (from stage 2) ---------------- */
typedef struct {
    u32 base_lo, base_hi, len_lo, len_hi, type;
} e820_entry_t;

typedef struct {
    u32 magic;          /* 0x00 */
    u32 mem_lower;      /* 0x04 */
    u32 mem_upper;      /* 0x08 */
    u32 e820_count;     /* 0x0C */
    u32 e820_ptr;       /* 0x10 */
    u32 reserved[5];    /* 0x14 */
    u32 vbe_mem;        /* 0x28 */
    u32 vbe_present;    /* 0x2C */
    u32 kernel_sectors; /* 0x30 */
    u32 disk_sectors;   /* 0x34 */
    u32 fs_lba;         /* 0x38 */
} boot_info_t;

#define BOOT_MAGIC 0x424C4143
extern boot_info_t *boot_info;
extern u32 boot_info_ptr;
extern u32 _kernel_end;
extern u32 total_ram_pages;
extern u32 free_ram_pages;

/* ---------------- libc-ish ---------------- */
void *memset(void *dst, int c, u32 n);
void *memcpy(void *dst, const void *src, u32 n);
void *memmove(void *dst, const void *src, u32 n);
int  memcmp(const void *a, const void *b, u32 n);
u32  strlen(const char *s);
int  strcmp(const char *a, const char *b);
int  strncmp(const char *a, const char *b, u32 n);
char *strcpy(char *dst, const char *src);
char *strncpy(char *dst, const char *src, u32 n);
char *strcat(char *dst, const char *src);
char *strncat(char *dst, const char *src, u32 n);
char *strchr(const char *s, int c);
char *strrchr(const char *s, int c);
char *strstr(const char *haystack, const char *needle);
char *strcasestr(const char *haystack, const char *needle);
int  strtol(const char *s, char **end);
int  isspace_char(char c);
int  isdigit_char(char c);
int  kprintf(const char *fmt, ...);
int  ksprintf(char *buf, const char *fmt, ...);
int  kvprintf(char *buf, u32 bufsz, const char *fmt, va_list ap);

/* ---------------- display / logging ---------------- */
#define VGA_ATTR_DEFAULT 0x07
#define VGA_ATTR_HEADING 0x0A
#define VGA_ATTR_ERROR   0x0C
#define VGA_ATTR_INFO    0x0E

void vga_init(void);
void vga_clear(u8 attr);
void vga_putc(char c);
void vga_setcolor(u8 attr);
void vga_set_cursor(u16 pos);
void vga_scroll(void);
void vga_putc_color(char c, u8 attr);

void serial_init(void);
void serial_putc(char c);
void serial_puts(const char *s);

void log_init(void);
void log_puts(const char *s);
void log_printf(const char *fmt, ...);
void log_dump(u32 lines);
void panic(const char *fmt, ...) __attribute__((noreturn));

/* ---------------- architecture ---------------- */
void gdt_init(void);
void idt_init(void);
void pic_init(void);
void pic_eoi(u8 irq);
void pit_init(u32 hz);
void rtc_init(void);
void rtc_read(u8 *hour, u8 *min, u8 *sec, u8 *day, u8 *mon, u16 *year);

void keyboard_init(void);
char kb_getc(void);
char kb_getc_nb(void);
int  kb_pending(void);

typedef struct {
    char vendor[16];
    char brand[64];
    u32 family, model, stepping;
    u32 bogomips;
    bool cpuid;
} cpuinfo_t;
extern cpuinfo_t cpuinfo;
extern u32 gpu_vendor_id, gpu_device_id;
extern char gpu_name[64];
void cpu_detect(void);
void pci_init(void);
u32  pci_read32(u32 addr, u8 offset);
void pci_write32(u32 addr, u8 offset, u32 value);
void pci_show(void);
void hardware_probe(void);

bool e1000_init(u32 pci_addr);
void e1000_send(const u8 *frame, u16 len);
void e1000_poll(void);
void net_receive_frame(const u8 *frame, u16 len);
void net_task_entry(void);

/* ---------------- memory ---------------- */
void pmm_init(boot_info_t *bi);
u32  pmm_alloc_page(void);
u32  pmm_total_pages(void);
u32  pmm_free_pages(void);
void paging_init(boot_info_t *bi);
void paging_map_mmio(u32 phys, u32 size);
void heap_init(void);
void *kmalloc(u32 size);
void kfree(void *ptr);
u32  heap_used(void);

/* ---------------- storage ---------------- */
void ata_init(void);
bool ata_read(u32 lba, u8 *buf);
bool ata_write(u32 lba, const u8 *buf);
void ata_identify(void);
extern char ata_model[64];
extern u32 ata_sectors;

/* ---------------- interrupt frame ---------------- */
typedef struct {
    u32 ds, edi, esi, ebp, esp, ebx, edx, ecx, eax;
    u32 int_no, err_code;
    u32 eip, cs, eflags, useresp, ss;
} registers_t;

void isr_handler(registers_t *r);
void keyboard_handler(void);
void syscall_handler(registers_t *r);

/* ---------------- tasks / syscalls ---------------- */
#define TASK_MAX 32
#define TASK_RUNNING 0
#define TASK_READY   1
#define TASK_SLEEPING 2
#define TASK_DEAD    3

typedef struct task {
    u32 pid;
    u32 esp;
    u32 state;
    u32 ticks;
    u32 sleep_until;
    void (*entry)(void);
    u32 stack_base;
    char name[24];
} task_t;

extern task_t *current_task;
extern u32 ticks;
extern u32 next_pid;

void task_init(void);
task_t *task_create(void (*entry)(void), const char *name);
void task_yield(void);
void task_sleep(u32 t);
void task_exit(void);
void task_schedule(void);
void task_ps(void);
void syscall_init(void);

/* ---------------- shell / editor / login ---------------- */
typedef void (*out_fn)(char);
typedef char (*in_fn)(void);
extern out_fn shell_out;
extern in_fn shell_in;

void out_putc(char c);
void out_puts(const char *s);
int  out_printf(const char *fmt, ...);
char in_getc(void);

void shell_init(void);
void shell_run(void);
void shell_task_entry(void);
int  shell_execute(char *line);
void editor_run(const char *path);
void login_screen(void);

typedef struct {
    char name[32];
    char password[64];
    u32 uid, gid;
} user_t;
extern user_t users[8];
extern int user_count;
extern char current_user[32];
void config_load(void);
void config_save_users(void);
void config_save_net(void);
bool auth_login(const char *user, const char *pass);

void print_banner(void);

#endif
