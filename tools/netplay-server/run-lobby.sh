#!/bin/bash
# Runs the netplay lobby from this folder as the user who starts it: nothing is
# installed and nothing outside this folder is written (README.md, "On a server of
# your own"). Linux x86-64 or arm64 with glibc 2.35 or newer.
#
#   ./run-lobby.sh start     fetches workerd into this folder on the first run, then
#                            starts the lobby in the background on 127.0.0.1
#   ./run-lobby.sh stop
#   ./run-lobby.sh status
#
# Settings are in lobby.env beside this script, made on the first start. Removing
# the folder removes everything.

set -euo pipefail

WORKERD_VERSION=v1.20261129.1
HERE="$(cd "$(dirname "$0")" && pwd)"
cd "$HERE"

if [ ! -f lobby.env ]; then
	cat > lobby.env <<'EOF'
# The lobby's settings, read at each start (./run-lobby.sh stop; ./run-lobby.sh start)

# the local port the HTTPS proxy passes the lobby's calls to
NETPLAY_PORT=8787
# the header the proxy puts the client's address in (nginx: proxy_set_header X-Real-IP)
NETPLAY_IP_HEADER=x-real-ip

# the relay: none (sessions connect only where a direct path exists), coturn or cloudflare
NETPLAY_TURN_MODE=none
# coturn: its static-auth-secret and address
#NETPLAY_TURN_SECRET=
#NETPLAY_TURN_URLS=turn:example.org:3478?transport=udp
# cloudflare: a Realtime TURN key's id and API token
#NETPLAY_TURN_KEY_ID=
#NETPLAY_TURN_KEY_TOKEN=
EOF
	chmod 600 lobby.env
fi
set -a
. ./lobby.env
set +a
PORT="${NETPLAY_PORT:-8787}"

running() {
	[ -f lobby.pid ] && kill -0 "$(cat lobby.pid)" 2>/dev/null
}

fetch_workerd() {
	[ -x workerd ] && [ "$(cat workerd.version 2>/dev/null)" = "$WORKERD_VERSION" ] && return
	case "$(uname -m)" in
		x86_64) asset=workerd-linux-64.gz ;;
		aarch64) asset=workerd-linux-arm64.gz ;;
		*) echo "no workerd for $(uname -m)" >&2; exit 1 ;;
	esac
	url="https://github.com/cloudflare/workerd/releases/download/$WORKERD_VERSION/$asset"
	echo "fetching $url"
	if command -v curl >/dev/null; then
		curl -fsSL --retry 3 -o workerd.gz "$url"
	else
		python3 -c "import sys, urllib.request; urllib.request.urlretrieve(sys.argv[1], 'workerd.gz')" "$url"
	fi
	gunzip -f workerd.gz
	chmod 755 workerd
	echo "$WORKERD_VERSION" > workerd.version
}

case "${1:-}" in
	start)
		if running; then
			echo "the lobby runs already (pid $(cat lobby.pid))"
			exit 0
		fi
		fetch_workerd
		./workerd --version
		mkdir -p data
		nohup ./workerd serve workerd.capnp --socket-addr "http=127.0.0.1:$PORT" \
			--directory-path "data=$HERE/data" >> lobby.log 2>&1 &
		echo $! > lobby.pid
		for i in $(seq 1 20); do
			if info=$(python3 -c "import sys, urllib.request; print(urllib.request.urlopen(sys.argv[1], timeout=2).read().decode())" \
				"http://127.0.0.1:$PORT/v1" 2>/dev/null); then
				echo "the lobby answers on 127.0.0.1:$PORT: $info"
				cat <<EOF

For nginx, in the server { ... } of the site it is to be under (the address in
Xpeccy+ is then https://<site>/netplay), then nginx -t and a reload:

    location /netplay/ {
        proxy_pass http://127.0.0.1:$PORT/;
        proxy_set_header Host \$host;
        proxy_set_header X-Real-IP \$remote_addr;
        proxy_read_timeout 60s;
    }

To start it with the machine, a line in crontab -e:

    @reboot $HERE/run-lobby.sh start
EOF
				exit 0
			fi
			running || break
			sleep 0.5
		done
		echo "the lobby did not start; the end of lobby.log:" >&2
		tail -n 20 lobby.log >&2
		exit 1
		;;
	stop)
		if running; then
			kill "$(cat lobby.pid)"
			rm -f lobby.pid
			echo "stopped"
		else
			rm -f lobby.pid
			echo "not running"
		fi
		;;
	status)
		if running; then echo "running, pid $(cat lobby.pid), port $PORT"; else echo "not running"; fi
		;;
	*)
		echo "usage: ./run-lobby.sh start | stop | status" >&2
		exit 2
		;;
esac
