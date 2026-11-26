#include <kernel.h>

user_t users[8];
int user_count;
char current_user[32] = "root";

static void read_line(char *buf, u32 max, bool echo)
{
    u32 n = 0;
    while (n < max - 1) {
        char c = in_getc();
        if (c == '\n') break;
        if (c == '\b') {
            if (n) {
                n--;
                if (echo) { out_putc('\b'); out_putc(' '); out_putc('\b'); }
            }
            continue;
        }
        if (c < 0x20 && c != '\t') continue;
        buf[n++] = c;
        if (echo) out_putc(c);
    }
    buf[n] = 0;
    if (echo) out_putc('\n');
}

static void parse_user_line(const char *line)
{
    char *p1 = strchr((char *)line, ':');
    if (!p1) return;
    char *p2 = strchr(p1 + 1, ':');
    if (!p2) return;
    char *p3 = strchr(p2 + 1, ':');
    if (!p3) return;
    if (user_count >= 8) return;
    user_t *u = &users[user_count++];
    memset(u, 0, sizeof(*u));
    u32 len = (u32)(p1 - line);
    if (len >= sizeof(u->name)) len = sizeof(u->name) - 1;
    memcpy(u->name, line, len);
    len = (u32)(p2 - p1 - 1);
    if (len >= sizeof(u->password)) len = sizeof(u->password) - 1;
    memcpy(u->password, p1 + 1, len);
    u->uid = (u32)strtol(p2 + 1, NULL);
    u->gid = (u32)strtol(p3 + 1, NULL);
}

static void parse_net_line(const char *line, const char *key, u32 *value)
{
    u32 len = strlen(key);
    if (strncmp(line, key, len) || line[len] != '=') return;
    *value = parse_ip(line + len + 1);
}

void config_load(void)
{
    user_count = 0;
    char *data = vfs_read_file_all("/etc/passwd", "/");
    if (data) {
        char *p = data;
        while (*p) {
            char *eol = strchr(p, '\n');
            if (eol) *eol = 0;
            if (*p) parse_user_line(p);
            if (!eol) break;
            p = eol + 1;
        }
        kfree(data);
    }
    if (!user_count) {
        memset(users, 0, sizeof(users));
        strcpy(users[0].name, "root");
        strcpy(users[0].password, "toor");
        users[0].uid = users[0].gid = 0;
        strcpy(users[1].name, "user");
        strcpy(users[1].password, "user");
        users[1].uid = users[1].gid = 1000;
        user_count = 2;
        config_save_users();
    }

    char *net = vfs_read_file_all("/etc/network.conf", "/");
    if (net) {
        char *p = net;
        while (*p) {
            char *eol = strchr(p, '\n');
            if (eol) *eol = 0;
            if (!strncmp(p, "dhcp=", 5)) netif.dhcp = !strcmp(p + 5, "yes");
            parse_net_line(p, "ip", &netif.ip);
            parse_net_line(p, "netmask", &netif.netmask);
            parse_net_line(p, "gateway", &netif.gateway);
            parse_net_line(p, "dns", &netif.dns);
            if (!eol) break;
            p = eol + 1;
        }
        kfree(net);
    } else {
        netif.dhcp = true;
        config_save_net();
    }

    char *boot = vfs_read_file_all("/etc/boot.conf", "/");
    if (!boot) {
        vfs_write_file_all("/etc/boot.conf", "/",
                           "hostname=blackos\nquiet=no\ntimeout=3\n");
    } else {
        kfree(boot);
    }
    log_printf("config: %d user(s) loaded, dhcp=%d", user_count, netif.dhcp);
}

void config_save_users(void)
{
    char buf[1024];
    u32 n = 0;
    for (int i = 0; i < user_count; i++) {
        n += ksprintf(buf + n, "%s:%s:%d:%d\n", users[i].name,
                      users[i].password, users[i].uid, users[i].gid);
        if (n > sizeof(buf) - 64) break;
    }
    buf[n] = 0;
    vfs_write_file_all("/etc/passwd", "/", buf);
}

void config_save_net(void)
{
    char ip[16], mask[16], gw[16], dns[16];
    format_ip(netif.ip, ip);
    format_ip(netif.netmask, mask);
    format_ip(netif.gateway, gw);
    format_ip(netif.dns, dns);
    char buf[512];
    ksprintf(buf, "dhcp=%s\nip=%s\nnetmask=%s\ngateway=%s\ndns=%s\n",
             netif.dhcp ? "yes" : "no", ip, mask, gw, dns);
    vfs_write_file_all("/etc/network.conf", "/", buf);
}

bool auth_login(const char *user, const char *pass)
{
    for (int i = 0; i < user_count; i++) {
        if (!strcmp(users[i].name, user) && !strcmp(users[i].password, pass)) {
            strncpy(current_user, user, sizeof(current_user) - 1);
            return true;
        }
    }
    return false;
}

void login_screen(void)
{
    vga_clear(VGA_ATTR_DEFAULT);
    print_banner();
    for (;;) {
        char user[32] = "", pass[64] = "";
        out_puts("blackOS login: ");
        read_line(user, sizeof(user), true);
        out_puts("Password: ");
        read_line(pass, sizeof(pass), false);
        if (auth_login(user, pass)) {
            out_printf("\nWelcome, %s!\n\n", current_user);
            break;
        }
        out_puts("\nLogin incorrect\n\n");
        task_sleep(50);
    }
}
