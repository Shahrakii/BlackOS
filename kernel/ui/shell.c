#include <kernel.h>

#define LINE_MAX 512
#define HIST_MAX 50
#define ARGV_MAX 32
#define REDIR_MAX 65536

static char cwd[256] = "/";
static char history[HIST_MAX][LINE_MAX];
static int hist_count, hist_cur;

typedef struct { char name[32], value[128]; } env_t;
static env_t env_vars[32];
static int env_count;

out_fn shell_out = vga_putc;
in_fn shell_in = kb_getc;

static char redir_buf[REDIR_MAX];
static char pipe_buf[REDIR_MAX];
static u32 redir_pos, pipe_pos;
static char *input_data;
static u32 input_pos;

void out_putc(char c) { shell_out(c); }
void out_puts(const char *s) { while (*s) shell_out(*s++); }
int out_printf(const char *fmt, ...)
{
    char buf[1024];
    va_list ap;
    va_start(ap, fmt);
    int n = kvprintf(buf, sizeof(buf), fmt, ap);
    va_end(ap);
    out_puts(buf);
    return n;
}
char in_getc(void) { return shell_in ? shell_in() : 0; }

static void buf_putc(char c)
{
    if (redir_pos < REDIR_MAX - 1) redir_buf[redir_pos++] = c;
}

static void pipe_putc(char c)
{
    if (pipe_pos < REDIR_MAX - 1) pipe_buf[pipe_pos++] = c;
}

static char buf_getc(void)
{
    if (!input_data || input_pos >= strlen(input_data)) return 0;
    return input_data[input_pos++];
}

static void env_set(const char *name, const char *value)
{
    for (int i = 0; i < env_count; i++) {
        if (!strcmp(env_vars[i].name, name)) {
            strncpy(env_vars[i].value, value, sizeof(env_vars[i].value) - 1);
            return;
        }
    }
    if (env_count >= 32) return;
    strncpy(env_vars[env_count].name, name, sizeof(env_vars[0].name) - 1);
    strncpy(env_vars[env_count].value, value, sizeof(env_vars[0].value) - 1);
    env_count++;
}

static const char *env_get(const char *name)
{
    for (int i = 0; i < env_count; i++)
        if (!strcmp(env_vars[i].name, name)) return env_vars[i].value;
    return "";
}

void shell_init(void)
{
    strcpy(cwd, "/");
    hist_count = hist_cur = 0;
    env_count = 0;
    env_set("HOME", "/home/root");
    env_set("USER", current_user);
    env_set("SHELL", "/bin/sh");
    env_set("TERM", "linux");
    env_set("PATH", "/bin:/usr/bin");
    env_set("PWD", cwd);
    env_set("HOSTNAME", "blackos");
}

static char *dup_token(const char *s)
{
    u32 len = strlen(s);
    char *p = kmalloc(len + 1);
    if (p) memcpy(p, s, len + 1);
    return p;
}

static void read_secret(char *buf, u32 max)
{
    u32 n = 0;
    while (n < max - 1) {
        char c = in_getc();
        if (c == '\n') break;
        if (c == '\b') { if (n) n--; continue; }
        if (c >= 0x20 && c < 0x7F) buf[n++] = c;
    }
    buf[n] = 0;
    out_putc('\n');
}

static char *read_stdin_all(void)
{
    char *buf = kmalloc(8192);
    if (!buf) return NULL;
    u32 n = 0;
    while (n < 8191) {
        char c = in_getc();
        if (!c || c == 0x04) break;
        buf[n++] = c;
    }
    buf[n] = 0;
    return buf;
}

