#!/bin/bash
# Sets up the netplay lobby under workerd and coturn for its relay on a Debian or
# Ubuntu server with systemd (README.md, "On a server of your own"). Run as root
# from this folder, beside worker.js and workerd.capnp:
#
#   sudo bash setup-vps.sh <host name> [options]
#
#   <host name>      the server's public name, e.g. example.org: coturn's realm,
#                    and the address the relay and STUN are offered at
#   --port N         the local port the lobby listens on (127.0.0.1, default 8787)
#   --no-relay       no coturn: sessions connect only where a direct path exists
#
# It can be run again: files and units are rewritten, the coturn secret is kept.
# The HTTPS proxy in front is not touched; the lines for nginx are printed at the end.

set -euo pipefail

WORKERD_VERSION=v1.20261129.1
DIR=/opt/xpeccy-netplay
ENVFILE=/etc/xpeccy-netplay.env
UNIT=/etc/systemd/system/xpeccy-netplay.service
TURN_MIN=49160
TURN_MAX=49200

HOST=""
PORT=8787
RELAY=1
while [ $# -gt 0 ]; do
	case "$1" in
		--port) PORT="$2"; shift 2 ;;
		--no-relay) RELAY=0; shift ;;
		-*) echo "unknown option $1" >&2; exit 2 ;;
		*) HOST="$1"; shift ;;
	esac
done
[ -n "$HOST" ] || { echo "usage: sudo bash setup-vps.sh <host name> [--port N] [--no-relay]" >&2; exit 2; }
[ "$(id -u)" = 0 ] || { echo "run it as root (sudo)" >&2; exit 1; }
HERE="$(cd "$(dirname "$0")" && pwd)"
for f in worker.js workerd.capnp; do
	[ -f "$HERE/$f" ] || { echo "$f is not beside this script" >&2; exit 1; }
done

say() { echo; echo "== $*"; }

say "checks"
glibc=$(ldd --version 2>&1 | head -1 | grep -oE '[0-9]+\.[0-9]+$' || true)
echo "glibc $glibc (workerd wants 2.35 or newer)"
case "$(uname -m)" in
	x86_64) asset=workerd-linux-64.gz ;;
	aarch64) asset=workerd-linux-arm64.gz ;;
	*) echo "no workerd for $(uname -m)" >&2; exit 1 ;;
esac
# the lobby's port must be free, unless it is our own lobby's from an earlier run
if ss -ltnH "sport = :$PORT" | grep -q . && ! systemctl is-active --quiet xpeccy-netplay; then
	echo "port $PORT is taken; pick another with --port" >&2
	exit 1
fi
if [ "$RELAY" = 1 ] && ss -lunH "sport = :3478" | grep -q . && ! systemctl is-active --quiet coturn; then
	echo "UDP 3478 is taken by something other than coturn" >&2
	exit 1
fi

say "packages"
apt-get update -q
pkgs="curl ca-certificates gzip openssl"
[ "$RELAY" = 1 ] && pkgs="$pkgs coturn"
DEBIAN_FRONTEND=noninteractive apt-get install -y -q $pkgs

say "the lobby in $DIR"
id netplay >/dev/null 2>&1 || useradd --system --home-dir "$DIR" --shell /usr/sbin/nologin netplay
mkdir -p "$DIR/data"
install -m 644 "$HERE/worker.js" "$HERE/workerd.capnp" "$DIR/"
if [ ! -x "$DIR/workerd" ] || [ "$(cat "$DIR/workerd.version" 2>/dev/null)" != "$WORKERD_VERSION" ]; then
	curl -fsSL --retry 3 -o "$DIR/workerd.gz" \
		"https://github.com/cloudflare/workerd/releases/download/$WORKERD_VERSION/$asset"
	gunzip -f "$DIR/workerd.gz"
	chmod 755 "$DIR/workerd"
	echo "$WORKERD_VERSION" > "$DIR/workerd.version"
fi
chown -R netplay:netplay "$DIR"
"$DIR/workerd" --version

# the secret coturn and the lobby share, made once
if [ ! -f "$ENVFILE" ]; then
	umask 077
	echo "NETPLAY_TURN_SECRET=$(openssl rand -hex 32)" > "$ENVFILE"
	umask 022
fi
chmod 600 "$ENVFILE"
SECRET=$(sed -n 's/^NETPLAY_TURN_SECRET=//p' "$ENVFILE")

if [ "$RELAY" = 1 ]; then
	TURN_LINES="Environment=NETPLAY_TURN_MODE=coturn
Environment=NETPLAY_TURN_URLS=turn:$HOST:3478?transport=udp
Environment=NETPLAY_STUN_URLS=stun:$HOST:3478,stun:stun.cloudflare.com:3478"
else
	TURN_LINES="Environment=NETPLAY_TURN_MODE=none"
fi
cat > "$UNIT" <<EOF
[Unit]
Description=Xpeccy+ netplay lobby
After=network-online.target
Wants=network-online.target

