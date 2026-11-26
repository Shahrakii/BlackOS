#include <kernel.h>

/* Intel PRO/1000 (82540EM/82545EM) driver. Registers are accessed through
 * the PCI I/O BAR when available, otherwise the memory BAR is identity-mapped.
 */
#define E1000_CTRL   0x0000
#define E1000_STATUS 0x0008
#define E1000_EEPROM 0x0014
#define E1000_RCTL   0x0100
#define E1000_TCTL   0x0400
#define E1000_TIPG   0x0410
#define E1000_RDBAL  0x2800
#define E1000_RDBAH  0x2804
#define E1000_RDLEN  0x2808
#define E1000_RDH    0x2810
#define E1000_RDT    0x2818
#define E1000_TDBAL  0x3800
#define E1000_TDBAH  0x3804
#define E1000_TDLEN  0x3808
#define E1000_TDH    0x3810
#define E1000_TDT    0x3818
#define E1000_RXCSUM 0x5000
#define E1000_RAL    0x5400
#define E1000_RAH    0x5404

#define TX_RING 8
#define RX_RING 32
#define BUF_SIZE 2048

typedef struct {
    u64 addr;
    u16 length;
    u8 cso, cmd, sta, css;
    u16 special;
} __attribute__((packed)) tx_desc_t;

typedef struct {
    u64 addr;
    u16 length, status;
    u8 checksum, errors, special, reserved;
} __attribute__((packed)) rx_desc_t;

static volatile tx_desc_t tx_ring[TX_RING] __attribute__((aligned(16)));
static volatile rx_desc_t rx_ring[RX_RING] __attribute__((aligned(16)));
static u8 tx_buf[TX_RING][BUF_SIZE] __attribute__((aligned(16)));
static u8 rx_buf[RX_RING][BUF_SIZE] __attribute__((aligned(16)));

static u32 io_base;
static volatile u32 *mmio;
static u32 tx_head;
static u32 rx_tail;

/* 8254x I/O space is an 8-byte window: IOADDR at +0, IODATA at +4. */
static inline u32 rd(u32 reg)
{
    if (mmio) return mmio[reg / 4];
    outl(io_base, reg);
    return inl(io_base + 4);
}

static inline void wr(u32 reg, u32 val)
{
    if (mmio) { mmio[reg / 4] = val; return; }
    outl(io_base, reg);
    outl(io_base + 4, val);
}

static u16 eeprom_read(u8 addr)
{
    wr(E1000_EEPROM, 0x01 | ((u32)addr << 8));
    for (u32 i = 0; i < 100000; i++) {
        if (rd(E1000_EEPROM) & 0x10) return (u16)((rd(E1000_EEPROM) >> 16) & 0xFFFF);
    }
    return 0;
}

static bool read_mac(u8 *mac)
{
    u16 w0 = eeprom_read(0), w1 = eeprom_read(1), w2 = eeprom_read(2);
    mac[0] = (u8)(w0 & 0xFF);
    mac[1] = (u8)(w0 >> 8);
    mac[2] = (u8)(w1 & 0xFF);
    mac[3] = (u8)(w1 >> 8);
    mac[4] = (u8)(w2 & 0xFF);
    mac[5] = (u8)(w2 >> 8);
    bool valid = false;
    for (u32 i = 0; i < 6; i++) if (mac[i]) valid = true;
    if (!valid) {
        mac[0] = 0x00; mac[1] = 0x0C; mac[2] = 0x29;
        mac[3] = 0x12; mac[4] = 0x34; mac[5] = 0x56;
    }
    return valid;
}