/* tokenize with quotes, escapes, variable expansion and shell operators */
static int tokenize(char *s, char **argv, int max)
{
    int argc = 0;
    char tok[LINE_MAX];
    u32 n = 0;
    bool quote = false;
    char qchar = 0;
    bool esc = false;

#define FLUSH() do { \
        if (n) { \
            tok[n] = 0; \
            if (argc < max - 1) argv[argc++] = dup_token(tok); \
            n = 0; \
        } \
    } while (0)

    for (u32 i = 0; s[i]; i++) {
        char c = s[i];
        if (esc) { tok[n++] = c; esc = false; continue; }
        if (c == '\\') { esc = true; continue; }
        if (quote) {
            if (c == qchar) quote = false;
            else if (c == '$') {
                char name[32]; u32 k = 0;
                while (s[i + 1] && (s[i + 1] == '_' ||
                       isdigit_char(s[i + 1]) ||
                       (s[i + 1] >= 'a' && s[i + 1] <= 'z') ||
                       (s[i + 1] >= 'A' && s[i + 1] <= 'Z'))) {
                    name[k++] = s[++i];
                }
                name[k] = 0;
                const char *v = env_get(name);
                u32 len = strlen(v);
                if (n + len < LINE_MAX - 1) { memcpy(tok + n, v, len); n += len; }
            } else tok[n++] = c;
            continue;
        }
        if (c == '\'' || c == '"') { quote = true; qchar = c; continue; }
        if (c == '$') {
            char name[32]; u32 k = 0;
            while (s[i + 1] && (s[i + 1] == '_' || isdigit_char(s[i + 1]) ||
                   (s[i + 1] >= 'a' && s[i + 1] <= 'z') ||
                   (s[i + 1] >= 'A' && s[i + 1] <= 'Z'))) name[k++] = s[++i];
            name[k] = 0;
            const char *v = env_get(name);
            u32 len = strlen(v);
            if (n + len < LINE_MAX - 1) { memcpy(tok + n, v, len); n += len; }
            continue;
        }
        if (c == ' ' || c == '\t') { FLUSH(); continue; }
        if (c == '|' || c == '<' || c == '>') {
            FLUSH();
            char op[3] = { c, 0, 0 };
            if (c == '>' && s[i + 1] == '>') { op[1] = '>'; i++; }
            if (argc < max - 1) argv[argc++] = dup_token(op);
            continue;
        }
        tok[n++] = c;
    }
    FLUSH();
    argv[argc] = NULL;
#undef FLUSH
    return argc;
}

/* ---------------- command implementations ---------------- */

static void shell_help(void)
{
    out_puts("blackOS shell commands:\n");
    out_puts("  help ls cd pwd cat echo mkdir rmdir rm cp mv touch clear\n");
    out_puts("  edit grep head tail wc date uname free df ps top dmesg\n");
    out_puts("  ifconfig ip ping netstat arp lspci cpuinfo meminfo sysinfo\n");
    out_puts("  env export history passwd login logout reboot shutdown sleep\n");
    out_puts("  mount umount kill ver\n");
    out_puts("Features: | pipes, > >> < redirection, $VARS, quotes, ;, TAB complete,\n");
    out_puts("          up/down history. Try 'edit notes.txt'.\n");
}

static void cmd_ls(int argc, char **argv)
{
    bool longfmt = false;
    const char *path = cwd;
    for (int i = 1; i < argc; i++) {
        if (!strcmp(argv[i], "-l") || !strcmp(argv[i], "-a")) longfmt = true;
        else path = argv[i];
    }
    vfs_node_t n;
    if (vfs_stat(path, cwd, &n) != 0) {
        out_printf("ls: cannot access '%s': No such file\n", path);
        return;
    }
    if (n.type == VFS_FILE || n.type == VFS_PROC) {
        out_printf("%s\n", path);
        return;
    }
    char name[NAME_BUF];
    u32 ino, type;
    for (u32 i = 0; i < 512; i++) {
        if (vfs_readdir(path, cwd, i, name, &ino, &type) != 0) break;
        if (type == 0 || !strcmp(name, ".") || !strcmp(name, "..")) {
            if (!longfmt) continue;
        }
        if (longfmt) {
            out_printf(" %c  %-20s  %s\n", type == 2 ? 'd' : (type == VFS_PROC ? 'p' : '-'),
                       name, type == 2 ? "<dir>" : "");
        } else if (type == 2) {
            out_printf("%s/  ", name);
        } else if (type == VFS_PROC) {
            out_printf("%s  ", name);
        } else {
            out_printf("%s  ", name);
        }
    }
    out_putc('\n');
}

