#ifndef BLACKOS_FS_H
#define BLACKOS_FS_H
#include <types.h>

#define VFS_FILE   1
#define VFS_DIR    2
#define VFS_PROC   3

#define NAME_BUF   64

#define O_RDONLY   0
#define O_WRONLY   1
#define O_RDWR     2
#define O_CREAT    4
#define O_APPEND   8

typedef struct vfs_node vfs_node_t;

typedef struct {
    int  (*read)(vfs_node_t *node, u32 offset, u8 *buf, u32 len);
    int  (*write)(vfs_node_t *node, u32 offset, const u8 *buf, u32 len);
    vfs_node_t *(*lookup)(vfs_node_t *node, const char *name);
    int  (*readdir)(vfs_node_t *node, u32 index, char *name, u32 *inode, u32 *type);
} vfs_ops_t;

struct vfs_node {
    char name[32];
    u32 type;
    u32 size;
    u32 inode;
    u32 uid, gid, mode;
    vfs_node_t *parent;
    const vfs_ops_t *ops;
    void *priv;
};

typedef struct {
    vfs_node_t *node;
    u32 pos;
    u32 flags;
} vfs_file_t;

/* VFS entry points */
void fs_init(void);
vfs_node_t *vfs_root(void);
vfs_node_t *vfs_lookup_path(const char *path, const char *cwd);
vfs_file_t *vfs_open(const char *path, const char *cwd, u32 flags);
int  vfs_read(vfs_file_t *f, void *buf, u32 len);
int  vfs_write(vfs_file_t *f, const void *buf, u32 len);
void vfs_close(vfs_file_t *f);
int  vfs_mkdir(const char *path, const char *cwd);
int  vfs_unlink(const char *path, const char *cwd);
int  vfs_truncate(const char *path, const char *cwd);
int  vfs_readdir(const char *path, const char *cwd, u32 index,
                 char *name, u32 *inode, u32 *type);
int  vfs_stat(const char *path, const char *cwd, vfs_node_t *out);
int  vfs_write_file_all(const char *path, const char *cwd, const char *data);
char *vfs_read_file_all(const char *path, const char *cwd);

/* bFS low-level API (used by the VFS layer) */
u32  bfs_root_ino(void);
int  bfs_get_inode(u32 ino, u32 *type, u32 *size);
int  bfs_read_data(u32 ino, u32 off, u8 *buf, u32 len);
int  bfs_write_data(u32 ino, u32 off, const u8 *buf, u32 len);
u32  bfs_lookup_dir(u32 dir_ino, const char *name);
int  bfs_create_node(u32 parent, const char *name, u32 type, u32 *ino_out);
int  bfs_delete_node(u32 parent, const char *name);
int  bfs_read_dir_entry(u32 ino, u32 index, char *name,
                        u32 *child_ino, u32 *type);
int  bfs_truncate(u32 ino);

/* bFS + procfs init */
void bfs_init(u32 lba, u32 total_sectors);
void procfs_init(void);
vfs_node_t *procfs_root(void);
vfs_node_t *procfs_lookup(const char *name);
void procfs_close(vfs_node_t *node);
int  procfs_readdir(u32 index, char *name, u32 *inode, u32 *type);

#endif
