# The lobby on a server of one's own, under workerd (README.md, "On a server
# of your own"). Run from this folder:
#   workerd serve workerd.capnp
# Everything below that names an environment variable is read when workerd
# starts; set them in the service's unit, not here.

using Workerd = import "/workerd/workerd.capnp";

const config :Workerd.Config = (
	services = [
		(name = "lobby", worker = .lobby),
		(name = "data", disk = (path = "data", writable = true)),
		(name = "internet", network = (allow = ["public"], tlsOptions = (trustBrowserCas = true))),
	],
	sockets = [
		# behind the HTTPS proxy on the same machine; another address with
		# --socket-addr http=<address:port>
		(name = "http", address = "127.0.0.1:8787", http = (), service = "lobby"),
	],
);

const lobby :Workerd.Worker = (
	modules = [(name = "worker.js", esModule = embed "worker.js")],
	compatibilityDate = "2026-11-01",
	durableObjectNamespaces = [
		(className = "Lobby", uniqueKey = "xpeccy-netplay-lobby", enableSql = true),
	],
	durableObjectStorage = (localDisk = "data"),
	bindings = [
		(name = "LOBBY", durableObjectNamespace = "Lobby"),
		# none, coturn or cloudflare (static: tests only, TURN_USER and TURN_PASS)
		(name = "TURN_MODE", fromEnvironment = "NETPLAY_TURN_MODE"),
		(name = "TURN_USER", fromEnvironment = "NETPLAY_TURN_USER"),
		(name = "TURN_PASS", fromEnvironment = "NETPLAY_TURN_PASS"),
		# coturn: its static-auth-secret, and its addresses, as
		# "turn:host:3478?transport=udp" (more than one: comma between)
		(name = "TURN_SECRET", fromEnvironment = "NETPLAY_TURN_SECRET"),
		(name = "TURN_URLS", fromEnvironment = "NETPLAY_TURN_URLS"),
		# cloudflare: a Realtime TURN key
		(name = "TURN_KEY_ID", fromEnvironment = "NETPLAY_TURN_KEY_ID"),
		(name = "TURN_KEY_TOKEN", fromEnvironment = "NETPLAY_TURN_KEY_TOKEN"),
		# the header the proxy puts the client's address in (nginx: X-Real-IP)
		(name = "IP_HEADER", fromEnvironment = "NETPLAY_IP_HEADER"),
		(name = "STUN_URLS", fromEnvironment = "NETPLAY_STUN_URLS"),
		# test runs shorten the timings
		(name = "POLL_SECONDS", fromEnvironment = "NETPLAY_POLL_SECONDS"),
		(name = "SESSION_IDLE_SECONDS", fromEnvironment = "NETPLAY_SESSION_IDLE_SECONDS"),
		(name = "JOIN_TIMEOUT_SECONDS", fromEnvironment = "NETPLAY_JOIN_TIMEOUT_SECONDS"),
		(name = "DESCRIBE_SECONDS", fromEnvironment = "NETPLAY_DESCRIBE_SECONDS"),
		(name = "SESSIONS_PER_IP_HOUR", fromEnvironment = "NETPLAY_SESSIONS_PER_IP_HOUR"),
		(name = "TURN_PER_DAY", fromEnvironment = "NETPLAY_TURN_PER_DAY"),
	],
	# the Cloudflare TURN API is reached from the lobby
	globalOutbound = "internet",
);
