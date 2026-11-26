#include <kernel.h>

static void print_iface(void)
{
    char ip[16], mask[16], gw[16], mac[32];
    format_ip(netif.ip, ip);
    format_ip(netif.netmask, mask);
    format_ip(netif.gateway, gw);
    ksprintf(mac, "%02x:%02x:%02x:%02x:%02x:%02x",
             netif.mac[0], netif.mac[1], netif.mac[2],
             netif.mac[3], netif.mac[4], netif.mac[5]);
    out_printf("eth0      Link encap:Ethernet  HWaddr %s\n", mac);
    if (netif.ip)
        out_printf("          inet addr:%s  Bcast:%s  Mask:%s\n", ip,
                   netif.gateway ? gw : ip, mask);
    else
        out_printf("          inet addr:0.0.0.0  (waiting for DHCP)\n");
    out_printf("          %s  MTU:1500  Metric:1\n",
               netif.present ? "UP BROADCAST RUNNING" : "DOWN");
    out_printf("          RX packets:%d bytes:%d dropped:%d\n",
               netif.rx_packets, netif.rx_bytes, netif.rx_dropped);
    out_printf("          TX packets:%d bytes:%d\n",
               netif.tx_packets, netif.tx_bytes);
}

void net_cmd_ifconfig(int argc, char **argv)
{
    if (argc == 1) { print_iface(); return; }
    if (argc >= 3 && !strcmp(argv[2], "up")) {
        netif.present = true;
        out_puts("eth0: up\n");
        config_save_net();
        return;
    }
    if (argc >= 3 && !strcmp(argv[2], "down")) {
        netif.present = false;
        out_puts("eth0: down\n");
        config_save_net();
        return;
    }
    if (argc >= 3) {
        u32 ip = parse_ip(argv[2]);
        if (!ip && strcmp(argv[2], "0.0.0.0")) {
            out_printf("ifconfig: invalid address '%s'\n", argv[2]);
            return;
        }
        netif.ip = ip;
        netif.dhcp = false;
        for (int i = 3; i < argc - 1; i++) {
            if (!strcmp(argv[i], "netmask")) netif.netmask = parse_ip(argv[i + 1]);
            else if (!strcmp(argv[i], "gateway")) netif.gateway = parse_ip(argv[i + 1]);
            else if (!strcmp(argv[i], "dns")) netif.dns = parse_ip(argv[i + 1]);
        }
        if (!netif.netmask) netif.netmask = 0xFFFFFF00;
        config_save_net();
        print_iface();
        return;
    }
    out_puts("usage: ifconfig [eth0 <ip> [netmask M] [gateway G] [dns D] | up | down]\n");
}

void net_cmd_ip(int argc, char **argv)
{
    char ip[16], mask[16], gw[16];
    format_ip(netif.ip, ip);
    format_ip(netif.netmask, mask);
    format_ip(netif.gateway, gw);
    const char *what = argc > 1 ? argv[1] : "addr";
    if (!strcmp(what, "addr") || !strcmp(what, "a")) {
        out_printf("2: eth0: <BROADCAST,MULTICAST,UP> mtu 1500\n");
        out_printf("    inet %s/%s brd 255.255.255.255\n", ip, mask);
    } else if (!strcmp(what, "route") || !strcmp(what, "r")) {
        out_printf("default via %s dev eth0\n", gw);
        u32 net = netif.ip & netif.netmask;
        char netstr[16];
        format_ip(net, netstr);
        out_printf("%s/%s dev eth0  scope link\n", netstr, mask);
    } else if (!strcmp(what, "link") || !strcmp(what, "l")) {
        out_printf("2: eth0: <BROADCAST,MULTICAST> state %s\n",
                   netif.present ? "UP" : "DOWN");
    } else {
        out_puts("usage: ip [addr|route|link]\n");
    }
}

