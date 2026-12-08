#!/bin/sh
# Network sharing & temporary AP helper script for RV1106G2 WiFi-to-Ethernet Converter
# Implements D-010:
#   - Ethernet (eth0): 192.168.50.1/24 + dnsmasq DHCP (192.168.50.10-192.168.50.100) + iptables NAT -> wlan0
#   - Config AP (wlan0, CONFIG state only): 192.168.4.1/24 + dnsmasq DHCP (192.168.4.10-192.168.4.50)

set -eu

WAN_IF="${DATN_WAN_IF:-wlan0}"
LAN_IF="${DATN_LAN_IF:-eth0}"
LAN_IP="${DATN_LAN_IP:-192.168.50.1}"
LAN_CIDR="${DATN_LAN_CIDR:-24}"
LAN_DHCP_START="${DATN_LAN_DHCP_START:-192.168.50.10}"
LAN_DHCP_END="${DATN_LAN_DHCP_END:-192.168.50.100}"

AP_IP="${DATN_AP_IP:-192.168.4.1}"
AP_CIDR="${DATN_AP_CIDR:-24}"
AP_DHCP_START="${DATN_AP_DHCP_START:-192.168.4.10}"
AP_DHCP_END="${DATN_AP_DHCP_END:-192.168.4.50}"

RUN_DIR="/var/run/datn"
LAN_DNSMASQ_PID="${RUN_DIR}/dnsmasq_lan.pid"
LAN_DNSMASQ_CONF="${RUN_DIR}/dnsmasq_lan.conf"
LAN_DNSMASQ_LEASE="${RUN_DIR}/dnsmasq_lan.leases"

AP_DNSMASQ_PID="${RUN_DIR}/dnsmasq_ap.pid"
AP_DNSMASQ_CONF="${RUN_DIR}/dnsmasq_ap.conf"
AP_DNSMASQ_LEASE="${RUN_DIR}/dnsmasq_ap.leases"

mkdir -p "${RUN_DIR}"

stop_pidfile() {
    pidfile="$1"
    if [ -f "$pidfile" ]; then
        pid="$(cat "$pidfile" 2>/dev/null || true)"
        if [ -n "$pid" ] && kill -0 "$pid" 2>/dev/null; then
            kill "$pid" 2>/dev/null || true
            sleep 1
            kill -9 "$pid" 2>/dev/null || true
        fi
        rm -f "$pidfile"
    fi
}

clear_iptables_rules() {
    iptables -t nat -D POSTROUTING -o "${WAN_IF}" -j MASQUERADE 2>/dev/null || true
    iptables -D FORWARD -i "${LAN_IF}" -o "${WAN_IF}" -j ACCEPT 2>/dev/null || true
    iptables -D FORWARD -i "${WAN_IF}" -o "${LAN_IF}" -m state --state RELATED,ESTABLISHED -j ACCEPT 2>/dev/null || true
}

start_sharing() {
    # Bring up Ethernet with static IP 192.168.50.1/24
    ip link set "${LAN_IF}" up
    ip addr flush dev "${LAN_IF}"
    ip addr add "${LAN_IP}/${LAN_CIDR}" dev "${LAN_IF}"

    # Enable IPv4 forwarding
    echo 1 > /proc/sys/net/ipv4/ip_forward

    # Configure idempotent NAT + forwarding rules
    clear_iptables_rules
    iptables -t nat -A POSTROUTING -o "${WAN_IF}" -j MASQUERADE
    iptables -A FORWARD -i "${LAN_IF}" -o "${WAN_IF}" -j ACCEPT
    iptables -A FORWARD -i "${WAN_IF}" -o "${LAN_IF}" -m state --state RELATED,ESTABLISHED -j ACCEPT

    # Start dnsmasq on eth0 for LAN clients
    stop_pidfile "${LAN_DNSMASQ_PID}"
    cat > "${LAN_DNSMASQ_CONF}" <<EOF
interface=${LAN_IF}
bind-interfaces
listen-address=${LAN_IP}
dhcp-range=${LAN_DHCP_START},${LAN_DHCP_END},255.255.255.0,12h
dhcp-option=option:router,${LAN_IP}
dhcp-option=option:dns-server,${LAN_IP}
dhcp-leasefile=${LAN_DNSMASQ_LEASE}
pid-file=${LAN_DNSMASQ_PID}
no-resolv
server=8.8.8.8
server=1.1.1.1
EOF
    dnsmasq -C "${LAN_DNSMASQ_CONF}"
    echo "Network sharing enabled: ${LAN_IF} (${LAN_IP}/${LAN_CIDR}) -> ${WAN_IF}"
}

stop_sharing() {
    stop_pidfile "${LAN_DNSMASQ_PID}"
    clear_iptables_rules
    echo 0 > /proc/sys/net/ipv4/ip_forward 2>/dev/null || true
    echo "Network sharing disabled."
}

status_sharing() {
    ip_fwd="$(cat /proc/sys/net/ipv4/ip_forward 2>/dev/null || echo 0)"
    dns_ok="stopped"
    if [ -f "${LAN_DNSMASQ_PID}" ]; then
        pid="$(cat "${LAN_DNSMASQ_PID}" 2>/dev/null || true)"
        if [ -n "$pid" ] && kill -0 "$pid" 2>/dev/null; then
            dns_ok="running(pid=${pid})"
        fi
    fi
    echo "ip_forward=${ip_fwd} lan_if=${LAN_IF} wan_if=${WAN_IF} dnsmasq=${dns_ok}"
}

start_ap_dhcp() {
    ip link set "${WAN_IF}" up
    ip addr flush dev "${WAN_IF}"
    ip addr add "${AP_IP}/${AP_CIDR}" dev "${WAN_IF}"

    stop_pidfile "${AP_DNSMASQ_PID}"
    cat > "${AP_DNSMASQ_CONF}" <<EOF
interface=${WAN_IF}
bind-interfaces
listen-address=${AP_IP}
dhcp-range=${AP_DHCP_START},${AP_DHCP_END},255.255.255.0,1h
dhcp-option=option:router,${AP_IP}
dhcp-option=option:dns-server,${AP_IP}
address=/#/${AP_IP}
dhcp-leasefile=${AP_DNSMASQ_LEASE}
pid-file=${AP_DNSMASQ_PID}
no-resolv
EOF
    dnsmasq -C "${AP_DNSMASQ_CONF}"
    echo "Config AP DHCP enabled on ${WAN_IF} (${AP_IP}/${AP_CIDR})"
}

stop_ap_dhcp() {
    stop_pidfile "${AP_DNSMASQ_PID}"
    ip addr flush dev "${WAN_IF}" 2>/dev/null || true
    echo "Config AP DHCP stopped on ${WAN_IF}"
}

case "${1:-}" in
    start)
        start_sharing
        ;;
    stop)
        stop_sharing
        ;;
    restart)
        stop_sharing
        start_sharing
        ;;
    status)
        status_sharing
        ;;
    ap-start)
        start_ap_dhcp
        ;;
    ap-stop)
        stop_ap_dhcp
        ;;
    *)
        echo "Usage: $0 {start|stop|restart|status|ap-start|ap-stop}" >&2
        exit 2
        ;;
esac
