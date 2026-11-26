#include <kernel.h>

#define MAX_LINES 256
#define MAX_COLS 180
#define VIEW_ROWS 23

static char lines[MAX_LINES][MAX_COLS];
static int nlines;
static int cur_line, cur_col;
static int top_line;
static char message[80];
static bool modified;

static void load_file(const char *path)
{
    memset(lines, 0, sizeof(lines));
    nlines = 1;
    cur_line = cur_col = top_line = 0;
    modified = false;
    strcpy(message, "Ctrl+O save   Ctrl+X exit   Ctrl+K delete line");
    if (!path || !*path) return;
    char *data = vfs_read_file_all(path, "/");
    if (!data) return;
    int line = 0;
    u32 col = 0;
    for (u32 i = 0; data[i] && line < MAX_LINES; i++) {
        if (data[i] == '\n') {
            line++;
            col = 0;
            if (line >= MAX_LINES) break;
            continue;
        }
        if (data[i] == '\r') continue;
        if (col < MAX_COLS - 1) lines[line][col++] = data[i];
    }
    nlines = line + 1;
    kfree(data);
}

static void save_file(const char *path)
{
    if (!path || !*path) {
        strcpy(message, "No filename: use edit <file>");
        return;
    }
    char *buf = kmalloc(MAX_LINES * MAX_COLS);
    if (!buf) { strcpy(message, "Out of memory"); return; }
    u32 n = 0;
    for (int i = 0; i < nlines; i++) {
        u32 len = strlen(lines[i]);
        if (n + len + 2 > MAX_LINES * MAX_COLS - 2) break;
        memcpy(buf + n, lines[i], len);
        n += len;
        if (i < nlines - 1) buf[n++] = '\n';
    }
    buf[n] = 0;
    int r = vfs_write_file_all(path, "/", buf);
    kfree(buf);
    if (r >= 0) {
        modified = false;
        ksprintf(message, "Saved %s (%d bytes)", path, r);
    } else {
        strcpy(message, "Save failed (read-only or disk error)");
    }
}

static void draw(const char *path)
{
    vga_clear(VGA_ATTR_DEFAULT);
    if (cur_line < top_line) top_line = cur_line;
    if (cur_line >= top_line + VIEW_ROWS) top_line = cur_line - VIEW_ROWS + 1;

    for (int row = 0; row < VIEW_ROWS; row++) {
        int idx = top_line + row;
        vga_set_cursor((u16)(row * 80));
        if (idx >= nlines) {
            vga_putc_color('~', 0x08);
            continue;
        }
        u8 numattr = (idx == cur_line) ? 0x1E : 0x08;
        char prefix[8];
        ksprintf(prefix, "%3d|", idx + 1);
        for (char *p = prefix; *p; p++) vga_putc_color(*p, numattr);
        for (u32 c = 0; c < strlen(lines[idx]) && c < 74; c++)
            vga_putc_color(lines[idx][c], VGA_ATTR_DEFAULT);
    }

    vga_set_cursor((u16)(23 * 80));
    for (int i = 0; i < 80; i++) vga_putc_color(' ', 0x17);
    vga_set_cursor((u16)(23 * 80));
    for (char *p = message; *p && *p != '\n'; p++) vga_putc_color(*p, 0x17);

    vga_set_cursor((u16)(24 * 80));
    for (int i = 0; i < 80; i++) vga_putc_color(' ', 0x70);
    vga_set_cursor((u16)(24 * 80));
    char status[80];
    ksprintf(status, " blackOS edit: %s %s  Ln %d, Col %d  ",
             path && *path ? path : "(new file)", modified ? "[+]" : "",
             cur_line + 1, cur_col + 1);
    for (char *p = status; *p; p++) vga_putc_color(*p, 0x70);

    vga_set_cursor((u16)(cur_line - top_line) * 80 + 4 + cur_col);
}

static void insert_char(char c)
{
    u32 len = strlen(lines[cur_line]);
    if (cur_col < 0 || (u32)cur_col >= MAX_COLS - 2) return;
    if (len >= MAX_COLS - 2) return;
    memmove(lines[cur_line] + cur_col + 1, lines[cur_line] + cur_col,
            len - (u32)cur_col + 1);
    lines[cur_line][cur_col++] = c;
    modified = true;
}

