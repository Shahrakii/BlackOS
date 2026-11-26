#include <kernel.h>

/* bFS - a deliberately small block filesystem for blackOS.
 * 512-byte blocks, 128-byte inodes, 28 direct block pointers (14 KiB/file).
 */
#define BFS_MAGIC1 "BLACKFS1"
#define INODE_MAX      128
#define INODES_PER_BLK 4
#define INODE_BLOCKS   (INODE_MAX / INODES_PER_BLK)
#define BITMAP_BLOCKS  64
#define DATA_START     (1 + INODE_BLOCKS + BITMAP_BLOCKS)
#define NAME_MAX       24
#define DIRENT_SIZE    32
#define MAX_PTRS       28

typedef struct {
    u32 type, size;
    u16 uid, gid, mode, reserved;
    u32 blocks[MAX_PTRS];
} inode_t;

_Static_assert(sizeof(inode_t) == 128, "bFS inode must be 128 bytes");

typedef struct {
    char magic[8];
    u32 total_blocks, inode_count, inode_start, bitmap_start, data_start;
    u32 free_blocks, version;
} super_t;

static super_t sb;
static u32 fs_lba;
static bool fs_ready;
static u8 bitmap[BITMAP_BLOCKS * 512];   /* covers up to 262144 blocks */

static u8 block_buf[512];
static u8 block_buf2[512];
static u32 fs_total_blocks;

static bool read_block(u32 n, u8 *buf)
{
    if (sb.total_blocks && n >= sb.total_blocks) return false;
    return ata_read(fs_lba + n, buf);
}

static bool write_block(u32 n, const u8 *buf)
{
    if (sb.total_blocks && n >= sb.total_blocks) return false;
    return ata_write(fs_lba + n, buf);
}

static void load_inode(u32 ino, inode_t *out)
{
    memset(out, 0, sizeof(*out));
    if (ino >= INODE_MAX) return;
    if (!read_block(sb.inode_start + ino / INODES_PER_BLK, block_buf)) return;
    memcpy(out, block_buf + (ino % INODES_PER_BLK) * 128, 128);
}

static void store_inode(u32 ino, const inode_t *in)
{
    if (ino >= INODE_MAX) return;
    if (!read_block(sb.inode_start + ino / INODES_PER_BLK, block_buf)) return;
    memcpy(block_buf + (ino % INODES_PER_BLK) * 128, in, 128);
    write_block(sb.inode_start + ino / INODES_PER_BLK, block_buf);
}

static bool bit_get(u32 b) { return (bitmap[b / 8] & (1 << (b % 8))) != 0; }
static void bit_set(u32 b) { bitmap[b / 8] |= (u8)(1 << (b % 8)); }
static void bit_clear(u32 b) { bitmap[b / 8] &= (u8)~(1 << (b % 8)); }

static void flush_bitmap(void)
{
    for (u32 i = 0; i < BITMAP_BLOCKS; i++)
        write_block(sb.bitmap_start + i, bitmap + i * 512);
}

static u32 alloc_block(void)
{
    for (u32 b = DATA_START; b < sb.total_blocks; b++) {
        if (!bit_get(b)) {
            bit_set(b);
            flush_bitmap();
            return b;
        }
    }
    return 0;
}

static void free_block(u32 b)
{
    if (b < DATA_START || b >= sb.total_blocks) return;
    bit_clear(b);
    flush_bitmap();
}

static u32 alloc_inode(void)
{
    inode_t in;
    for (u32 i = 1; i < INODE_MAX; i++) {
        load_inode(i, &in);
        if (in.type == 0) return i;
    }
    return 0;
}

static void write_super(void)
{
    memset(block_buf, 0, 512);
    memcpy(block_buf, &sb, sizeof(sb));
    write_block(0, block_buf);
}

static void format(void)
{
    memset(&sb, 0, sizeof(sb));
    memcpy(sb.magic, BFS_MAGIC1, 8);
    sb.total_blocks = fs_total_blocks;
    sb.inode_count = INODE_MAX;
    sb.inode_start = 1;
    sb.bitmap_start = 1 + INODE_BLOCKS;
    sb.data_start = DATA_START;
    sb.version = 1;
    write_super();

    memset(block_buf, 0, 512);
    for (u32 b = 1; b < DATA_START; b++) write_block(b, block_buf);
    memset(bitmap, 0, sizeof(bitmap));
    for (u32 b = 0; b < DATA_START; b++) bit_set(b);
    flush_bitmap();

    inode_t root;
    memset(&root, 0, sizeof(root));
    root.type = 2;
    root.size = 0;
    root.uid = root.gid = 0;
    root.mode = 0755;
    store_inode(0, &root);
    fs_ready = true;
    log_printf("bfs: formatted %d blocks, %d inodes", sb.total_blocks, INODE_MAX);
}