static void cmd_cd(int argc, char **argv)
{
    const char *p = argc > 1 ? argv[1] : env_get("HOME");
    if (!strcmp(p, "~")) p = env_get("HOME");
    char full[512];
    if (p[0] == '/') strncpy(full, p, sizeof(full) - 1);
    else ksprintf(full, "%s/%s", cwd, p);
    vfs_node_t n;
    if (vfs_stat(full, "/", &n) != 0 || n.type != VFS_DIR) {
        out_printf("cd: %s: No such directory\n", p);
        return;
    }
    strncpy(cwd, full, sizeof(cwd) - 1);
    env_set("PWD", cwd);
}

static void cmd_cat(int argc, char **argv)
{
    if (argc <= 1) {
        for (;;) {
            char c = in_getc();
            if (!c || c == 0x04) break;
            out_putc(c);
        }
        return;
    }
    for (int i = 1; i < argc; i++) {
        char *data = vfs_read_file_all(argv[i], cwd);
        if (!data) {
            out_printf("cat: %s: No such file\n", argv[i]);
            continue;
        }
        out_puts(data);
        if (strlen(data) && data[strlen(data) - 1] != '\n') out_putc('\n');
        kfree(data);
    }
}

static void cmd_echo(int argc, char **argv)
{
    bool newline = true;
    int start = 1;
    if (argc > 1 && !strcmp(argv[1], "-n")) { newline = false; start = 2; }
    for (int i = start; i < argc; i++) {
        if (i > start) out_putc(' ');
        out_puts(argv[i]);
    }
    if (newline) out_putc('\n');
}

static void cmd_mkdir(int argc, char **argv)
{
    if (argc < 2) { out_puts("usage: mkdir <dir>\n"); return; }
    for (int i = 1; i < argc; i++) {
        if (vfs_mkdir(argv[i], cwd) != 0)
            out_printf("mkdir: cannot create '%s'\n", argv[i]);
    }
}

static void cmd_rm(int argc, char **argv)
{
    bool recursive = false;
    int start = 1;
    if (argc > 1 && !strcmp(argv[1], "-r")) { recursive = true; start = 2; }
    for (int i = start; i < argc; i++) {
        vfs_node_t n;
        if (vfs_stat(argv[i], cwd, &n) == 0 && n.type == VFS_DIR && !recursive) {
            out_printf("rm: '%s' is a directory (use -r)\n", argv[i]);
            continue;
        }
        if (vfs_unlink(argv[i], cwd) != 0)
            out_printf("rm: cannot remove '%s'\n", argv[i]);
    }
}

static void cmd_cp(int argc, char **argv)
{
    if (argc < 3) { out_puts("usage: cp <src> <dst>\n"); return; }
    char *data = vfs_read_file_all(argv[1], cwd);
    if (!data) { out_printf("cp: cannot read '%s'\n", argv[1]); return; }
    if (vfs_write_file_all(argv[2], cwd, data) < 0)
        out_printf("cp: cannot write '%s'\n", argv[2]);
    kfree(data);
}

static void cmd_mv(int argc, char **argv)
{
    if (argc < 3) { out_puts("usage: mv <src> <dst>\n"); return; }
    char *data = vfs_read_file_all(argv[1], cwd);
    if (!data) { out_printf("mv: cannot read '%s'\n", argv[1]); return; }
    if (vfs_write_file_all(argv[2], cwd, data) >= 0) vfs_unlink(argv[1], cwd);
    kfree(data);
}

