#!/bin/bash
# Hosted macOS runners only. The fixture uses a single documentation IP route.
set -euo pipefail
for pass in 1 2; do
    ./xray run -config utun-test.json >utun.log 2>&1 &
    pid=$!
    trap 'kill "$pid" 2>/dev/null || true; wait "$pid" || true' EXIT
    for i in {1..100}; do
        if grep -q 'core: Xray .* started' utun.log; then break; fi
        if ! kill -0 "$pid" 2>/dev/null; then cat utun.log; exit 1; fi
        sleep .1
    done
    grep -q 'core: Xray .* started' utun.log || { cat utun.log; exit 1; }
    route -n get 203.0.113.1 | grep 'interface: utun'
    for mode in +tcp +notcp; do
        test "$(dig +time=3 +tries=1 +short "$mode" @172.31.253.1 dns-test.example. A)" = 192.0.2.29
    done
    kill -TERM "$pid"
    wait "$pid" || test $? = 143
    trap - EXIT
    echo "utun route and TCP/UDP DNS passed (run $pass)"
done