void bfs_init(u32 lba, u32 total_sectors)
{
    fs_lba = lba;
    fs_total_blocks = total_sectors - lba;
    fs_ready = false;
    if (total_sectors <= lba) {
        log_printf("bfs: invalid disk geometry");
        return;
    }
    if (!read_block(0, block_buf)) {
        log_printf("bfs: cannot read superblock at LBA %d - formatting blank disk", lba);
        u32 ino;
        format();
        if (!bfs_lookup_dir(0, "etc")) bfs_create_node(0, "etc", 2, &ino);
        if (!bfs_lookup_dir(0, "home")) bfs_create_node(0, "home", 2, &ino);
        return;
    }
    memcpy(&sb, block_buf, sizeof(sb));
    if (memcmp(sb.magic, BFS_MAGIC1, 8) != 0) {
        log_printf("bfs: no filesystem found, formatting");
        format();
    } else {
        fs_ready = true;
        for (u32 i = 0; i < BITMAP_BLOCKS; i++) {
            if (!read_block(sb.bitmap_start + i, bitmap + i * 512)) {
                log_printf("bfs: bitmap read failed at block %d", i);
                fs_ready = false;
                break;
            }
        }
        log_printf("bfs: mounted %d blocks, %d inodes, version %d",
                   sb.total_blocks, sb.inode_count, sb.version);
    }
    if (fs_ready) {
        u32 ino;
        if (!bfs_lookup_dir(0, "etc")) bfs_create_node(0, "etc", 2, &ino);
        if (!bfs_lookup_dir(0, "home")) bfs_create_node(0, "home", 2, &ino);
    }
}

u32 bfs_root_ino(void) { return 0; }

int bfs_get_inode(u32 ino, u32 *type, u32 *size)
{
    inode_t in;
    if (!fs_ready || ino >= INODE_MAX) return -1;
    load_inode(ino, &in);
    if (!in.type) return -1;
    if (type) *type = in.type;
    if (size) *size = in.size;
    return 0;
}

int bfs_read_data(u32 ino, u32 off, u8 *buf, u32 len)
{
    inode_t in;
    u32 done = 0;
    if (!fs_ready || ino >= INODE_MAX) return -1;
    load_inode(ino, &in);
    if (!in.type || in.type == 2) return -1;
    if (off >= in.size) return 0;
    if (off + len > in.size) len = in.size - off;

    while (done < len) {
        u32 idx = (off + done) / 512;
        u32 pos = (off + done) % 512;
        u32 chunk = len - done;
        if (chunk > 512 - pos) chunk = 512 - pos;
        if (idx >= MAX_PTRS || !in.blocks[idx]) break;
        if (!read_block(in.blocks[idx], block_buf2)) return -1;
        memcpy(buf + done, block_buf2 + pos, chunk);
        done += chunk;
    }
    return (int)done;
}

int bfs_write_data(u32 ino, u32 off, const u8 *buf, u32 len)
{
    inode_t in;
    u32 done = 0;
    if (!fs_ready || ino >= INODE_MAX) return -1;
    load_inode(ino, &in);
    if (!in.type || in.type == 2) return -1;

    while (done < len) {
        u32 idx = (off + done) / 512;
        u32 pos = (off + done) % 512;
        u32 chunk = len - done;
        if (chunk > 512 - pos) chunk = 512 - pos;
        if (idx >= MAX_PTRS) break;
        if (!in.blocks[idx]) {
            in.blocks[idx] = alloc_block();
            if (!in.blocks[idx]) break;
            memset(block_buf2, 0, 512);
        } else if (!read_block(in.blocks[idx], block_buf2)) {
            return -1;
        }
        memcpy(block_buf2 + pos, buf + done, chunk);
        if (!write_block(in.blocks[idx], block_buf2)) return -1;
        done += chunk;
    }
    if (done && off + done > in.size) in.size = off + done;
    store_inode(ino, &in);
    return (int)done;
}

u32 bfs_lookup_dir(u32 dir_ino, const char *name)
{
    inode_t in;
    if (!fs_ready) return 0;
    load_inode(dir_ino, &in);
    if (in.type != 2) return 0;
    u32 per_block = 512 / DIRENT_SIZE;
    for (u32 b = 0; b < MAX_PTRS && in.blocks[b]; b++) {
        if (!read_block(in.blocks[b], block_buf2)) return 0;
        for (u32 e = 0; e < per_block; e++) {
            u8 *p = block_buf2 + e * DIRENT_SIZE;
            if (!(p[24] | p[25] | p[26] | p[27])) continue;
            if (strncmp((const char *)p, name, NAME_MAX) == 0) {
                u32 ino = p[24] | ((u32)p[25] << 8) | ((u32)p[26] << 16) |
                          ((u32)p[27] << 24);
                return ino;
            }
        }
    }
    return 0;
}

