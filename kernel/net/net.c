#include <kernel.h>

net_if_t netif;
arp_entry_t arp_cache[ARP_CACHE_SIZE];
ping_state_t ping_state;
static u32 arp_slot;
static u32 dhcp_xid = 0x12345678;
static u32 dhcp_server_ip;
static u32 dhcp_requested_ip;
static u32 dhcp_last_try;

static u8 frame_buf[2048];
static u8 ip_buf[2048];
static u8 udp_buf[2048];
static u8 dhcp_pkt[512];

static u16 read16be(const u8 *p) { return (u16)((p[0] << 8) | p[1]); }
static u32 read32be(const u8 *p)
{
    return ((u32)p[0] << 24) | ((u32)p[1] << 16) | ((u32)p[2] << 8) | p[3];
}
static void write16be(u8 *p, u16 v) { p[0] = (u8)(v >> 8); p[1] = (u8)v; }
static void write32be(u8 *p, u32 v)
{
    p[0] = (u8)(v >> 24); p[1] = (u8)(v >> 16);
    p[2] = (u8)(v >> 8); p[3] = (u8)v;
}

static u16 checksum(const u8 *data, u32 len)
{
    u32 sum = 0;
    u32 i = 0;
    for (; i + 1 < len; i += 2) sum += ((u32)data[i] << 8) | data[i + 1];
    if (i < len) sum += (u32)data[i] << 8;
    while (sum >> 16) sum = (sum & 0xFFFF) + (sum >> 16);
    return (u16)(~sum & 0xFFFF);
}

u32 parse_ip(const char *s)
{
    u32 result = 0;
    for (u32 part = 0; part < 4; part++) {
        u32 v = 0;
        while (isdigit_char(*s)) { v = v * 10 + (u32)(*s - '0'); s++; }
        result = (result << 8) | (v & 0xFF);
        if (part < 3) {
            if (*s != '.') return 0;
            s++;
        }
    }
    return result;
}

void format_ip(u32 ip, char *out)
{
    ksprintf(out, "%d.%d.%d.%d", (ip >> 24) & 0xFF, (ip >> 16) & 0xFF,
             (ip >> 8) & 0xFF, ip & 0xFF);
}

/* ---------------- ARP ---------------- */

void arp_cache_add(u32 ip, const u8 *mac)
{
    if (!ip) return;
    for (u32 i = 0; i < ARP_CACHE_SIZE; i++) {
        if (arp_cache[i].valid && arp_cache[i].ip == ip) {
            memcpy(arp_cache[i].mac, mac, 6);
            arp_cache[i].age = ticks;
            return;
        }
    }
    memcpy(arp_cache[arp_slot].mac, mac, 6);
    arp_cache[arp_slot].ip = ip;
    arp_cache[arp_slot].age = ticks;
    arp_cache[arp_slot].valid = true;
    arp_slot = (arp_slot + 1) % ARP_CACHE_SIZE;
}

bool arp_lookup(u32 ip, u8 *mac_out)
{
    for (u32 i = 0; i < ARP_CACHE_SIZE; i++) {
        if (arp_cache[i].valid && arp_cache[i].ip == ip &&
            (u32)(ticks - arp_cache[i].age) < 3000) {
            memcpy(mac_out, arp_cache[i].mac, 6);
            return true;
        }
    }
    return false;
}

void net_send_ethernet(const u8 *dst_mac, u16 ethertype, const u8 *payload, u16 len)
{
    if (!netif.present || len + 14 > sizeof(frame_buf)) return;
    memcpy(frame_buf, dst_mac, 6);
    memcpy(frame_buf + 6, netif.mac, 6);
    write16be(frame_buf + 12, ethertype);
    memcpy(frame_buf + 14, payload, len);
    e1000_send(frame_buf, (u16)(len + 14));
}

void arp_request(u32 target_ip)
{
    u8 pkt[28];
    memset(pkt, 0, sizeof(pkt));
    write16be(pkt, 1);
    write16be(pkt + 2, 0x0800);
    pkt[4] = 6;
    pkt[5] = 4;
    write16be(pkt + 6, ARP_REQUEST);
    memcpy(pkt + 8, netif.mac, 6);
    write32be(pkt + 14, netif.ip);
    write32be(pkt + 24, target_ip);
    const u8 bcast[6] = { 0xFF, 0xFF, 0xFF, 0xFF, 0xFF, 0xFF };
    net_send_ethernet(bcast, ETHERTYPE_ARP, pkt, 28);
    netif.tx_packets++;
}