bool e1000_init(u32 pci_addr)
{
    /* enable I/O space, memory space and bus mastering (required for DMA) */
    u32 cmd = pci_read32(pci_addr, 0x04);
    pci_write32(pci_addr, 0x04, (cmd | 0x07) & 0xFFFFFFFF);

    u32 bar0 = pci_read32(pci_addr, 0x10);
    io_base = 0;
    mmio = NULL;
    if (!(bar0 & 1) && (bar0 & ~0xF)) {
        mmio = (volatile u32 *)(bar0 & 0xFFFFF000);
        paging_map_mmio((u32)mmio, 0x20000);   /* 128 KiB register window */
    } else {
        /* emulators may move the I/O BAR - scan BAR1..BAR5 */
        for (u8 b = 1; b <= 5; b++) {
            u32 bar = pci_read32(pci_addr, 0x10 + b * 4);
            if ((bar & 1) && bar > 1) { io_base = bar & 0xFFFFFFFC; break; }
        }
        if (!io_base) {
            log_printf("e1000: no usable BAR");
            return false;
        }
    }

    /* reset */
    wr(E1000_CTRL, rd(E1000_CTRL) | (1u << 26));
    for (u32 i = 0; i < 10000; i++) pause();
    wr(E1000_CTRL, rd(E1000_CTRL) & ~(1u << 26));

    /* link up + auto-speed detection */
    wr(E1000_CTRL, (1u << 6) | (1u << 11));
    for (u32 i = 0; i < 1000000; i++) {
        if (rd(E1000_STATUS) & 0x02) break;
    }

    u8 mac[6];
    read_mac(mac);
    netif.mac[0] = mac[0]; netif.mac[1] = mac[1]; netif.mac[2] = mac[2];
    netif.mac[3] = mac[3]; netif.mac[4] = mac[4]; netif.mac[5] = mac[5];
    u32 ral = (u32)mac[0] | ((u32)mac[1] << 8) | ((u32)mac[2] << 16) | ((u32)mac[3] << 24);
    u32 rah = (u32)mac[4] | ((u32)mac[5] << 8) | (1u << 31);
    wr(E1000_RAL, ral);
    wr(E1000_RAH, rah);

    memset((void *)tx_ring, 0, sizeof(tx_ring));
    memset((void *)rx_ring, 0, sizeof(rx_ring));
    for (u32 i = 0; i < TX_RING; i++) tx_ring[i].addr = (u64)(u32)&tx_buf[i][0];
    for (u32 i = 0; i < RX_RING; i++) {
        rx_ring[i].addr = (u64)(u32)&rx_buf[i][0];
        rx_ring[i].length = BUF_SIZE;
        rx_ring[i].status = 0;
    }

    wr(E1000_TDBAL, (u32)&tx_ring[0]);
    wr(E1000_TDBAH, 0);
    wr(E1000_TDLEN, sizeof(tx_ring));
    wr(E1000_TDH, 0);
    wr(E1000_TDT, 0);
    wr(E1000_TCTL, (0x0Fu << 12) | 0x02);
    wr(E1000_TIPG, 0x00646020);

    wr(E1000_RDBAL, (u32)&rx_ring[0]);
    wr(E1000_RDBAH, 0);
    wr(E1000_RDLEN, sizeof(rx_ring));
    wr(E1000_RDH, 0);
    rx_tail = 0;                 /* first descriptor hardware will fill */
    wr(E1000_RDT, RX_RING - 1);
    wr(E1000_RXCSUM, 0);
    wr(E1000_RCTL, 0x8022);     /* EN | LPE | BAM (2 KiB buffers) */

    tx_head = 0;
    netif.pci_addr = pci_addr;
    netif.present = true;
    log_printf("e1000: %s registers at %p, MAC %02x:%02x:%02x:%02x:%02x:%02x",
               io_base ? "I/O" : "MMIO", io_base ? io_base : (u32)mmio,
               mac[0], mac[1], mac[2], mac[3], mac[4], mac[5]);
    return true;
}

void e1000_send(const u8 *frame, u16 len)
{
    if (!netif.present || len > BUF_SIZE) return;
    u32 idx = tx_head % TX_RING;
    memcpy(tx_buf[idx], frame, len);
    tx_ring[idx].length = len;
    tx_ring[idx].cso = 0;
    tx_ring[idx].cmd = 0x0B;     /* EOP | IFCS | RS */
    tx_ring[idx].sta = 0;
    tx_ring[idx].css = 0;
    tx_ring[idx].special = 0;
    tx_head++;
    wr(E1000_TDT, tx_head % TX_RING);
}

void e1000_poll(void)
{
    if (!netif.present) return;
    for (u32 i = 0; i < RX_RING; i++) {
        if (!(rx_ring[i].status & 0x01)) continue;
        u16 len = rx_ring[i].length;
        if (len && len <= BUF_SIZE) net_receive_frame((const u8 *)rx_buf[i], len);
        else netif.rx_dropped++;
        rx_ring[i].status = 0;
        rx_tail = (i + 1) % RX_RING;
        wr(E1000_RDT, rx_tail);
    }
}