static int add_dirent(u32 dir_ino, const char *name, u32 child, u32 type)
{
    inode_t in;
    load_inode(dir_ino, &in);
    u32 per_block = 512 / DIRENT_SIZE;
    for (u32 b = 0; b < MAX_PTRS && in.blocks[b]; b++) {
        if (!read_block(in.blocks[b], block_buf2)) return -1;
        for (u32 e = 0; e < per_block; e++) {
            u8 *p = block_buf2 + e * DIRENT_SIZE;
            if (p[28]) continue;             /* used slot */
            memset(p, 0, DIRENT_SIZE);
            strncpy((char *)p, name, NAME_MAX);
            p[24] = (u8)(child & 0xFF);
            p[25] = (u8)((child >> 8) & 0xFF);
            p[26] = (u8)((child >> 16) & 0xFF);
            p[27] = (u8)((child >> 24) & 0xFF);
            p[28] = (u8)type;
            write_block(in.blocks[b], block_buf2);
            return 0;
        }
    }
    /* grow directory by one block */
    u32 slot = in.size / DIRENT_SIZE;
    u32 blk = slot / per_block;
    if (blk >= MAX_PTRS) return -1;
    if (!in.blocks[blk]) {
        in.blocks[blk] = alloc_block();
        if (!in.blocks[blk]) return -1;
        memset(block_buf2, 0, 512);
        write_block(in.blocks[blk], block_buf2);
    }
    store_inode(dir_ino, &in);
    return add_dirent(dir_ino, name, child, type);
}

int bfs_create_node(u32 parent, const char *name, u32 type, u32 *ino_out)
{
    inode_t in;
    u32 ino;
    if (!fs_ready || strlen(name) > NAME_MAX) return -1;
    if (bfs_lookup_dir(parent, name)) return -1;
    ino = alloc_inode();
    if (!ino) return -1;
    memset(&in, 0, sizeof(in));
    in.type = type;
    in.size = 0;
    in.uid = 0;
    in.gid = 0;
    in.mode = (type == 2) ? 0755 : 0644;
    store_inode(ino, &in);
    if (add_dirent(parent, name, ino, type) != 0) return -1;
    if (ino_out) *ino_out = ino;
    return 0;
}

int bfs_delete_node(u32 parent, const char *name)
{
    inode_t in;
    u32 ino = bfs_lookup_dir(parent, name);
    if (!ino) return -1;
    load_inode(ino, &in);
    for (u32 i = 0; i < MAX_PTRS; i++) if (in.blocks[i]) free_block(in.blocks[i]);
    memset(&in, 0, sizeof(in));
    store_inode(ino, &in);

    load_inode(parent, &in);
    u32 per_block = 512 / DIRENT_SIZE;
    for (u32 b = 0; b < MAX_PTRS && in.blocks[b]; b++) {
        if (!read_block(in.blocks[b], block_buf2)) continue;
        for (u32 e = 0; e < per_block; e++) {
            u8 *p = block_buf2 + e * DIRENT_SIZE;
            if (p[28] && strncmp((const char *)p, name, NAME_MAX) == 0) {
                p[28] = 0;
                write_block(in.blocks[b], block_buf2);
                return 0;
            }
        }
    }
    return -1;
}

int bfs_truncate(u32 ino)
{
    inode_t in;
    if (!fs_ready || ino >= INODE_MAX) return -1;
    load_inode(ino, &in);
    for (u32 i = 0; i < MAX_PTRS; i++) {
        if (in.blocks[i]) free_block(in.blocks[i]);
        in.blocks[i] = 0;
    }
    in.size = 0;
    store_inode(ino, &in);
    return 0;
}

int bfs_read_dir_entry(u32 ino, u32 index, char *name, u32 *child, u32 *type)
{
    inode_t in;
    u32 per_block = 512 / DIRENT_SIZE;
    if (!fs_ready) return -1;
    load_inode(ino, &in);
    if (in.type != 2 || index >= MAX_PTRS * per_block) return -1;
    u32 b = index / per_block, e = index % per_block;
    if (b >= MAX_PTRS || !in.blocks[b]) return -1;
    if (!read_block(in.blocks[b], block_buf2)) return -1;
    u8 *p = block_buf2 + e * DIRENT_SIZE;
    if (!p[28]) return 0;
    strncpy(name, (const char *)p, NAME_MAX);
    name[NAME_MAX] = 0;
    *child = p[24] | ((u32)p[25] << 8) | ((u32)p[26] << 16) | ((u32)p[27] << 24);
    *type = p[28];
    return 1;
}