static void backspace(void)
{
    if (cur_col > 0) {
        u32 len = strlen(lines[cur_line]);
        memmove(lines[cur_line] + cur_col - 1, lines[cur_line] + cur_col,
                len - (u32)cur_col + 1);
        cur_col--;
        modified = true;
    } else if (cur_line > 0) {
        int prev_len = (int)strlen(lines[cur_line - 1]);
        if (prev_len + (int)strlen(lines[cur_line]) < MAX_COLS - 2 &&
            nlines > 1) {
            strcat(lines[cur_line - 1], lines[cur_line]);
            for (int i = cur_line; i < nlines - 1; i++)
                memcpy(lines[i], lines[i + 1], MAX_COLS);
            nlines--;
            cur_line--;
            cur_col = prev_len;
            modified = true;
        }
    }
}

static void delete_line(void)
{
    if (nlines <= 1) { lines[0][0] = 0; cur_col = 0; return; }
    for (int i = cur_line; i < nlines - 1; i++)
        memcpy(lines[i], lines[i + 1], MAX_COLS);
    nlines--;
    if (cur_line >= nlines) cur_line = nlines - 1;
    cur_col = 0;
    modified = true;
}

void editor_run(const char *path)
{
    load_file(path);
    bool running = true;
    while (running) {
        draw(path);
        char c = in_getc();
        if (c == 0x18) {                 /* Ctrl+X */
            running = false;
        } else if (c == 0x0F) {          /* Ctrl+O */
            save_file(path);
        } else if (c == 0x0B) {          /* Ctrl+K */
            delete_line();
            strcpy(message, "Line deleted");
        } else if (c == 0x01) {          /* Ctrl+A */
            cur_col = 0;
        } else if (c == 0x05) {          /* Ctrl+E */
            cur_col = (int)strlen(lines[cur_line]);
        } else if (c == 0x1B) {
            char seq[8];
            u32 n = 0;
            while (n < 7) {
                char d = kb_getc_nb();
                if (!d) { task_yield(); continue; }
                seq[n++] = d;
                if (d == '~' || (d >= 'A' && d <= 'F' && n >= 2)) break;
            }
            seq[n] = 0;
            if (!strcmp(seq, "[A") && cur_line > 0) {
                cur_line--;
                if ((u32)cur_col > strlen(lines[cur_line])) cur_col = strlen(lines[cur_line]);
            } else if (!strcmp(seq, "[B") && cur_line < nlines - 1) {
                cur_line++;
                if ((u32)cur_col > strlen(lines[cur_line])) cur_col = strlen(lines[cur_line]);
            } else if (!strcmp(seq, "[C") && (u32)cur_col < strlen(lines[cur_line])) {
                cur_col++;
            } else if (!strcmp(seq, "[D") && cur_col > 0) {
                cur_col--;
            } else if (!strcmp(seq, "[H")) {
                cur_col = 0;
            } else if (!strcmp(seq, "[F")) {
                cur_col = (int)strlen(lines[cur_line]);
            } else if (!strcmp(seq, "[3~")) {
                if ((u32)cur_col < strlen(lines[cur_line])) {
                    memmove(lines[cur_line] + cur_col, lines[cur_line] + cur_col + 1,
                            strlen(lines[cur_line]) - (u32)cur_col);
                    modified = true;
                }
            }
        } else if (c == '\n') {
            if (nlines < MAX_LINES && (u32)cur_col <= strlen(lines[cur_line])) {
                for (int i = nlines; i > cur_line; i--)
                    memcpy(lines[i], lines[i - 1], MAX_COLS);
                u32 tail = strlen(lines[cur_line]) - (u32)cur_col;
                memcpy(lines[cur_line + 1], lines[cur_line] + cur_col, tail + 1);
                lines[cur_line][cur_col] = 0;
                nlines++;
                cur_line++;
                cur_col = 0;
                modified = true;
            }
        } else if (c == '\b') {
            backspace();
        } else if (c >= 0x20 && c < 0x7F) {
            insert_char(c);
        }
    }
    vga_clear(VGA_ATTR_DEFAULT);
}