static void cmd_date(void)
{
    u8 h, m, s, day, mon;
    u16 year;
    rtc_read(&h, &m, &s, &day, &mon, &year);
    static const char *months[] = {
        "Jan", "Feb", "Mar", "Apr", "May", "Jun",
        "Jul", "Aug", "Sep", "Oct", "Nov", "Dec"
    };
    const char *mn = (mon >= 1 && mon <= 12) ? months[mon - 1] : "???";
    out_printf("%s %02d %02d:%02d:%02d %d\n", mn, day, h, m, s, year);
}

static void cmd_uname(int argc, char **argv)
{
    bool all = argc > 1 && !strcmp(argv[1], "-a");
    if (all)
        out_puts("blackOS blackos 0.1 from-scratch #1 i686 GNU/Linux\n");
    else
        out_puts("blackOS\n");
}

static void cmd_free(void)
{
    u32 total = pmm_total_pages() * 4, free = pmm_free_pages() * 4;
    out_puts("             total       used       free\n");
    out_printf("Mem:        %8d   %8d   %8d kB\n", total, total - free, free);
    out_printf("Heap:       %8d kB used\n", heap_used() / 1024);
}

static void cmd_df(void)
{
    u32 blocks = boot_info ? (boot_info->disk_sectors - boot_info->fs_lba) : 0;
    out_puts("Filesystem   1K-blocks   Used  Available  Use%  Mounted on\n");
    out_printf("/dev/hda        %8d   %4d      %8d     1%%  /\n",
               blocks, 64, blocks > 64 ? blocks - 64 : 0);
}

static void cmd_dmesg(int argc, char **argv)
{
    u32 lines = argc > 1 ? (u32)strtol(argv[1], NULL) : 20;
    log_dump(lines);
}

static void cmd_sysinfo(void)
{
    char ip[16];
    format_ip(netif.ip, ip);
    out_puts("blackOS system information\n");
    out_printf("  Hostname  : blackos\n");
    out_printf("  Kernel    : blackOS 0.1 (i686, from scratch)\n");
    out_printf("  CPU       : %s %s\n", cpuinfo.vendor, cpuinfo.brand);
    out_printf("  RAM       : %d KiB total, %d KiB free\n",
               pmm_total_pages() * 4, pmm_free_pages() * 4);
    out_printf("  GPU       : %s\n", gpu_name);
    out_printf("  Uptime    : %d.%02d seconds\n", ticks / 100, ticks % 100);
    out_printf("  IP        : %s\n", ip);
    out_printf("  Processes : %d\n", next_pid - 1);
}

static void cmd_env(void)
{
    for (int i = 0; i < env_count; i++)
        out_printf("%s=%s\n", env_vars[i].name, env_vars[i].value);
}

static void cmd_history(void)
{
    for (int i = 0; i < hist_count; i++)
        out_printf("%4d  %s\n", i + 1, history[i]);
}

static void cmd_passwd(void)
{
    char old[64], new1[64], new2[64];
    out_puts("Current password: ");
    read_secret(old, sizeof(old));
    if (!auth_login(current_user, old)) {
        out_puts("passwd: authentication failure\n");
        return;
    }
    out_puts("New password: ");
    read_secret(new1, sizeof(new1));
    out_puts("Retype new password: ");
    read_secret(new2, sizeof(new2));
    if (strcmp(new1, new2)) { out_puts("passwd: passwords do not match\n"); return; }
    for (int i = 0; i < user_count; i++) {
        if (!strcmp(users[i].name, current_user)) {
            strncpy(users[i].password, new1, sizeof(users[i].password) - 1);
            config_save_users();
            out_puts("passwd: password updated\n");
            return;
        }
    }
}

