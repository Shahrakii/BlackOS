#include <kernel.h>

#define KB_SIZE 256

static volatile char kb_buf[KB_SIZE];
static volatile u32 kb_head, kb_tail;
static bool shift_down, ctrl_down, alt_down;
static u8 ext_state;

static const char kmap[128] = {
    [0x02]='1', [0x03]='2', [0x04]='3', [0x05]='4', [0x06]='5',
    [0x07]='6', [0x08]='7', [0x09]='8', [0x0A]='9', [0x0B]='0',
    [0x0C]='-', [0x0D]='=', [0x0F]='\t',
    [0x10]='q', [0x11]='w', [0x12]='e', [0x13]='r', [0x14]='t',
    [0x15]='y', [0x16]='u', [0x17]='i', [0x18]='o', [0x19]='p',
    [0x1A]='[', [0x1B]=']',
    [0x1E]='a', [0x1F]='s', [0x20]='d', [0x21]='f', [0x22]='g',
    [0x23]='h', [0x24]='j', [0x25]='k', [0x26]='l', [0x27]=';',
    [0x28]='\'', [0x29]='`', [0x2B]='\\',
    [0x2C]='z', [0x2D]='x', [0x2E]='c', [0x2F]='v', [0x30]='b',
    [0x31]='n', [0x32]='m', [0x33]=',', [0x34]='.', [0x35]='/',
    [0x37]='*', [0x39]=' ', [0x4A]='-', [0x4E]='+',
    [0x52]='0', [0x53]='.'
};

static const char kmap_shift[128] = {
    [0x02]='!', [0x03]='@', [0x04]='#', [0x05]='$', [0x06]='%',
    [0x07]='^', [0x08]='&', [0x09]='*', [0x0A]='(', [0x0B]=')',
    [0x0C]='_', [0x0D]='+',
    [0x10]='Q', [0x11]='W', [0x12]='E', [0x13]='R', [0x14]='T',
    [0x15]='Y', [0x16]='U', [0x17]='I', [0x18]='O', [0x19]='P',
    [0x1A]='{', [0x1B]='}',
    [0x1E]='A', [0x1F]='S', [0x20]='D', [0x21]='F', [0x22]='G',
    [0x23]='H', [0x24]='J', [0x25]='K', [0x26]='L', [0x27]=':',
    [0x28]='"', [0x29]='~', [0x2B]='|',
    [0x2C]='Z', [0x2D]='X', [0x2E]='C', [0x2F]='V', [0x30]='B',
    [0x31]='N', [0x32]='M', [0x33]='<', [0x34]='>', [0x35]='?',
    [0x37]='*', [0x39]=' '
};

static void kb_put(char c)
{
    u32 next = (kb_head + 1) % KB_SIZE;
    if (next == kb_tail) return;
    kb_buf[kb_head] = c;
    kb_head = next;
}

static void kb_put_seq(const char *s)
{
    while (*s) kb_put(*s++);
}

void keyboard_init(void)
{
    kb_head = kb_tail = 0;
    shift_down = ctrl_down = alt_down = false;
    ext_state = 0;
    log_printf("keyboard: PS/2 scancode set 1, 256-byte buffer");
}

void keyboard_handler(void)
{
    u8 raw = inb(0x60);
    if (raw == 0xE0) { ext_state = 1; return; }
    if (raw == 0xE1) { ext_state = 2; return; }

    bool brk = (raw & 0x80) != 0;
    u8 code = raw & 0x7F;

    if (code == 0x2A || code == 0x36) { shift_down = !brk; return; }
    if (code == 0x1D) { ctrl_down = !brk; return; }
    if (code == 0x38) { alt_down = !brk; return; }
    if (brk) return;

    if (ext_state) {
        switch (code) {
        case 0x48: kb_put_seq("\x1b[A"); break;  /* up */
        case 0x50: kb_put_seq("\x1b[B"); break;  /* down */
        case 0x4B: kb_put_seq("\x1b[D"); break;  /* left */
        case 0x4D: kb_put_seq("\x1b[C"); break;  /* right */
        case 0x47: kb_put_seq("\x1b[H"); break;  /* home */
        case 0x4F: kb_put_seq("\x1b[F"); break;  /* end */
        case 0x53: kb_put_seq("\x1b[3~"); break; /* delete */
        default: break;
        }
        ext_state = 0;
        return;
    }

    if (code == 0x01) { kb_put(0x1B); return; }        /* escape */
    if (code == 0x1C) { kb_put('\n'); return; }        /* enter */
    if (code == 0x0E) { kb_put('\b'); return; }        /* backspace */
    if (code == 0x47) { kb_put_seq("\x1b[H"); return; }
    if (code == 0x4F) { kb_put_seq("\x1b[F"); return; }
    if (code == 0x48) { kb_put_seq("\x1b[A"); return; }
    if (code == 0x50) { kb_put_seq("\x1b[B"); return; }
    if (code == 0x4B) { kb_put_seq("\x1b[D"); return; }
    if (code == 0x4D) { kb_put_seq("\x1b[C"); return; }
    if (code == 0x53) { kb_put_seq("\x1b[3~"); return; }

    char c = shift_down ? kmap_shift[code] : kmap[code];
    if (ctrl_down && c >= 'a' && c <= 'z') c = (char)(c - 'a' + 1);
    else if (ctrl_down && c >= 'A' && c <= 'Z') c = (char)(c - 'A' + 1);
    if (alt_down && c) kb_put(0x1B);
    if (c) kb_put(c);
}

int kb_pending(void)
{
    return kb_tail != kb_head;
}

char kb_getc_nb(void)
{
    if (!kb_pending()) return 0;
    char c = kb_buf[kb_tail];
    kb_tail = (kb_tail + 1) % KB_SIZE;
    return c;
}

char kb_getc(void)
{
    while (!kb_pending()) task_yield();
    return kb_getc_nb();
}

