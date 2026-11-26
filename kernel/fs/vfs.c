#include <kernel.h>

static vfs_node_t root_node = {
    "", VFS_DIR, 0, 0, 0, 0, 0755, NULL, NULL, NULL
};

vfs_node_t *vfs_root(void) { return &root_node; }

static const char *next_component(const char **p, char *buf, u32 max)
{
    const char *s = *p;
    while (*s == '/') s++;
    if (!*s) { *p = s; return NULL; }
    const char *start = s;
    while (*s && *s != '/') s++;
    u32 len = (u32)(s - start);
    if (len >= max) len = max - 1;
    memcpy(buf, start, len);
    buf[len] = 0;
    *p = s;
    return buf;
}

static void normalize(const char *path, const char *cwd, char *out, u32 outsz)
{
    char tmp[512];
    u32 n = 0;
    if (!path || !*path) path = ".";
    if (path[0] == '/') {
        tmp[0] = 0;
    } else {
        strncpy(tmp, cwd ? cwd : "/", sizeof(tmp) - 1);
    }
    n = strlen(tmp);
    if (n && tmp[n - 1] != '/') { tmp[n++] = '/'; tmp[n] = 0; }
    strncat(tmp, path, sizeof(tmp) - n - 1);

    out[0] = '/';
    out[1] = 0;
    const char *p = tmp;
    char comp[64];
    while (next_component(&p, comp, sizeof(comp))) {
        if (!strcmp(comp, ".")) continue;
        if (!strcmp(comp, "..")) {
            char *slash = strrchr(out, '/');
            if (slash && slash != out) *slash = 0;
            continue;
        }
        if (strlen(out) + strlen(comp) + 2 < outsz) {
            if (out[1]) strcat(out, "/");
            strcat(out, comp);
        }
    }
}

static vfs_node_t *bfs_node_at(u32 ino, const char *name)
{
    u32 type = 0, size = 0;
    if (bfs_get_inode(ino, &type, &size) != 0) return NULL;
    vfs_node_t *n = kmalloc(sizeof(vfs_node_t));
    if (!n) return NULL;
    memset(n, 0, sizeof(*n));
    strncpy(n->name, name ? name : "", sizeof(n->name) - 1);
    n->type = type;
    n->size = size;
    n->inode = ino;
    n->mode = 0644;
    n->uid = n->gid = 0;
    return n;
}

vfs_node_t *vfs_lookup_path(const char *path, const char *cwd)
{
    char full[512];
    normalize(path, cwd, full, sizeof(full));
    if (!strncmp(full, "/proc", 5) && (full[5] == 0 || full[5] == '/')) {
        return procfs_lookup(full[5] ? full + 6 : "");
    }

    u32 ino = 0;
    const char *p = full;
    char comp[64];
    char last[64] = "";
    while (next_component(&p, comp, sizeof(comp))) {
        u32 child = bfs_lookup_dir(ino, comp);
        if (!child) return NULL;
        ino = child;
        strncpy(last, comp, sizeof(last) - 1);
    }
    return bfs_node_at(ino, last);
}

static int split_parent(const char *full, char *parent, char *base)
{
    char *slash = strrchr(full, '/');
    if (!slash) return -1;
    if (slash == full) {
        strcpy(parent, "/");
    } else {
        u32 len = (u32)(slash - full);
        memcpy(parent, full, len);
        parent[len] = 0;
    }
    strcpy(base, slash + 1);
    return base[0] ? 0 : -1;
}

vfs_file_t *vfs_open(const char *path, const char *cwd, u32 flags)
{
    char full[512];
    normalize(path, cwd, full, sizeof(full));
    vfs_node_t *node = vfs_lookup_path(full, "/");

    if (!node && (flags & O_CREAT)) {
        char parent[512], base[64];
        if (split_parent(full, parent, base) != 0) return NULL;
        vfs_node_t *pnode = vfs_lookup_path(parent, "/");
        if (!pnode || pnode->type != VFS_DIR) return NULL;
        u32 ino;
        if (bfs_create_node(pnode->inode, base, VFS_FILE, &ino) != 0) return NULL;
        kfree(pnode);
        node = bfs_node_at(ino, base);
    }
    if (!node) return NULL;

    vfs_file_t *f = kmalloc(sizeof(vfs_file_t));
    if (!f) { kfree(node); return NULL; }
    f->node = node;
    f->flags = flags;
    f->pos = (flags & O_APPEND) ? node->size : 0;
    return f;
}

