#ifndef BLACKOS_NET_H
#define BLACKOS_NET_H
#include <types.h>

#define ETHERTYPE_IPV4 0x0800
#define ETHERTYPE_ARP  0x0806

#define ARP_REQUEST 1
#define ARP_REPLY   2

#define IP_PROTO_ICMP 1
#define IP_PROTO_TCP  6
#define IP_PROTO_UDP  17

#define ARP_CACHE_SIZE 16

typedef struct {
    u32 ip;
    u8 mac[6];
    u32 age;
    bool valid;
} arp_entry_t;

typedef struct {
    bool present;
    u8 mac[6];
    u32 ip;
    u32 netmask;
    u32 gateway;
    u32 dns;
    bool dhcp;
    u32 rx_packets, tx_packets;
    u32 rx_bytes, tx_bytes;
    u32 rx_dropped;
    u32 pci_addr;
} net_if_t;

typedef struct {
    u32 sent, received;
    u32 seq;
    bool active;
    u32 target;
    u32 last_reply_ticks;
} ping_state_t;

extern net_if_t netif;
extern arp_entry_t arp_cache[ARP_CACHE_SIZE];
extern ping_state_t ping_state;

void net_init(void);
void net_poll(void);
void net_send_ethernet(const u8 *dst_mac, u16 ethertype, const u8 *payload, u16 len);
void arp_request(u32 target_ip);
bool arp_lookup(u32 ip, u8 *mac_out);
void arp_cache_add(u32 ip, const u8 *mac);
void ip_send(u32 dst_ip, u8 proto, const u8 *payload, u16 len);
void icmp_echo_request(u32 dst_ip);
void udp_send(u32 dst_ip, u16 src_port, u16 dst_port, const u8 *data, u16 len);
void dhcp_start(void);
void dhcp_handle(const u8 *pkt, u16 len);

void net_cmd_ifconfig(int argc, char **argv);
void net_cmd_ip(int argc, char **argv);
void net_cmd_ping(int argc, char **argv);
void net_cmd_netstat(int argc, char **argv);
void net_cmd_arp(int argc, char **argv);

u32 parse_ip(const char *s);
void format_ip(u32 ip, char *out);

#endif