static void cmd_grep(int argc, char **argv)
{
    bool insensitive = false;
    int i = 1;
    if (argc > 1 && !strcmp(argv[1], "-i")) { insensitive = true; i++; }
    if (argc < i + 1) { out_puts("usage: grep [-i] pattern [file]\n"); return; }
    const char *pat = argv[i++];
    char *data = argc > i ? vfs_read_file_all(argv[i], cwd) : read_stdin_all();
    if (!data) { out_printf("grep: %s: no such file\n", argc > i ? argv[i] : "stdin"); return; }
    char line[512];
    u32 n = 0;
    for (u32 k = 0; data ? data[k] : 0; k++) {
        if (data[k] == '\n' || n >= sizeof(line) - 1) {
            line[n] = 0;
            bool match = insensitive ? strcasestr(line, pat) != NULL : strstr(line, pat) != NULL;
            if (match) { out_puts(line); out_putc('\n'); }
            n = 0;
        } else line[n++] = data[k];
    }
    if (n) {
        line[n] = 0;
        bool match = insensitive ? strcasestr(line, pat) != NULL : strstr(line, pat) != NULL;
        if (match) { out_puts(line); out_putc('\n'); }
    }
    if (data) kfree(data);
}

static void cmd_head_tail(int argc, char **argv, bool tailmode)
{
    int count = 10;
    int i = 1;
    if (argc > 2 && argv[1][0] == '-') {
        count = strtol(argv[1] + 1, NULL);
        i = 2;
    }
    if (argc <= i) { out_puts("usage: head/tail [-n] <file>\n"); return; }
    char *data = vfs_read_file_all(argv[i], cwd);
    if (!data) { out_printf("%s: no such file\n", argv[i]); return; }
    int lines = 0;
    for (u32 k = 0; data[k]; k++) if (data[k] == '\n') lines++;
    if (strlen(data) && data[strlen(data) - 1] != '\n') lines++;
    int skip = tailmode ? (lines > count ? lines - count : 0) : 0;
    int cur = 0;
    u32 start = 0;
    for (u32 k = 0; ; k++) {
        if (data[k] == '\n' || !data[k]) {
            if (cur >= skip && cur - skip < count) {
                for (u32 j = start; j < k; j++) out_putc(data[j]);
                out_putc('\n');
            }
            cur++;
            start = k + 1;
            if (!data[k]) break;
        }
    }
    kfree(data);
}

static void cmd_wc(int argc, char **argv)
{
    if (argc < 2) { out_puts("usage: wc <file>\n"); return; }
    char *data = vfs_read_file_all(argv[1], cwd);
    if (!data) { out_puts("wc: no such file\n"); return; }
    u32 lines = 0, words = 0, chars = strlen(data);
    bool inword = false;
    for (u32 i = 0; data[i]; i++) {
        if (data[i] == '\n') lines++;
        if (isspace_char(data[i])) inword = false;
        else if (!inword) { words++; inword = true; }
    }
    out_printf(" %d %d %d %s\n", lines, words, chars, argv[1]);
    kfree(data);
}

/* ---------------- dispatch ---------------- */

static int exec_simple(int argc, char **argv);

static int exec_pipeline(int argc, char **argv)
{
    int pipe = -1;
    for (int i = 0; i < argc; i++) if (!strcmp(argv[i], "|")) { pipe = i; break; }
    if (pipe < 0) return exec_simple(argc, argv);

    char *left[ARGV_MAX], *right[ARGV_MAX];
    int ln = 0, rn = 0;
    for (int i = 0; i < pipe && ln < ARGV_MAX - 1; i++) left[ln++] = argv[i];
    for (int i = pipe + 1; i < argc && rn < ARGV_MAX - 1; i++) right[rn++] = argv[i];
    left[ln] = right[rn] = NULL;

    out_fn old_out = shell_out;
    in_fn old_in = shell_in;
    pipe_pos = 0;
    shell_out = pipe_putc;
    exec_simple(ln, left);
    pipe_buf[pipe_pos] = 0;
    input_data = pipe_buf;
    input_pos = 0;
    shell_in = buf_getc;
    int rc = exec_simple(rn, right);
    shell_out = old_out;
    shell_in = old_in;
    input_data = NULL;
    return rc;
}