void net_cmd_arp(int argc, char **argv)
{
    if (argc > 1 && !strcmp(argv[1], "-d")) {
        memset(arp_cache, 0, sizeof(arp_cache));
        out_puts("arp cache flushed\n");
        return;
    }
    out_puts("Address        HW type  HW address         Flags\n");
    for (u32 i = 0; i < ARP_CACHE_SIZE; i++) {
        if (!arp_cache[i].valid) continue;
        char ip[16];
        format_ip(arp_cache[i].ip, ip);
        out_printf("%-15s 0x1      %02x:%02x:%02x:%02x:%02x:%02x  C\n", ip,
                   arp_cache[i].mac[0], arp_cache[i].mac[1], arp_cache[i].mac[2],
                   arp_cache[i].mac[3], arp_cache[i].mac[4], arp_cache[i].mac[5]);
    }
}

void net_cmd_ping(int argc, char **argv)
{
    const char *target_name = NULL;
    int count = 4;
    if (argc > 1 && !strcmp(argv[1], "-c") && argc > 3) {
        count = strtol(argv[2], NULL);
        if (count < 1 || count > 20) count = 4;
        target_name = argv[3];
    } else if (argc > 1) {
        target_name = argv[1];
    }
    if (!target_name) {
        out_puts("usage: ping [-c count] <ip-address>\n");
        return;
    }
    if (!netif.present) { out_puts("ping: eth0 is down\n"); return; }
    u32 target = parse_ip(target_name);
    if (!target) { out_printf("ping: unknown host %s\n", target_name); return; }

    u32 peer = target;
    if ((target & netif.netmask) != (netif.ip & netif.netmask) && netif.gateway)
        peer = netif.gateway;
    u8 mac[6];
    if (!arp_lookup(peer, mac)) {
        arp_request(peer);
        u32 wait_start = ticks;
        while ((u32)(ticks - wait_start) < 200 && !arp_lookup(peer, mac)) {
            net_poll();
            task_yield();
        }
        if (!arp_lookup(peer, mac)) {
            out_printf("ping: cannot resolve %s (ARP failed)\n", target_name);
            return;
        }
    }

    char ipstr[16];
    format_ip(target, ipstr);
    out_printf("PING %s (%s): 56 data bytes\n", target_name, ipstr);
    ping_state.seq = 1;
    ping_state.received = 0;
    ping_state.sent = 0;
    u32 start = ticks;
    for (int i = 0; i < count; i++) {
        u32 before = ping_state.received;
        icmp_echo_request(target);
        u32 t0 = ticks;
        while ((u32)(ticks - t0) < 50 && ping_state.received == before) {
            net_poll();
            task_yield();
        }
        if (ping_state.received > before) {
            u32 ms = (ticks - t0) * 10;
            out_printf("64 bytes from %s: icmp_seq=%d ttl=64 time=%d ms\n",
                       ipstr, i + 1, ms ? ms : 1);
        } else {
            out_printf("Request timed out for icmp_seq=%d\n", i + 1);
        }
        task_sleep(10);
    }
    out_printf("--- %s ping statistics ---\n", ipstr);
    out_printf("%d packets transmitted, %d received, %d%% packet loss, time %dms\n",
               ping_state.sent, ping_state.received,
               ping_state.sent ? (100 * (ping_state.sent - ping_state.received)) / ping_state.sent : 100,
               (ticks - start) * 10);
}

void net_cmd_netstat(int argc, char **argv)
{
    (void)argc; (void)argv;
    out_puts("Active Internet connections (w/o servers)\n");
    out_puts("Proto Recv-Q Send-Q Local Address        Foreign Address      State\n");
    if (ping_state.active)
        out_printf("icmp     0      0      %s               %s               echo\n", "0.0.0.0", "0.0.0.0");
    out_puts("\nInterface statistics:\n");
    out_printf("eth0  RX:%d/%d  TX:%d/%d  dropped:%d\n",
               netif.rx_packets, netif.rx_bytes,
               netif.tx_packets, netif.tx_bytes, netif.rx_dropped);
    out_puts("\nARP cache:\n");
    net_cmd_arp(1, argv);
}