static void handle_arp(const u8 *p, u16 len)
{
    if (len < 28) return;
    u16 oper = read16be(p + 6);
    u32 spa = read32be(p + 14);
    u32 tpa = read32be(p + 24);
    if (spa) arp_cache_add(spa, p + 8);
    if (oper == ARP_REQUEST && tpa == netif.ip) {
        u8 reply[28];
        memcpy(reply, p, 28);
        write16be(reply + 6, ARP_REPLY);
        memcpy(reply + 8, netif.mac, 6);
        write32be(reply + 14, netif.ip);
        memcpy(reply + 18, p + 8, 6);
        write32be(reply + 24, spa);
        net_send_ethernet(p + 8, ETHERTYPE_ARP, reply, 28);
        netif.tx_packets++;
    }
}

/* ---------------- IPv4 / ICMP / UDP ---------------- */

static void ip_send_raw(u32 dst, u32 src, u8 proto, const u8 *payload, u16 len)
{
    if (len + 20 > sizeof(ip_buf)) return;
    memset(ip_buf, 0, 20);
    ip_buf[0] = 0x45;
    write16be(ip_buf + 2, (u16)(20 + len));
    write16be(ip_buf + 4, 0x1234);
    write16be(ip_buf + 6, 0x4000);
    ip_buf[8] = 64;
    ip_buf[9] = proto;
    write32be(ip_buf + 12, src);
    write32be(ip_buf + 16, dst);
    write16be(ip_buf + 10, checksum(ip_buf, 20));
    memcpy(ip_buf + 20, payload, len);
    u16 total = (u16)(20 + len);

    u8 mac[6];
    const u8 bcast[6] = { 0xFF, 0xFF, 0xFF, 0xFF, 0xFF, 0xFF };
    if (dst == 0xFFFFFFFF) {
        memcpy(mac, bcast, 6);
    } else if (!arp_lookup(dst, mac)) {
        u32 next = dst;
        if ((dst & netif.netmask) != (netif.ip & netif.netmask) && netif.gateway)
            next = netif.gateway;
        if (!arp_lookup(next, mac)) {
            arp_request(next);
            return;
        }
    }
    net_send_ethernet(mac, ETHERTYPE_IPV4, ip_buf, total);
    netif.tx_packets++;
    netif.tx_bytes += total;
}

void ip_send(u32 dst, u8 proto, const u8 *payload, u16 len)
{
    ip_send_raw(dst, netif.ip, proto, payload, len);
}

void icmp_echo_request(u32 dst)
{
    u8 pkt[64];
    memset(pkt, 0, sizeof(pkt));
    pkt[0] = 8;
    pkt[1] = 0;
    write16be(pkt + 4, 0x424F);
    write16be(pkt + 6, (u16)ping_state.seq);
    strcpy((char *)pkt + 8, "blackOS ping");
    write16be(pkt + 2, checksum(pkt, sizeof(pkt)));
    ip_send(dst, IP_PROTO_ICMP, pkt, sizeof(pkt));
    ping_state.sent++;
    ping_state.seq++;
}

void udp_send(u32 dst, u16 src_port, u16 dst_port, const u8 *data, u16 len)
{
    if (len + 8 > sizeof(udp_buf)) return;
    write16be(udp_buf, src_port);
    write16be(udp_buf + 2, dst_port);
    write16be(udp_buf + 4, (u16)(len + 8));
    write16be(udp_buf + 6, 0);
    memcpy(udp_buf + 8, data, len);
    ip_send(dst, IP_PROTO_UDP, udp_buf, (u16)(len + 8));
}

static void handle_icmp(const u8 *p, u16 len, u32 src_ip)
{
    if (len < 8) return;
    if (p[0] == 8) {
        u8 reply[64];
        u32 n = len > sizeof(reply) ? sizeof(reply) : len;
        memcpy(reply, p, n);
        reply[0] = 0;
        reply[2] = reply[3] = 0;
        write16be(reply + 2, checksum(reply, n));
        ip_send(src_ip, 1, reply, (u16)n);
    } else if (p[0] == 0) {
        ping_state.received++;
        ping_state.last_reply_ticks = ticks;
    }
}

static void handle_udp(const u8 *p, u16 len, u32 src_ip)
{
    if (len < 8) return;
    u16 sport = read16be(p), dport = read16be(p + 2);
    if ((sport == 67 && dport == 68) || dport == 68) {
        dhcp_handle(p, len);
    } else if (dport == 7) {
        udp_send(src_ip, 7, sport, p + 8, (u16)(len - 8));
    }
}

static void handle_ip(const u8 *p, u16 len)
{
    if (len < 20 || (p[0] >> 4) != 4) return;
    u16 hlen = (u16)((p[0] & 0x0F) * 4);
    if (hlen < 20 || hlen > len) return;
    u32 dst = read32be(p + 16);
    if (dst != netif.ip && dst != 0xFFFFFFFF &&
        (netif.netmask && (dst & netif.netmask) != (netif.ip & netif.netmask)))
        return;
    u32 src = read32be(p + 12);
    u8 proto = p[9];
    u16 plen = (u16)(len - hlen);
    if (proto == IP_PROTO_ICMP) handle_icmp(p + hlen, plen, src);
    else if (proto == IP_PROTO_UDP) handle_udp(p + hlen, plen, src);
}

