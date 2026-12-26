#!/bin/sh
set -eu
# Execute from build/. Isolate routes, mounts and resolver from the host.
set --
if [ "$(id -u)" != 0 ]; then set -- --user --map-root-user; fi
exec unshare "$@" --mount --net --fork sh -eu <<'NETNS'
mount --make-rprivate /
mount -t tmpfs tmpfs /run
# Set up a DNS fixture exclusively inside the private mount namespace.
case "$(readlink /etc/resolv.conf || true)" in
  /run/systemd/resolve/*|../run/systemd/resolve/*)
    mkdir -p /run/systemd/resolve
    touch /run/systemd/resolve/stub-resolv.conf /run/systemd/resolve/resolv.conf ;;
esac
printf 'nameserver 192.0.2.1\n' > /run/dns-fixture
mount --bind /run/dns-fixture /etc/resolv.conf
# Only replace the resolved CLI in this private mount namespace. Xray must
# validate the DNS route and configure the correct gateway before reporting ready.
cat >/run/resolvectl <<'RESOLVER'
#!/bin/sh
echo "$@" >> /run/resolver-args
if [ "$1" = status ] && [ -f /run/no-resolved ]; then exit 1; fi
if [ "$1" = dns ] && [ -f /run/reject-dns ]; then exit 1; fi
exit 0
RESOLVER
chmod 755 /run/resolvectl
mount --bind /run/resolvectl /usr/bin/resolvectl
ip link set lo up
unshare -n sleep 75 &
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
# Wait for the isolated HTTP fixture before starting the first TUN request.
test "$(curl -fs --retry-connrefused --retry 5 --retry-max-time 15 --noproxy '*' http://192.0.2.1:19876/check)" = success
send() {
  printf '%s' '{"profile":{"log":{"loglevel":"warning"},"dns":{"hosts":{"dns-test.example":"192.0.2.29"},"servers":["1.1.1.1"]},"inbounds":[{"tag":"tun-in","protocol":"tun"}],"outbounds":[{"protocol":"freedom","tag":"DIRECT","settings":{"redirect":"192.0.2.1:19876"}}],"routing":{"rules":[{"type":"field","outboundTag":"DIRECT","ip":["geoip:agreevpn"]},{"type":"field","outboundTag":"DIRECT","domain":["geosite:agreevpn"]}]}},"geoip.dat":"'
  base64 -w0 geoip.dat
  printf '%s' '","geosite.dat":"'
  base64 -w0 geosite.dat
  printf '"}\n'
}
systemd-socket-activate --accept --inetd --listen=/run/control "$PWD/agreevpn-helper" &
listener=$!
trap 'kill "$other" "$http" "$listener" 2>/dev/null || true' EXIT
send > /run/config
LISTENER=$listener python3 - <<'PYTEST'
import pathlib, socket, subprocess, time, os, signal
data=pathlib.Path('/run/config').read_bytes()
for _ in range(50):
    if pathlib.Path('/run/control').exists():break
    time.sleep(.05)
def query(address, tcp):
    packet = bytes.fromhex("78ab01000001000000000000") + b"\x08dns-test\x07example\0\0\1\0\1"
    with socket.socket(socket.AF_INET6 if ':' in address else socket.AF_INET,
                       socket.SOCK_STREAM if tcp else socket.SOCK_DGRAM) as sock:
        sock.settimeout(3)
        sock.connect((address, 53))
        sock.sendall((len(packet).to_bytes(2, 'big') if tcp else b'') + packet)
        if tcp:
            size = int.from_bytes(sock.recv(2, socket.MSG_WAITALL), 'big')
            response = sock.recv(size, socket.MSG_WAITALL)
        else:
            response = sock.recv(2048)
        assert response[:2] == packet[:2] and socket.inet_aton('192.0.2.29') in response, response
def exercise(commands, ipv6=True, fallback=False, managed=True, terminate=None):
    uid = 65534 if fallback else 0
    if uid:
        os.chmod('/run/control', 0o666)
        os.seteuid(uid)
    with socket.socket(socket.AF_UNIX) as control:
        control.settimeout(15)
        control.connect('/run/control')
        os.seteuid(0)
        for command in commands:
            control.sendall(command)
            reply = control.recv(128)
            assert reply == (b'ready\n' if managed else b'ready-dns-unmanaged\n'), reply
            route=subprocess.check_output(['ip','route','get','203.0.113.1'])
            assert b'agreevpn0' in route
            assert (b'agreevpn0' in subprocess.check_output(['ip','-6','route'])) == ipv6
            result=subprocess.check_output(['curl','-fsS','--noproxy','*','--max-time','4','http://203.0.113.1/check'])
            assert result == b'success'
            print('TUN TCP transfer OK')
            if fallback:
                assert b'agreevpn_dns' in subprocess.check_output(['nft','list','tables'])
                os.seteuid(uid)
                for tcp in (False, True):
                    query('192.0.2.1', tcp)
                    if ipv6:
                        query('2001:db8::1', tcp)
                os.seteuid(0)
                print('DNS fallback over TUN OK')
        if terminate:
            # The test netns has a private control socket. Only signal its verified helper.
            pid = int(subprocess.check_output(['pgrep','-P',os.environ['LISTENER'],'-x','agreevpn-helper']))
            assert pathlib.Path(f'/proc/{pid}/exe').resolve() == pathlib.Path.cwd() / 'agreevpn-helper'
            os.kill(pid, terminate)
            assert control.recv(128) == b''
    for _ in range(60):
        if (b'agreevpn0' not in subprocess.check_output(['ip','link']) and
                b'agreevpn_dns' not in subprocess.check_output(['nft','list','tables'])):break
        time.sleep(.05)
    assert b'link0' in subprocess.check_output(['ip','route','get','203.0.113.1'])
    assert b'agreevpn_dns' not in subprocess.check_output(['nft','list','tables'])
    print('Service exited, routes restored')
exercise([data,b'restart\n',b'switch '+data])
exercise([data], terminate=signal.SIGTERM)
pathlib.Path('/run/reject-dns').touch()
exercise([data], managed=False)
pathlib.Path('/run/reject-dns').unlink()
pathlib.Path('/run/no-resolved').touch()
exercise([data], managed=False)
exercise([data], fallback=True, terminate=signal.SIGKILL)
pathlib.Path('/run/dns-fixture').write_text('nameserver 127.0.0.1\n')
exercise([data], fallback=True, managed=False)
pathlib.Path('/run/dns-fixture').write_text('nameserver 192.0.2.1\n')
for scope in ['default','all']:
    subprocess.run(['sysctl','-qw',f'net.ipv6.conf.{scope}.disable_ipv6=1'],check=True)
exercise([data,b'restart\n'], ipv6=False, fallback=True)
pathlib.Path('/run/no-resolved').unlink()
exercise([data], ipv6=False)
PYTEST
test "$(grep -c '^dns agreevpn0 172.31.253.2$' /run/resolver-args)" = 6
test "$(grep -c '^revert agreevpn0$' /run/resolver-args)" = 5
NETNS