static int exec_simple(int argc, char **argv)
{
    if (!argc) return 0;
    out_fn old_out = shell_out;
    in_fn old_in = shell_in;
    char *outfile = NULL, *infile = NULL;
    bool append = false;

    for (int i = 0; i < argc; i++) {
        if (!strcmp(argv[i], ">") || !strcmp(argv[i], ">>")) {
            append = !strcmp(argv[i], ">>");
            outfile = i + 1 < argc ? argv[i + 1] : NULL;
            argc = i;
            break;
        }
        if (!strcmp(argv[i], "<")) {
            infile = i + 1 < argc ? argv[i + 1] : NULL;
            argc = i;
            break;
        }
    }
    argv[argc] = NULL;

    if (outfile) {
        redir_pos = 0;
        shell_out = buf_putc;
    }
    if (infile) {
        char *data = vfs_read_file_all(infile, cwd);
        if (!data) {
            shell_out = old_out;
            out_printf("%s: no such file\n", infile);
            return -1;
        }
        input_data = data;
        input_pos = 0;
        shell_in = buf_getc;
    }

    const char *cmd = argv[0];
    if (!strcmp(cmd, "help")) shell_help();
    else if (!strcmp(cmd, "ls")) cmd_ls(argc, argv);
    else if (!strcmp(cmd, "cd")) cmd_cd(argc, argv);
    else if (!strcmp(cmd, "pwd")) out_printf("%s\n", cwd);
    else if (!strcmp(cmd, "cat")) cmd_cat(argc, argv);
    else if (!strcmp(cmd, "echo")) cmd_echo(argc, argv);
    else if (!strcmp(cmd, "mkdir")) cmd_mkdir(argc, argv);
    else if (!strcmp(cmd, "rmdir") || !strcmp(cmd, "rm")) cmd_rm(argc, argv);
    else if (!strcmp(cmd, "cp")) cmd_cp(argc, argv);
    else if (!strcmp(cmd, "mv")) cmd_mv(argc, argv);
    else if (!strcmp(cmd, "touch")) {
        if (argc > 1) { vfs_file_t *f = vfs_open(argv[1], cwd, O_CREAT | O_WRONLY); vfs_close(f); }
    }
    else if (!strcmp(cmd, "clear")) { vga_clear(VGA_ATTR_DEFAULT); }
    else if (!strcmp(cmd, "date")) cmd_date();
    else if (!strcmp(cmd, "uname")) cmd_uname(argc, argv);
    else if (!strcmp(cmd, "free")) cmd_free();
    else if (!strcmp(cmd, "df")) cmd_df();
    else if (!strcmp(cmd, "ps")) task_ps();
    else if (!strcmp(cmd, "top")) {
        out_printf("blackOS top - up %d.%02d  tasks: %d\n", ticks / 100, ticks % 100, next_pid - 1);
        out_printf("  PID  STATE    TICKS  NAME\n");
        task_ps();
    }
    else if (!strcmp(cmd, "dmesg")) cmd_dmesg(argc, argv);
    else if (!strcmp(cmd, "lspci")) pci_show();
    else if (!strcmp(cmd, "cpuinfo") || !strcmp(cmd, "meminfo") ||
             !strcmp(cmd, "version") || !strcmp(cmd, "uptime") ||
             !strcmp(cmd, "mounts")) {
        char path[64];
        ksprintf(path, "/proc/%s", cmd);
        char *data = vfs_read_file_all(path, "/");
        if (data) { out_puts(data); kfree(data); }
    }
    else if (!strcmp(cmd, "sysinfo")) cmd_sysinfo();
    else if (!strcmp(cmd, "env")) cmd_env();
    else if (!strcmp(cmd, "export")) {
        for (int i = 1; i < argc; i++) {
            char *eq = strchr(argv[i], '=');
            if (eq) { *eq = 0; env_set(argv[i], eq + 1); *eq = '='; }
        }
    }
    else if (!strcmp(cmd, "history")) cmd_history();
    else if (!strcmp(cmd, "passwd")) cmd_passwd();
    else if (!strcmp(cmd, "grep")) cmd_grep(argc, argv);
    else if (!strcmp(cmd, "head")) cmd_head_tail(argc, argv, false);
    else if (!strcmp(cmd, "tail")) cmd_head_tail(argc, argv, true);
    else if (!strcmp(cmd, "wc")) cmd_wc(argc, argv);
    else if (!strcmp(cmd, "ifconfig")) net_cmd_ifconfig(argc, argv);
    else if (!strcmp(cmd, "ip")) net_cmd_ip(argc, argv);
    else if (!strcmp(cmd, "ping")) net_cmd_ping(argc, argv);
    else if (!strcmp(cmd, "netstat")) net_cmd_netstat(argc, argv);
    else if (!strcmp(cmd, "arp")) net_cmd_arp(argc, argv);
    else if (!strcmp(cmd, "edit") || !strcmp(cmd, "nano")) {
        shell_out = old_out;
        shell_in = old_in;
        editor_run(argc > 1 ? argv[1] : "");
    }
    else if (!strcmp(cmd, "login") || !strcmp(cmd, "logout")) {
        shell_out = old_out;
        shell_in = old_in;
        login_screen();
    }
    else if (!strcmp(cmd, "reboot")) {
        out_puts("Rebooting...\n");
        for (u32 i = 0; i < 1000000; i++) io_wait();
        outb(0xCF9, 0x06);
        cli();
        for (;;) hlt();
    }
    else if (!strcmp(cmd, "shutdown")) {
        out_puts("System halted. It is now safe to power off the VM.\n");
        outb(0xCF9, 0x0E);
        cli();
        for (;;) hlt();
    }
    else if (!strcmp(cmd, "sleep")) {
        if (argc > 1) task_sleep((u32)strtol(argv[1], NULL));
    }
    else if (!strcmp(cmd, "kill")) {
        out_puts("kill: job control is limited in blackOS 0.1\n");
    }
    else if (!strcmp(cmd, "mount")) {
        out_puts("/dev/hda on / type bfs (rw)\nproc on /proc type proc (ro)\n");
    }
    else if (!strcmp(cmd, "umount")) out_puts("umount: nothing to unmount\n");
    else if (!strcmp(cmd, "ver") || !strcmp(cmd, "version"))
        out_puts("blackOS 0.1 - built from scratch with clang + nasm\n");
    else if (!strcmp(cmd, "exit")) {
        shell_out = old_out; shell_in = old_in;
        login_screen();
    }
    else out_printf("%s: command not found\n", cmd);

    if (outfile) {
        shell_out = old_out;
        if (append) {
            vfs_file_t *f = vfs_open(outfile, cwd, O_WRONLY | O_CREAT | O_APPEND);
            if (f) { vfs_write(f, redir_buf, redir_pos); vfs_close(f); }
        } else {
            redir_buf[redir_pos] = 0;
            vfs_write_file_all(outfile, cwd, redir_buf);
        }
    }
    if (infile) {
        shell_in = old_in;
        kfree(input_data);
        input_data = NULL;
    }
    shell_out = old_out;
    return 0;
}

