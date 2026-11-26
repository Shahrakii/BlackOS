#include <kernel.h>

typedef void (*gen_fn)(char *, u32);

static void gen_cpuinfo(char *b, u32 n)
{
    ksprintf(b, "processor\t: 0\nvendor_id\t: %s\nmodel name\t: %s\n"
                "cpu family\t: %d\nmodel\t\t: %d\nstepping\t: %d\n"
                "cpu MHz\t\t: %d\nbogomips\t: %d\nflags\t\t: fpu vme de pse tsc msr pae cx8 apic sep mtrr pge mca cmov pat\n",
             cpuinfo.vendor, cpuinfo.brand, cpuinfo.family, cpuinfo.model,
             cpuinfo.stepping, cpuinfo.bogomips, cpuinfo.bogomips);
    (void)n;
}

static void gen_meminfo(char *b, u32 n)
{
    u32 total = pmm_total_pages() * 4;
    u32 free = pmm_free_pages() * 4;
    ksprintf(b, "MemTotal:       %8d kB\nMemFree:        %8d kB\n"
                "MemAvailable:   %8d kB\nBuffers:        %8d kB\n"
                "HeapUsed:       %8d kB\nKernelEnd:      0x%08x\n",
             total, free, free, 0, heap_used() / 1024, (u32)&_kernel_end);
    (void)n;
}

static void gen_version(char *b, u32 n)
{
    ksprintf(b, "blackOS 0.1 (from-scratch 32-bit kernel)\n"
                "clang cross-build / BIOS MBR bootloader / bFS root\n");
    (void)n;
}

static void gen_uptime(char *b, u32 n)
{
    ksprintf(b, "%d.%02d %d.%02d\n", ticks / 100, (ticks % 100) / 10,
             ticks / 100, (ticks % 100) / 10);
    (void)n;
}

static void gen_mounts(char *b, u32 n)
{
    ksprintf(b, "/dev/hda on / type bfs (rw)\nproc on /proc type proc (ro)\n");
    (void)n;
}

static void gen_net(char *b, u32 n)
{
    char ip[16];
    format_ip(netif.ip, ip);
    ksprintf(b, "eth0: <%s> %s mac=%02x:%02x:%02x:%02x:%02x:%02x\n"
                "     RX packets=%d bytes=%d dropped=%d\n"
                "     TX packets=%d bytes=%d\n",
             netif.present ? "UP,RUNNING" : "DOWN", ip,
             netif.mac[0], netif.mac[1], netif.mac[2],
             netif.mac[3], netif.mac[4], netif.mac[5],
             netif.rx_packets, netif.rx_bytes, netif.rx_dropped,
             netif.tx_packets, netif.tx_bytes);
    (void)n;
}

static void gen_interrupts(char *b, u32 n)
{
    ksprintf(b, "  0: %8d  timer\n  1: %8d  keyboard\n", ticks, ticks);
    (void)n;
}

static void gen_filesystems(char *b, u32 n)
{
    ksprintf(b, "nodev\tbfs\nnodev\tproc\n");
    (void)n;
}

static const struct {
    const char *name;
    gen_fn gen;
} proc_entries[] = {
    { "cpuinfo", gen_cpuinfo },
    { "meminfo", gen_meminfo },
    { "version", gen_version },
    { "uptime", gen_uptime },
    { "mounts", gen_mounts },
    { "net", gen_net },
    { "interrupts", gen_interrupts },
    { "filesystems", gen_filesystems },
};

static char proc_buffer[4096];

static int proc_read(vfs_node_t *node, u32 off, u8 *buf, u32 len)
{
    u32 idx = (u32)(u32)node->priv;
    if (idx >= ARRAY_SIZE(proc_entries)) return -1;
    proc_entries[idx].gen(proc_buffer, sizeof(proc_buffer));
    u32 total = strlen(proc_buffer);
    if (off >= total) return 0;
    if (off + len > total) len = total - off;
    memcpy(buf, proc_buffer + off, len);
    return (int)len;
}

static int proc_write(vfs_node_t *node, u32 off, const u8 *buf, u32 len)
{
    (void)node; (void)off; (void)buf; (void)len;
    return -1;
}

static const vfs_ops_t proc_ops = {
    .read = proc_read,
    .write = proc_write,
    .lookup = NULL,
    .readdir = NULL,
};

void procfs_init(void)
{
    log_printf("procfs: %d virtual files registered", ARRAY_SIZE(proc_entries));
}

vfs_node_t *procfs_root(void)
{
    static vfs_node_t root = { "proc", VFS_DIR, 0, 0, 0, 0, 0555, NULL, NULL, NULL };
    return &root;
}

vfs_node_t *procfs_lookup(const char *name)
{
    if (!name || !*name) {
        vfs_node_t *n = kmalloc(sizeof(vfs_node_t));
        if (!n) return NULL;
        memcpy(n, procfs_root(), sizeof(*n));
        return n;
    }
    for (u32 i = 0; i < ARRAY_SIZE(proc_entries); i++) {
        if (!strcmp(name, proc_entries[i].name)) {
            vfs_node_t *n = kmalloc(sizeof(vfs_node_t));
            if (!n) return NULL;
            memset(n, 0, sizeof(*n));
            strcpy(n->name, proc_entries[i].name);
            n->type = VFS_PROC;
            n->size = 4096;
            n->mode = 0444;
            n->ops = &proc_ops;
            n->priv = (void *)(u32)i;
            return n;
        }
    }
    return NULL;
}

void procfs_close(vfs_node_t *node) { (void)node; }

int procfs_readdir(u32 index, char *name, u32 *inode, u32 *type)
{
    if (index == 0 || index == 1) {
        strcpy(name, index == 0 ? "." : "..");
        if (inode) *inode = 0;
        if (type) *type = 2;
        return 0;
    }
    u32 i = index - 2;
    if (i >= ARRAY_SIZE(proc_entries)) return -1;
    strcpy(name, proc_entries[i].name);
    if (inode) *inode = 0x100 + i;
    if (type) *type = VFS_PROC;
    return 0;
}