int vfs_read(vfs_file_t *f, void *buf, u32 len)
{
    if (!f || !f->node) return -1;
    if (f->node->type == VFS_PROC) {
        int n = f->node->ops->read(f->node, f->pos, (u8 *)buf, len);
        if (n > 0) f->pos += (u32)n;
        return n;
    }
    if (f->node->type != VFS_FILE) return -1;
    if (f->pos >= f->node->size) return 0;
    if (f->pos + len > f->node->size) len = f->node->size - f->pos;
    int n = bfs_read_data(f->node->inode, f->pos, (u8 *)buf, len);
    if (n > 0) f->pos += (u32)n;
    return n;
}

int vfs_write(vfs_file_t *f, const void *buf, u32 len)
{
    if (!f || !f->node) return -1;
    if (f->node->type == VFS_PROC) return -1;
    if (f->node->type != VFS_FILE) return -1;
    int n = bfs_write_data(f->node->inode, f->pos, (const u8 *)buf, len);
    if (n > 0) {
        f->pos += (u32)n;
        if (f->pos > f->node->size) f->node->size = f->pos;
    }
    return n;
}

void vfs_close(vfs_file_t *f)
{
    if (!f) return;
    if (f->node && f->node->type == VFS_PROC) procfs_close(f->node);
    kfree(f->node);
    kfree(f);
}

int vfs_mkdir(const char *path, const char *cwd)
{
    char full[512];
    normalize(path, cwd, full, sizeof(full));
    char parent[512], base[64];
    if (split_parent(full, parent, base) != 0) return -1;
    vfs_node_t *p = vfs_lookup_path(parent, "/");
    if (!p || p->type != VFS_DIR) return -1;
    int r = bfs_create_node(p->inode, base, VFS_DIR, NULL);
    kfree(p);
    return r;
}

int vfs_unlink(const char *path, const char *cwd)
{
    char full[512];
    normalize(path, cwd, full, sizeof(full));
    if (!strcmp(full, "/")) return -1;
    char parent[512], base[64];
    if (split_parent(full, parent, base) != 0) return -1;
    vfs_node_t *p = vfs_lookup_path(parent, "/");
    if (!p || p->type != VFS_DIR) return -1;
    int r = bfs_delete_node(p->inode, base);
    kfree(p);
    return r;
}

int vfs_truncate(const char *path, const char *cwd)
{
    vfs_node_t *n = vfs_lookup_path(path, cwd);
    if (!n || n->type != VFS_FILE) return -1;
    int r = bfs_truncate(n->inode);
    kfree(n);
    return r;
}

int vfs_readdir(const char *path, const char *cwd, u32 index,
                char *name, u32 *inode, u32 *type)
{
    char full[512];
    normalize(path, cwd, full, sizeof(full));
    if (!strncmp(full, "/proc", 5) && (full[5] == 0 || full[5] == '/'))
        return procfs_readdir(index, name, inode, type);

    vfs_node_t *n = vfs_lookup_path(full, "/");
    if (!n || n->type != VFS_DIR) return -1;
    u32 child = 0, t = 0;
    char entry[NAME_BUF];
    int r = bfs_read_dir_entry(n->inode, index, entry, &child, &t);
    kfree(n);
    if (r < 0) return -1;
    strncpy(name, entry, NAME_BUF - 1);
    name[NAME_BUF - 1] = 0;
    if (inode) *inode = child;
    if (type) *type = t;
    return 0;
}

int vfs_stat(const char *path, const char *cwd, vfs_node_t *out)
{
    vfs_node_t *n = vfs_lookup_path(path, cwd);
    if (!n) return -1;
    memcpy(out, n, sizeof(*out));
    kfree(n);
    return 0;
}

char *vfs_read_file_all(const char *path, const char *cwd)
{
    vfs_node_t *n = vfs_lookup_path(path, cwd);
    if (!n || n->type != VFS_FILE) return NULL;
    u32 len = n->size;
    kfree(n);
    if (len > 65536) len = 65536;
    char *buf = kmalloc(len + 1);
    if (!buf) return NULL;
    vfs_file_t *f = vfs_open(path, cwd, O_RDONLY);
    if (!f) { kfree(buf); return NULL; }
    int got = vfs_read(f, buf, len);
    vfs_close(f);
    if (got < 0) { kfree(buf); return NULL; }
    buf[got] = 0;
    return buf;
}

int vfs_write_file_all(const char *path, const char *cwd, const char *data)
{
    vfs_truncate(path, cwd);
    vfs_file_t *f = vfs_open(path, cwd, O_WRONLY | O_CREAT);
    if (!f) return -1;
    int n = vfs_write(f, data, strlen(data));
    vfs_close(f);
    return n;
}

void fs_init(void)
{
    bfs_init(boot_info ? boot_info->fs_lba : 1024,
             boot_info ? boot_info->disk_sectors : 5760);
    procfs_init();
    log_printf("vfs: root mounted on bFS, procfs at /proc");
}