int shell_execute(char *line)
{
    /* split on ';' then handle pipelines inside each segment */
    char *p = line;
    while (*p) {
        while (*p == ' ') p++;
        if (!*p) break;
        char *semi = strchr(p, ';');
        if (semi) *semi = 0;
        char *argv[ARGV_MAX];
        int argc = tokenize(p, argv, ARGV_MAX);
        if (argc > 0) exec_pipeline(argc, argv);
        for (int i = 0; i < argc; i++) kfree(argv[i]);
        if (!semi) break;
        p = semi + 1;
    }
    return 0;
}

/* ---------------- interactive line editor ---------------- */

static void complete_line(char *buf, u32 pos)
{
    static const char *cmds[] = {
        "help", "ls", "cd", "pwd", "cat", "echo", "mkdir", "rm", "cp", "mv",
        "touch", "clear", "date", "uname", "free", "df", "ps", "top", "dmesg",
        "ifconfig", "ip", "ping", "netstat", "arp", "edit", "grep", "head",
        "tail", "wc", "env", "export", "history", "passwd", "reboot",
        "shutdown", "sysinfo", "lspci", "cpuinfo", "meminfo", "mount"
    };
    u32 start = pos;
    while (start > 0 && buf[start - 1] != ' ') start--;
    u32 len = pos - start;
    if (!len) return;
    int matches = 0;
    const char *found = NULL;
    for (u32 i = 0; i < ARRAY_SIZE(cmds); i++) {
        if (!strncmp(cmds[i], buf + start, len)) {
            matches++;
            found = cmds[i];
        }
    }
    if (matches == 1) {
        u32 sl = strlen(found);
        if (pos + sl - len < LINE_MAX - 2) {
            memcpy(buf + pos, found + len, sl - len);
            pos += sl - len;
            buf[pos] = 0;
            out_puts(buf);
            out_putc('\n');
            buf[0] = 0;
            pos = 0;
        }
    } else if (matches > 1) {
        out_putc('\n');
        for (u32 i = 0; i < ARRAY_SIZE(cmds); i++)
            if (!strncmp(cmds[i], buf + start, len)) out_printf("%s  ", cmds[i]);
        out_putc('\n');
    }
    (void)start;
}