[Service]
User=netplay
WorkingDirectory=$DIR
ExecStart=$DIR/workerd serve workerd.capnp --socket-addr http=127.0.0.1:$PORT
Environment=NETPLAY_IP_HEADER=x-real-ip
$TURN_LINES
EnvironmentFile=$ENVFILE
Restart=always
RestartSec=2
NoNewPrivileges=yes
ProtectSystem=strict
ProtectHome=yes
ReadWritePaths=$DIR/data
PrivateTmp=yes

[Install]
WantedBy=multi-user.target
EOF

if [ "$RELAY" = 1 ]; then
	say "coturn"
	conf=/etc/turnserver.conf
	if [ -f "$conf" ] && ! grep -q "xpeccy-netplay" "$conf"; then
		cp "$conf" "$conf.before-xpeccy-netplay"
		echo "the old $conf is kept as $conf.before-xpeccy-netplay"
	fi
	# behind a NAT (no public IPv4 on any interface) coturn has to be told its outside address
	if ! ip -4 -o addr show scope global | awk '{print $4}' | cut -d/ -f1 \
		| grep -vqE '^(10\.|192\.168\.|172\.(1[6-9]|2[0-9]|3[01])\.|100\.(6[4-9]|[7-9][0-9]|1[01][0-9]|12[0-7])\.)'; then
		echo "WARNING: no public IPv4 address on this machine's interfaces: it is behind a NAT."
		echo "  Add external-ip=<public address>/<private address> to $conf, then: systemctl restart coturn"
	fi
	umask 077
	cat > "$conf" <<EOF
# written by xpeccy-netplay's setup-vps.sh
listening-port=3478
realm=$HOST
use-auth-secret
static-auth-secret=$SECRET
min-port=$TURN_MIN
max-port=$TURN_MAX
fingerprint
no-tcp-relay
no-tls
no-dtls
no-cli
no-multicast-peers
syslog
# never relay into the server's own networks
denied-peer-ip=0.0.0.0-0.255.255.255
denied-peer-ip=10.0.0.0-10.255.255.255
denied-peer-ip=100.64.0.0-100.127.255.255
denied-peer-ip=127.0.0.0-127.255.255.255
denied-peer-ip=169.254.0.0-169.254.255.255
denied-peer-ip=172.16.0.0-172.31.255.255
denied-peer-ip=192.168.0.0-192.168.255.255
denied-peer-ip=::1
denied-peer-ip=fc00::-fdff:ffff:ffff:ffff:ffff:ffff:ffff:ffff
denied-peer-ip=fe80::-febf:ffff:ffff:ffff:ffff:ffff:ffff:ffff
EOF
	umask 022
	# coturn runs as turnserver and reads it; no one else does: the secret is in it
	if getent group turnserver >/dev/null; then
		chown root:turnserver "$conf"
		chmod 640 "$conf"
	else
		chmod 644 "$conf"
	fi
	# older Debian packages start coturn only with this set
	[ -f /etc/default/coturn ] && sed -i 's/^#\?TURNSERVER_ENABLED=.*/TURNSERVER_ENABLED=1/' /etc/default/coturn
	systemctl enable coturn >/dev/null 2>&1 || true
	systemctl restart coturn
	if command -v ufw >/dev/null && ufw status | grep -q "Status: active"; then
		ufw allow 3478/udp
		ufw allow $TURN_MIN:$TURN_MAX/udp
	fi
fi

say "starting"
systemctl daemon-reload
systemctl enable xpeccy-netplay >/dev/null 2>&1
systemctl restart xpeccy-netplay
ok=0
for i in $(seq 1 20); do
	if info=$(curl -fs "http://127.0.0.1:$PORT/v1"); then ok=1; break; fi
	sleep 0.5
done
if [ "$ok" = 1 ]; then
	echo "the lobby answers on 127.0.0.1:$PORT: $info"
else
	echo "the lobby does not answer; see: journalctl -u xpeccy-netplay -n 50" >&2
	exit 1
fi
[ "$RELAY" = 1 ] && { systemctl is-active --quiet coturn && echo "coturn runs" || echo "coturn does not run; see: journalctl -u coturn -n 50" >&2; }

cat <<EOF

== nginx
Add to the server { ... } of the site the lobby is to be under, then run
nginx -t && systemctl reload nginx. Under a path of the site (the address in
Xpeccy+ is then https://<site>/netplay):

    location /netplay/ {
        proxy_pass http://127.0.0.1:$PORT/;
        proxy_set_header Host \$host;
        proxy_set_header X-Real-IP \$remote_addr;
        proxy_read_timeout 60s;
    }

On a host name of its own (the address is https://<that name>), location /v1 and
proxy_pass http://127.0.0.1:$PORT; instead.
EOF
if [ "$RELAY" = 1 ]; then
	echo
	echo "Open UDP 3478 and $TURN_MIN-$TURN_MAX in the provider's firewall too, if it has one."
fi
