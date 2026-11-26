#include <kernel.h>

#define VGA_MEM ((volatile u16 *)0xB8000)
#define VGA_COLS 80
#define VGA_ROWS 25

static u16 cursor_pos;
static u8 current_attr = VGA_ATTR_DEFAULT;

static void update_hw_cursor(u16 pos)
{
    outb(0x3D4, 0x0F);
    outb(0x3D5, (u8)(pos & 0xFF));
    outb(0x3D4, 0x0E);
    outb(0x3D5, (u8)((pos >> 8) & 0xFF));
}

void vga_init(void)
{
    cursor_pos = 0;
    current_attr = VGA_ATTR_DEFAULT;
    vga_clear(current_attr);
    update_hw_cursor(0);
}

void vga_clear(u8 attr)
{
    volatile u16 *v = VGA_MEM;
    for (u32 i = 0; i < VGA_COLS * VGA_ROWS; i++) v[i] = (u16)(' ' | ((u16)attr << 8));
    cursor_pos = 0;
    update_hw_cursor(0);
}

void vga_setcolor(u8 attr) { current_attr = attr; }

void vga_set_cursor(u16 pos)
{
    if (pos >= VGA_COLS * VGA_ROWS) pos = 0;
    cursor_pos = pos;
    update_hw_cursor(pos);
}

void vga_scroll(void)
{
    volatile u16 *v = VGA_MEM;
    for (u32 i = 0; i < VGA_COLS * (VGA_ROWS - 1); i++) v[i] = v[i + VGA_COLS];
    for (u32 i = VGA_COLS * (VGA_ROWS - 1); i < VGA_COLS * VGA_ROWS; i++)
        v[i] = (u16)(' ' | ((u16)current_attr << 8));
    cursor_pos = VGA_COLS * (VGA_ROWS - 1);
}

void vga_putc_color(char c, u8 attr)
{
    if (c == '\n') {
        cursor_pos = ((cursor_pos / VGA_COLS) + 1) * VGA_COLS;
    } else if (c == '\r') {
        cursor_pos = (cursor_pos / VGA_COLS) * VGA_COLS;
    } else if (c == '\b') {
        if (cursor_pos % VGA_COLS) cursor_pos--;
    } else {
        VGA_MEM[cursor_pos] = (u16)((u8)c | ((u16)attr << 8));
        cursor_pos++;
    }
    if (cursor_pos >= VGA_COLS * VGA_ROWS) vga_scroll();
    update_hw_cursor(cursor_pos);
}

void vga_putc(char c)
{
    vga_putc_color(c, current_attr);
}