static void prompt(void)
{
    const char *home = env_get("HOME");
    const char *shown = cwd;
    if (home && !strncmp(cwd, home, strlen(home))) shown = "~";
    out_printf("%s@blackos:%s$ ", current_user, shown);
}

void shell_run(void)
{
    char buf[LINE_MAX];
    for (;;) {
        u32 pos = 0;
        buf[0] = 0;
        prompt();
        int hist_index = hist_count;
        for (;;) {
            char c = in_getc();
            if (c == '\n') break;
            if (c == '\b') {
                if (pos) {
                    pos--;
                    out_putc('\b'); out_putc(' '); out_putc('\b');
                }
                continue;
            }
            if (c == '\t') {
                buf[pos] = 0;
                complete_line(buf, pos);
                pos = 0;
                buf[0] = 0;
                prompt();
                continue;
            }
            if (c == 0x1B) {
                char seq[8];
                u32 n = 0;
                while (n < 7) {
                    char d = kb_getc_nb();
                    if (!d) { task_yield(); continue; }
                    seq[n++] = d;
                    if (d == '~' || (d >= 'A' && d <= 'F' && n >= 2)) break;
                }
                seq[n] = 0;
                if (!strcmp(seq, "[A")) {              /* history up */
                    if (hist_index > 0) hist_index--;
                    if (hist_count && hist_index < hist_count) {
                        pos = strlen(history[hist_index]);
                        memcpy(buf, history[hist_index], pos + 1);
                        prompt(); out_puts(buf);
                    }
                } else if (!strcmp(seq, "[B")) {        /* history down */
                    if (hist_index < hist_count) hist_index++;
                    if (hist_index == hist_count) { pos = 0; buf[0] = 0; }
                    else { pos = strlen(history[hist_index]); memcpy(buf, history[hist_index], pos + 1); }
                    prompt(); out_puts(buf);
                } else if (!strcmp(seq, "[D") && pos) {
                    pos--; out_putc('\b');
                } else if (!strcmp(seq, "[C") && buf[pos]) {
                    out_putc(buf[pos]); pos++;
                }
                continue;
            }
            if (c >= 0x20 && c < 0x7F && pos < LINE_MAX - 2) {
                buf[pos++] = c;
                buf[pos] = 0;
                out_putc(c);
            }
        }
        out_putc('\n');
        if (pos && hist_count < HIST_MAX) {
            memcpy(history[hist_count], buf, pos + 1);
            hist_count++;
        }
        hist_cur = hist_count;
        shell_execute(buf);
    }
}

void shell_task_entry(void)
{
    login_screen();
    shell_init();
    shell_run();
}
