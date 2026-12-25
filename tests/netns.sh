#!/bin/sh
set -eu
# Execute from build/. Isolate routes, mounts and resolver from the host.
set --
if [ "$(id -u)" != 0 ]; then set -- --user --map-root-user; fi
exec unshare "$@" --mount --net --fork sh -eu <<'NETNS'
mount --make-rprivate /
mount -t tmpfs tmpfs /run
# Only replace the resolved CLI in this private mount namespace. Xray must
# validate the DNS route and configure the correct gateway before reporting ready.
printf '#!/bin/sh\necho "$@" >> /run/resolver-args\n' >/run/resolvectl
chmod 755 /run/resolvectl
mount --bind /run/resolvectl /usr/bin/resolvectl
ip link set lo up
unshare -n sleep 30 &
other=$!
trap 'kill "$other" 2>/dev/null || true' EXIT
sleep 0.1
ip link add link0 type veth peer name link1
ip link set link1 netns "$other"
nsenter -t "$other" -n ip link set link1 up
nsenter -t "$other" -n ip addr add 192.0.2.1/24 dev link1
mkdir /run/web
printf success >/run/web/check
nsenter -t "$other" -n python3 -m http.server 19876 -d /run/web >/dev/null 2>&1 &
http=$!
trap 'kill "$other" "$http" 2>/dev/null || true' EXIT
ip link set link0 up
ip address add 192.0.2.2/24 dev link0
ip route add default via 192.0.2.1
send() {
  printf '%s' '{"profile":{"log":{"loglevel":"warning"},"dns":{"servers":["1.1.1.1"]},"inbounds":[{"tag":"tun-in","protocol":"tun","settings":{"name":"agreevpn0","mtu":1400,"gateway":["172.31.253.1/30","fd69:6167:7265::1/126"],"autoSystemRoutingTable":["0.0.0.0/1","128.0.0.0/1","::/1","8000::/1"],"autoOutboundsInterface":"auto","autoSystemDnsToGateway":true}}],"outbounds":[{"protocol":"freedom","tag":"DIRECT","settings":{"redirect":"192.0.2.1:19876"}},{"tag":"tun-dns","protocol":"dns"}],"routing":{"rules":[{"type":"field","inboundTag":["tun-in"],"ip":["172.31.253.2/32"],"port":"53","network":"tcp,udp","outboundTag":"tun-dns"},{"type":"field","outboundTag":"DIRECT","ip":["geoip:agreevpn"]},{"type":"field","outboundTag":"DIRECT","domain":["geosite:agreevpn"]}]}},"geoip.dat":"'
  base64 -w0 geoip.dat
  printf '%s' '","geosite.dat":"'
  base64 -w0 geosite.dat
  printf '"}\n'
}
systemd-socket-activate --accept --inetd --listen=/run/control "$PWD/agreevpn-helper" &
listener=$!
trap 'kill "$other" "$http" "$listener" 2>/dev/null || true' EXIT
send > /run/config
python3 - <<'PYTEST'
import pathlib, socket, subprocess, time
data=pathlib.Path('/run/config').read_bytes()
for _ in range(50):
    if pathlib.Path('/run/control').exists():break
    time.sleep(.05)
for commands in [[data,b'restart\n',b'switch '+data],[data]]:
    with socket.socket(socket.AF_UNIX) as control:
        control.settimeout(8)
        control.connect('/run/control')
        for command in commands:
            control.sendall(command)
            assert control.recv(128)==b'ready\n'
            route=subprocess.check_output(['ip','route','get','203.0.113.1'])
            assert b'agreevpn0' in route
            assert b'agreevpn0' in subprocess.check_output(['ip','-6','route'])
            result=subprocess.check_output(['curl','-fsS','--noproxy','*','--max-time','4','http://203.0.113.1/check'])
            assert result == b'success'
            print('TUN TCP transfer OK')
    for _ in range(60):
        if b'agreevpn0' not in subprocess.check_output(['ip','link']):break
        time.sleep(.05)
    assert b'link0' in subprocess.check_output(['ip','route','get','203.0.113.1'])
    print('Service exited, routes restored')
PYTEST
test "$(grep -c '^dns agreevpn0 172.31.253.2$' /run/resolver-args)" = 4
test "$(grep -c '^revert agreevpn0$' /run/resolver-args)" = 4
NETNS
