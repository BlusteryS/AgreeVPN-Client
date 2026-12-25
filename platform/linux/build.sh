#!/bin/sh
set -eu
cd "$(dirname "$0")/../.."
./platform/prepare.sh "linux-$(uname -m)"
cd build
qmake6 ../platform/desktop/helper.pro -o Makefile.helper
make -B -f Makefile.helper helper.o
make -f Makefile.helper
qmake6 ../AgreeVPN.pro
make -j"${JOBS:-3}"
install -m 755 ../platform/linux/install ./install-network
install -m 644 ../platform/linux/agreevpn.socket ../platform/linux/agreevpn@.service .
sha256sum agreevpn-helper xray agreevpn.socket agreevpn@.service | sha256sum | cut -c1-64 >network.version
install -m 755 ../platform/linux/uninstall ./uninstall-network