void net_receive_frame(const u8 *frame, u16 len)
{
    netif.rx_packets++;
    netif.rx_bytes += len;
    if (len < 14) return;
    u16 type = read16be(frame + 12);
    if (type == ETHERTYPE_ARP) {
        if (memcmp(frame + 6, netif.mac, 6) == 0 ||
            frame[0] == 0xFF) handle_arp(frame + 14, (u16)(len - 14));
    } else if (type == ETHERTYPE_IPV4) {
        handle_ip(frame + 14, (u16)(len - 14));
    }
}

/* ---------------- DHCP ---------------- */

static void dhcp_build(u8 *pkt, u8 msg_type, u32 requested, u32 server)
{
    memset(pkt, 0, 512);
    pkt[0] = 1; pkt[1] = 1; pkt[2] = 6; pkt[3] = 0;
    write32be(pkt + 4, dhcp_xid);
    write16be(pkt + 10, 0x8000);
    memcpy(pkt + 28, netif.mac, 6);
    pkt[236] = 0x63; pkt[237] = 0x82; pkt[238] = 0x53; pkt[239] = 0x63;
    u8 *o = pkt + 240;
    *o++ = 53; *o++ = 1; *o++ = msg_type;
    if (requested) {
        *o++ = 50; *o++ = 4; write32be(o, requested); o += 4;
    }
    if (server) {
        *o++ = 54; *o++ = 4; write32be(o, server); o += 4;
    }
    *o++ = 55; *o++ = 3; *o++ = 1; *o++ = 3; *o++ = 6;
    *o++ = 255;
    udp_send(0xFFFFFFFF, 68, 67, pkt, (u16)(o - pkt));
}

void dhcp_start(void)
{
    if (!netif.present) return;
    dhcp_last_try = ticks;
    dhcp_build(dhcp_pkt, 1, 0, 0);
}

void dhcp_handle(const u8 *pkt, u16 len)
{
    if (len < 244) return;
    if (read32be(pkt + 4) != dhcp_xid) return;
    u8 msg_type = 0;
    u32 mask = 0, router = 0, dns = 0;
    u32 yiaddr = read32be(pkt + 16);
    u8 *opt = (u8 *)pkt + 240;
    u32 end = len;
    if (end > 512) end = 512;
    for (u32 i = 0; i + 2 < end;) {
        u8 code = opt[i++];
        if (code == 255) break;
        u8 l = opt[i++];
        if (i + l > end) break;
        if (code == 53 && l >= 1) msg_type = opt[i];
        else if (code == 1 && l >= 4) mask = read32be(opt + i);
        else if (code == 3 && l >= 4) router = read32be(opt + i);
        else if (code == 6 && l >= 4) dns = read32be(opt + i);
        i += l;
    }
    if (msg_type == 2) {             /* OFFER */
        dhcp_requested_ip = yiaddr;
        dhcp_server_ip = read32be(pkt + 20);
        dhcp_build(dhcp_pkt, 3, yiaddr, dhcp_server_ip);
    } else if (msg_type == 5) {      /* ACK */
        netif.ip = yiaddr;
        if (mask) netif.netmask = mask;
        if (router) netif.gateway = router;
        if (dns) netif.dns = dns;
        netif.dhcp = true;
        config_save_net();
    }
}

/* ---------------- init / polling ---------------- */

static u32 find_e1000(void)
{
    static const u16 devices[] = {
        0x100E, 0x100F, 0x1010, 0x1011, 0x1012, 0x1013, 0x1015, 0x1016
    };
    for (u32 slot = 0; slot < 32; slot++) {
        u32 addr = slot << 11;
        u32 id = pci_read32(addr, 0);
        if ((id & 0xFFFF) != 0x8086) continue;
        u16 dev = (u16)(id >> 16);
        for (u32 i = 0; i < ARRAY_SIZE(devices); i++) {
            if (dev == devices[i]) return addr;
        }
    }
    return 0xFFFFFFFF;
}

void net_init(void)
{
    netif.present = false;
    netif.rx_packets = netif.tx_packets = netif.rx_bytes = netif.tx_bytes = 0;
    netif.rx_dropped = 0;
    memset(arp_cache, 0, sizeof(arp_cache));
    memset(&ping_state, 0, sizeof(ping_state));
    u32 addr = find_e1000();
    if (addr == 0xFFFFFFFF || !e1000_init(addr)) {
        log_printf("net: no supported NIC found (need e1000 in VMX)");
        return;
    }
    if (!netif.ip && netif.dhcp) dhcp_start();
    log_printf("net: eth0 ready");
}

void net_poll(void)
{
    e1000_poll();
    if (netif.present && !netif.ip && (u32)(ticks - dhcp_last_try) > 300) {
        dhcp_start();
    }
}

void net_task_entry(void)
{
    for (;;) {
        net_poll();
        task_sleep(1);
    }
}
