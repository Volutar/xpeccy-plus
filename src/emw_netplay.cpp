// Netplay in the main window: the Netplay menus, the light in the status bar, the
// host's questions about guests asking in (the link itself is xcore/netplay.cpp)

#include "emulwin.h"
#include "filer.h"
#include "xcore/szxmount.h"
#include "libxpeccy/filetypes/szx.h"
#include "version.h"
#include "xcore/buildinfo.h"
#include "xcore/dezog.h"
#include "xcore/netplay.h"
#include "xcore/npsync.h"
#include "xcore/npwire.h"
#include "xcore/serial.h"
#include "xcore/sysnext.h"
#include "xcore/vfat_scan.h"
#include "xcore/vscalers.h"
#include "xcore/cheats.h"
#include "xgui/netplaywin.h"

#include <QDir>
#include <QElapsedTimer>
#include <QFrame>
#include <QHBoxLayout>
#include <QLabel>
#include <QMessageBox>
#include <QPushButton>
#include <QThread>
#include <QUrl>

#define NP_PAUSE_WAIT_MS	10000	// a request for a pause unanswered this long is turned down
#define NP_PAUSE_AGAIN_MS	30000	// a guest turned down asks again this much later
#define NP_OWN_MS		10000	// a guest's own System/Next is read this long at most, then the host is asked
#define NP_OWN_STUCK_MS		12000	// ...and the host is asked by then even if the read hangs
#define NP_OWN_EXIT_MS		2000	// the program's end waits this long at most for a look to stop

static std::atomic<int> netOwnWorkers{0};	// looks whose thread still runs, stopped ones too

// a guest's look for the host's card in its own System/Next
struct netOwnLook {
	std::atomic<bool> stop{false};
	npcOwn own;			// the worker's till it is done
	// the newest STATE's, whose lack is asked for after
	int peer = 0;
	uint32_t serial = 0;
	npcManifest m;
	std::vector<uint32_t> want;
	qint64 since = 0;
};

static QString net_path(const npPeerInfo& p) {
	if (p.state != NP_PEER_UP) return "connecting";
	QString s = (p.ping >= 0) ? QString("%0 ms").arg(p.ping) : QString("linked");
	if (p.path == NP_PATH_RELAY) s += ", relay";
	else if (p.path == NP_PATH_DIRECT) s += ", direct";
	return s;
}

// a build in words
static QString net_words(const netBuild& b) {
	return QString::fromStdString(xb_version_words(b.version, b.commit));
}

// this build, as HELLO and ROSTER carry it
static netBuild net_own_build() {
	netBuild b;
	b.version = XVERSION;
	b.commit = xb_commit();
	b.core = xb_core();
	return b;
}

// [tag][version][commit]: the tag first, where a build before it sent its commit
static void net_build_put(npwPut& o, const netBuild& b) {
	o.str(b.core.empty() ? std::string() : xb_tag(NP_PROTO, b.core));
	o.str(b.version);
	o.str(b.commit);
}

// a peer's, cut to a version's and a commit's length (it is shown and sent on); proto -1
// when the tag is none
static netBuild net_build_get(npwGet& g, int* proto) {
	netBuild b;
	const std::string tag = g.str();
	b.version = g.str().substr(0, 40);
	b.commit = g.str().substr(0, 40);
	if (!xb_tag_read(tag, proto, &b.core)) *proto = -1;
	return b;
}

// a guest's name in the host's words
QString net_peer_name(int peer) {
	for (const npPeerInfo& p : np_status().peers)
		if (p.id == peer) return QString::fromStdString(p.name);
	return "A guest";
}

static QString net_machine_name() {
	const xMachine* mac = xm_find(conf.macId);
	return QString::fromLocal8Bit((mac ? mac->name : conf.macId).c_str());
}

// host: the guest's link is still up
static bool net_peer_up(int peer) {
	for (const npPeerInfo& p : np_status().peers)
		if (p.id == peer) return p.state == NP_PEER_UP;
	return false;
}

// guest: who it is, for the host to check
void MainWin::netSendHello() {
	npwPut o;
	o.u8(NPW_HELLO);
	net_build_put(o, net_own_build());
	o.str(xm_signature());
	o.u8(NPHF_LIST | ((net_join_role == NPRO_OBSERVE) ? NPHF_OBSERVE : (net_join_role == NPRO_NAV) ? NPHF_NAV : 0));
	o.u64(np_sync_print());
	np_send(NP_HOST_ID, NPW_CHAN, o.b.data(), o.b.size(), true);
}

// host: the first slot no guest has, 1 to 3 (the host's is 0); 0 if none
static int net_free_slot(const QMap<int, int>& guests) {
	const QList<int> taken = guests.values();
	for (int s = 1; s < NPW_SLOTS; s++)
		if (!taken.contains(s)) return s;
	return 0;
}

// guest: the host's machine of that signature, its own one here when that is equal, else the
// host's borrowed for the session; false when neither
bool MainWin::netTakeMachine(const std::string& sig, const std::string& hints, std::string* why) {
	std::string own = xm_signature();
	if (xm_sig_same(sig, own)) return true;
	const std::string id = sig.substr(0, sig.find('\n'));
	// back to it if the join fails; a switch in the game ends as the session does
	if (netOwnMac.empty() && (!np_sync_on())) netOwnMac = conf.macId;
	if (((id != conf.macId) || xm_borrowed()) && xm_find(id)) {
		setMachine(id);
		own = xm_signature();
	}
	if (!xm_sig_same(sig, own)) {
		// the ROMs looked for with the machine running on
		if (!xm_borrow_find(sig, hints, why)) return false;
		emu_lock();		// the switch and the window's part of it with no frame between, as setMachine
		xm_borrow_take();
		onPrfChange();
		emu_unlock();
		emit s_machine();
		own = xm_signature();
	}
	if (!xm_sig_same(sig, own)) {
		if (why) *why = "it differs once loaded: " + xm_sig_differs(sig, own);
		return false;
	}
	setMessage(QString(xm_borrowed() ? " Netplay: %0 set as the host's " : " Netplay: switched to the host's %0 ")
		.arg(QString::fromLocal8Bit(xm_find(conf.macId)->name.c_str())));
	return true;
}

// sig: the host's (xm_signature), sent with NPR_MACHINE for the guest to take it
static void net_refuse(int peer, int why, const QString& words, const std::string& sig = std::string()) {
	xlog(XLG_NET, XLL_WARN, "netplay: peer %i turned away: %s", peer, words.simplified().toUtf8().constData());
	npwPut o;
	o.u8(NPW_REFUSE);
	o.u8(why);
	o.str(words.toStdString());
	if (why == NPR_MACHINE) {
		o.str(sig);
		o.str(xm_rom_hints());
	}
	np_send(peer, NPW_CHAN, o.b.data(), o.b.size(), true);
}

// host: the Next's folder card goes to a guest once it takes no more writes, if the host says so
// and the guest is still there
bool MainWin::netFolderSend(int peer) {
	bool yes = (netTest == NP_ROLE_HOST);
	if (!yes) {
		const QString dir = QDir::toNativeSeparators(QString::fromLocal8Bit(conf.zx->sdc->image));
		QMessageBox box(QMessageBox::Question, "Netplay", QString("%0 asks to join. Your Next's SD card is the folder\n%1\n\n"
			"Sending it makes the folder read-only. What the machine writes from then on stays in memory "
			"and is lost at a Hard Reset or when Xpeccy+ closes.").arg(net_peer_name(peer), dir),
			QMessageBox::NoButton, this);
		box.setTextFormat(Qt::PlainText);
		QPushButton* send = box.addButton("Send the Card", QMessageBox::AcceptRole);
		QPushButton* refuse = box.addButton("Refuse", QMessageBox::RejectRole);
		box.setDefaultButton(refuse);		// the host may be pressing keys in play: Enter or Space must not send it
		box.setEscapeButton(refuse);
		netFolderAsking = true;
		box.exec();
		netFolderAsking = false;
		yes = (box.clickedButton() == send);
	}
	if (!yes || !net_peer_up(peer)) return false;
	np_sync_card_keep(conf.zx);
	return true;
}

// A sync message the window answers: the host checks a HELLO and lets the guest have the
// machine, a guest takes a refusal or puts the host's machine in
void MainWin::netSyncMessage(int peer, const std::vector<uint8_t>& msg) {
	const npStatus st = np_status();
	npwGet g(msg.data(), msg.size());
	const int type = g.u8();
	if ((type == NPW_HELLO) && (st.role == NP_ROLE_HOST)) {
		if (netSyncGuests.contains(peer)) return;		// let in once: another would send the machine to all
		const QString mine = QString::fromStdString(xb_own_words());
		int proto = -1;
		const netBuild nb = net_build_get(g, &proto);
		if (!g.bad && (proto < 0)) {
			// a build before the tag: its HELLO is another, its refusal is all it reads
			net_refuse(peer, NPR_BUILD, QString("The host runs Xpeccy+ %0 with a newer netplay. Update to %0 or later").arg(mine));
			setMessage(QString(" %0 could not join (older Xpeccy+) ").arg(net_peer_name(peer)));
			return;
		}
		const std::string sig = g.str();
		const unsigned hf = g.u8();
		const uint64_t print = (proto == NP_PROTO) ? g.u64() : 0;	// another's hello may end here
		const bool nav = hf & NPHF_NAV;
		const bool watch = (hf & NPHF_OBSERVE) || nav;
		if (g.bad || (sig.size() > XM_SIG_MAX)) {
			net_refuse(peer, NPR_BROKEN, "Your request was broken");
			return;
		}
		const QString theirs = net_words(nb);
		if (proto != NP_PROTO) {
			net_refuse(peer, NPR_PROTO, QString("The host runs Xpeccy+ %0, you run %1. Their netplay versions differ. Use the same build").arg(mine, theirs));
			setMessage(QString(" %0 could not join (Xpeccy+ %1) ").arg(net_peer_name(peer), theirs));
			return;
		}
		const std::string own = xm_signature();
		if (!xm_sig_same(own, sig)) {
			net_refuse(peer, NPR_MACHINE, QString("The host's machine differs: %0").arg(QString::fromStdString(xm_sig_differs(own, sig))), own);
			return;
		}
		if (print != np_sync_print()) {
			net_refuse(peer, NPR_FIELDS, QString("The host runs Xpeccy+ %0, you run %1. They cannot play together on %2. Use the same build or another machine")
				.arg(mine, theirs, net_machine_name()));
			setMessage(QString(" %0 could not join (Xpeccy+ %1) ").arg(net_peer_name(peer), theirs));
			return;
		}
		// a player: the first slot no guest has, 1 to 3 (the host's is 0); an observer none
		const int slot = watch ? -1 : net_free_slot(netSyncGuests);
		if (!slot) {
			net_refuse(peer, NPR_FULL, "No slot is free. Join as an observer");
			return;
		}
		// a Next on a folder of the user's that takes the machine's writes: sent once the host
		// lets it take no more, asked about one guest at a time
		const int folder = np_sync_card_folder(conf.zx);
		if (folder == NPC_BIG) {
			net_refuse(peer, NPR_CARD, QString("The host's SD card folder holds more than netplay sends (%0 MB)").arg(NPC_PARTS_MAX));
			return;
		}
		if (folder == NPC_FOLDER) {
			if (netFolderAsking) {
				net_refuse(peer, NPR_CARD, "The host is answering another player. Join again in a moment");
				return;
			}
			if (!netFolderSend(peer)) {
				if (net_peer_up(peer)) net_refuse(peer, NPR_CARD, "The host did not send the folder its Next uses as an SD card");
				return;
			}
			if (netSyncGuests.contains(peer)) return;		// in by another hello while the host was asked
		}
		// another core plays, said on both sides: a drift it makes is put right by a resync
		if (nb.core != xb_core()) {
			xlog(XLG_NET, XLL_INFO, "netplay: peer %i plays on another build: %s", peer, theirs.toUtf8().constData());
			setMessage(QString(" %0 runs a different build, Xpeccy+ %1 ").arg(net_peer_name(peer), theirs));
		}
		netPeerBuild.insert(peer, nb);
		netSyncGuests.insert(peer, slot);
		if (nav) netNavigators.insert(peer);
		else netNavigators.remove(peer);
		// a colour of its own: the first no one has (the host's counted)
		if (!netColors.contains(NP_HOST_ID)) netColors.insert(NP_HOST_ID, 0);
		if (!netColors.contains(peer)) {
			int c = 0;
			while ((c < NET_COLORS - 1) && netColors.values().contains(c)) c++;
			netColors.insert(peer, c);
		}
		const bool fresh = (!np_sync_on());
		np_sync_host_start(conf.zx);
		np_sync_admit(peer, slot, hf & NPHF_LIST);
		// --role's for the host: from the session's start, its own to change after
		if (fresh && (net_host_role >= 0)) netSetHostRole(net_host_role);
		netSendRoster();
		netWaitBack(peer);		// one the game waits for, back
		return;
	}
	if ((type == NPW_REFUSE) && (st.role == NP_ROLE_GUEST)) {
		const int why = g.u8();
		QString words = QString::fromStdString(g.str());
		if (why == NPR_MACHINE) {
			// the host's machine, its own here or borrowed for the session: switched to, asked
			// again - once a join, a host that refuses it still has the last word
			const std::string sig = g.str(), hints = g.str();
			std::string lack;
			if (!g.bad && (netBorrowFor != st.attempt)) {
				netBorrowFor = st.attempt;
				if (netTakeMachine(sig, hints, &lack)) {
					netSendHello();
					return;
				}
			}
			if (!lack.empty()) words += QString(".\nIt cannot run here: %0").arg(QString::fromStdString(lack));
		}
		// a host before the tag names its commit
		if (why == NPR_BUILD)
			words = QString("The host runs an older Xpeccy+ that plays only with the same build. The host needs to update.\nYou run %0")
				.arg(QString::fromStdString(xb_own_words()));
		xlog(XLG_NET, XLL_WARN, "netplay: refused: %s", words.simplified().toUtf8().constData());
		QMessageBox box(QMessageBox::Warning, "Netplay", words, QMessageBox::Ok, this);
		box.setTextFormat(Qt::PlainText);
		np_leave();
		box.exec();
		return;
	}
	if ((type == NPW_HOLD) && (st.role == NP_ROLE_GUEST)) {
		int why = g.u8();
		static const char* say[] = {"", "paused", "loading", "busy", "Fast mode", "waiting for players"};
		setMessage(QString(" Held by the host: %0 ").arg(say[((why >= NPH_PAUSE) && (why <= NPH_LOST)) ? why : NPH_OTHER]));
		return;
	}
	if ((type == NPW_PAUSE) && (st.role == NP_ROLE_HOST)) {
		const int on = g.u8();
		if (!g.bad) netPauseIn(peer, on);
		return;
	}
	if ((type == NPW_PAUSED) && (st.role == NP_ROLE_GUEST)) {
		const int what = g.u8();
		const int secs = g.u8();
		if (g.bad) return;
		if (what == NPPA_ASKED) setMessage(" Asked the host for a pause ");
		else if (what == NPPA_WAIT) setMessage(QString(" Ask again in %0 s ").arg(secs), 3.0, OSDT_ASK);
		else if (what == NPPA_NO) setMessage(" The host said no ");
		else if (what == NPPA_YOURS) setMessage(" Paused for you. Pause to go on ");
		else setMessage(" Only the host can pause ");
		return;
	}
	if ((type == NPW_PEN) && (st.role == NP_ROLE_HOST)) {
		const int on = g.u8();
		if (!g.bad) netPenIn(peer, on);
		return;
	}
	if ((type == NPW_AGAIN) && (st.role == NP_ROLE_GUEST)) {
		xlog(XLG_NET, XLL_INFO, "netplay: a game starts on the host: the snow notice again");
		snowRestart();
		return;
	}
	if ((type == NPW_WAIT) && (st.role == NP_ROLE_GUEST)) {
		netWaitIn(msg.data() + 1, msg.size() - 1);
		return;
	}
	if (type == NPW_POINT) {
		netMarksIn(peer, msg.data() + 1, msg.size() - 1);
		return;
	}
	if ((type == NPW_ROSTER) && (st.role == NP_ROLE_GUEST)) {
		std::vector<netPlayer> list;
		const int n = g.u8();
		const int you = g.u8();
		const int rule = g.u8();
		for (int i = 0; i < n; i++) {
			netPlayer p;
			p.id = g.u8();
			const int slot = g.u8();
			p.slot = (slot < NP_SLOTS) ? slot : -1;	// 255 none; past the slots too (a table's index)
			p.role = g.u8();
			p.color = g.u8();
			p.name = QString::fromStdString(g.str());
			int proto;
			p.build = net_build_get(g, &proto);
			p.me = (i == you);
			list.push_back(p);
		}
		if (!g.bad) {
			// the host's build of another core, said as it comes: a resync may be its doing
			const netBuild& hb = list.empty() ? netBuild() : list[0].build;
			if (!hb.core.empty() && (hb.core != xb_core()) && (netRoster.empty() || !(netRoster[0].build == hb))) {
				xlog(XLG_NET, XLL_INFO, "netplay: the host plays on another build: %s", net_words(hb).toUtf8().constData());
				setMessage(QString(" The host runs a different build, Xpeccy+ %0 ").arg(net_words(hb)));
			}
			netRoster = list;
			netPauseRule = rule;
			// the marks of one gone, or no longer a navigator, go with it
			for (int id : netMarkOf.keys()) {
				bool nav = false;
				for (const netPlayer& p : list) if ((p.id == id) && (p.role == NPRO_NAV)) nav = true;
				if (!nav) netMarkOf.remove(id);
			}
			netDrawRoster();
		}
		return;
	}
	if ((type == NPW_CARD) && (st.role == NP_ROLE_GUEST)) {
		netCardIn(msg);
		return;
	}
	if ((type == NPW_STATE) && (st.role == NP_ROLE_GUEST)) {
		std::vector<uint8_t> state;		// the message opened
		npSyncState st;
		bool ok = np_sync_state_open(msg, &state) && np_sync_state_read(state, &st);
		// what only the host's own files hold is not opened here: out before any of it goes in
		auto lacking = [this](int lack) {
			netLeaveSaying((lack & SZXP_CARD) ? "Left the session. The host's Next runs on an SD card that netplay cannot send"
				: "Left the session. The host's tape or disk could not be sent");
		};
		const std::string later = ok ? npw_extras_lack(st.extras) : std::string();
		if (!later.empty()) {
			xlog(XLG_NET, XLL_WARN, "netplay: the host's machine needs \"%s\", which this build does not know", later.c_str());
			netLeaveSaying("Left the session. The host's Xpeccy+ is newer and uses something yours does not support. Update Xpeccy+");
			return;
		}
		int lack = ok ? szx_session_peek(st.szx, st.szxLen) : 0;
		if (ok && (st.card == NPC_CARD)) lack &= ~SZXP_CARD;		// it came with the STATE
		if (ok && (st.card == NPC_FOLDER)) {
			netLeaveSaying("Left the session. The host did not send the folder its Next uses as an SD card");
			return;
		}
		if (ok && (st.card == NPC_BIG)) {
			netLeaveSaying(st.cardParts ? QString("Left the session. The host's SD card holds more than netplay sends (%0 MB)")
					.arg(NPC_PARTS_MAX)
				: QString("Left the session. The host's SD card image is over %0 GB, too big for netplay").arg(NPC_IMAGE_MAX >> 30));
			return;
		}
		if (lack) {
			lacking(lack);
			return;
		}
		// the host's card, from the parts that came before it and the card in: one that lacks
		// some asks for them, and this STATE does not go in (the host sends another)
		std::unique_ptr<sdcMem, void(*)(sdcMem*)> card(nullptr, sdc_mem_free);
		if (ok && (st.card == NPC_CARD)) {
			sdcMem* made = nullptr;
			std::vector<uint32_t> want;
			uint32_t cameAs;
			uint64_t got, total;
			int parts, of;
			npc_guest_progress(&cameAs, &got, &total, &parts, &of);
			const bool came = of && (cameAs == st.cardSerial);
			emu_lock();
			bool in = npc_guest_make(st.cardSerial, st.cardMap, conf.zx->sdc, &made, &want);
			emu_unlock();
			if (!in && !want.empty()) {
				// what this side kept on disk of a session before, out of the lock
				const qint64 t0 = QDateTime::currentMSecsSinceEpoch();
				const int lacked = (int)want.size();
				const int found = npc_cache_fill(st.cardMap, want);
				if (found) {
					xlog(XLG_NET, XLL_INFO, "netplay: %i of %i parts of the host's SD card from the cache (%lld ms)", found, lacked,
						QDateTime::currentMSecsSinceEpoch() - t0);
					emu_lock();
					in = npc_guest_make(st.cardSerial, st.cardMap, conf.zx->sdc, &made, &want);
					emu_unlock();
				}
			}
			if (!in && want.empty()) {
				netLeaveSaying("Left the session. No memory for the host's SD card");
				return;
			}
			if (!in) {
				// not an answer: a new card's list alone, one that went to all before the host
				// had this side's ask, or another program's while the look goes on
				const bool answer = came && netCardAsked;
				if (came) netCardAsked = false;
				if (answer ? (++netCardWants > NPC_WANT_MAX) : (++netCardLists > NPC_LIST_MAX)) {
					netLeaveSaying("Left the session. The host's SD card arrived incomplete");
					return;
				}
				if (!netOwnStart(peer, st.cardSerial, st.cardMap, want)) netCardAsk(peer, st.cardSerial, want);
				return;
			}
			made->ro = st.cardMap.ro;	// the lock switch comes with the SZX
			card.reset(made);
		}
		netOwnStop();
		netOwnLooked = netCardAsked = false;		// the host's next card may have more of it
		netCardWants = netCardLists = 0;
		// the frames on a guess put right on the machine they ran on, and no frame more before
		// the STATE goes in: the lock is let go only for a switch of machines (the old one's go),
		// and no frame runs meanwhile
		const bool other = ok && !xm_sig_same(st.sig, xm_signature());
		if (ok) {
			emu_lock();
			np_sync_state_settle(conf.zx, st.you);
			if (other) {
				np_sync_switching();
				emu_unlock();
			}
		}
		// the host switched machines: so does this side, if it has that one alike
		std::string miss;
		if (other && !netTakeMachine(st.sig, st.hints, &miss)) {
			netLeaveSaying(QString("The host switched to %0. It cannot run here: %1")
				.arg(QString::fromStdString(st.sig.substr(0, st.sig.find('\n'))).left(64), QString::fromStdString(miss)));
			return;
		}
		if (ok && (st.print != np_sync_print())) {
			if (!other) emu_unlock();
			const QString host = netRoster.empty() ? QString("another Xpeccy+") : "Xpeccy+ " + net_words(netRoster[0].build);
			netLeaveSaying(QString("Left the session. The host runs %0, you run %1. They cannot play together on %2")
				.arg(host, QString::fromStdString(xb_own_words()), net_machine_name()));
			return;
		}
		if (ok) {
			np_guards_on();
			if (other) emu_lock();
			ok = np_sync_state_pre(conf.zx, st);
			if (ok && card) {
				const uint32_t sectors = st.cardMap.sectors;
				xm_next_card_session(card.release(), sectors);
				xlog(XLG_FILE, XLL_INFO, "szx: the host's SD card, %u MB, %i parts held", sectors >> 11, (int)st.cardMap.parts.size());
			} else if (ok && conf.zx->sdc->mem) {
				xlog(XLG_FILE, XLL_INFO, "szx: SD card out, the host has none");	// a host's card of a session before
				xm_next_card_none();
			}
			if (ok) {
				// the machine replaced, in part too when a tape or disk of it did not go in: what
				// was set on the old one goes before leaving as well
				serial_session_esp();		// else the load boots the module this side still has
				lack = np_szx_put(conf.zx, st.szx, st.szxLen);
				serial_session_esp();
				x_state_replaced();		// a guest's own: np_event leaves it
				ok = !lack && np_sync_state_in(conf.zx, peer, st);
			}
			emu_unlock();
		}
		if (ok) {
			// in the game: the machine it had before stays known for the session's end
			if (netHomeMac.empty()) {
				netHomeMac = netOwnMac.empty() ? conf.macId : netOwnMac;
				snowRestart();		// the host's game now, not its own
				const Computer* comp = conf.zx;
				snowJoined.clear();
				if (comp->tape->path) snowJoined << QString::fromLocal8Bit(comp->tape->path);
				if (comp->dif->flp[0]->path) snowJoined << QString::fromLocal8Bit(comp->dif->flp[0]->path);
			}
			netOwnMac.clear();
			xm_nv_hold();		// the host's CMOS and clock are in it now, not this side's to keep
			netBorrowSaid = false;
			netOwnPausesEnd();
			// in a game again: a link lost before it is over
			netStateTaken();
		} else if (lack > 0) {
			lacking(lack);		// a tape or disk of it that would not go in
		} else {
			netLeaveSaying("The host's machine arrived incomplete");
		}
	}
}

// guest: the host sends the machine again with these parts of its card
void MainWin::netCardAsk(int peer, uint32_t serial, const std::vector<uint32_t>& want) {
	if (want.empty()) xlog(XLG_NET, XLL_INFO, "netplay: the host's SD card is whole here, asking the host for the machine");
	else if (netCardWants) xlog(XLG_NET, XLL_WARN, "netplay: %i parts of the host's SD card still lacking: asked again", (int)want.size());
	else xlog(XLG_NET, XLL_INFO, "netplay: asking the host for %i parts of its SD card", (int)want.size());
	netCardAsked = true;
	np_sync_card_want(peer, serial, want);
}

// false: looked already, or too little to look for
bool MainWin::netOwnStart(int peer, uint32_t serial, const npcManifest& m, const std::vector<uint32_t>& want) {
	if (!netOwn) {
		if (netOwnLooked || (want.size() < NPC_LIST_MIN)) return false;
		netOwnLooked = true;
		auto look = std::make_shared<netOwnLook>();
		look->since = QDateTime::currentMSecsSinceEpoch();
		netOwn = look;
		const QString own = sn_own_release();
		netOwnWorkers++;
		mediaThread([look, own, m, want]() {
			std::vector<uint32_t> left = want;
			auto stop = [look]() {return look->stop || (QDateTime::currentMSecsSinceEpoch() - look->since > NP_OWN_MS);};
			for (const QString& dir : sn_system_here(own)) {
				if (left.empty() || stop()) break;
				vFat* vf = vfat_scan_base(dir, m.sectors, stop);
				{
					npcAhead ahead(vf, stop);
					npc_own_find(m, &left, vf, stop, &look->own);
				}
				vfat_free(vf);
			}
			netOwnWorkers--;
		}, [this, look]() {netOwnEnd(look, true);});
		QTimer::singleShot(NP_OWN_STUCK_MS, this, [this, look]() {netOwnEnd(look, false);});
	}
	// another STATE while it goes on: that one's lack is asked for
	netOwn->peer = peer;
	netOwn->serial = serial;
	netOwn->m = m;
	netOwn->want = want;
	netMachineComing();
	return true;
}

// done: its worker is through, what it found can be taken
void MainWin::netOwnEnd(const std::shared_ptr<netOwnLook>& look, bool done) {
	if (netOwn != look) return;		// stopped, or asked already
	netOwnStop();
	const int lacked = (int)look->want.size();
	const int found = done ? npc_own_put(look->m, &look->want, &look->own) : 0;
	xlog(XLG_NET, XLL_INFO, "netplay: %i of %i parts of the host's SD card from this side's System/Next (%lld ms)", found, lacked,
		QDateTime::currentMSecsSinceEpoch() - look->since);
	netMachineComing();
	netCardAsk(look->peer, look->serial, look->want);
}

void MainWin::netOwnStop() {
	if (netOwn) netOwn->stop = true;
	netOwn.reset();
}

// the window's end: no look goes on past it, or the statics of the scan would end under it. One in a
// read that hangs is left behind: the read over, it ends at its next ask whether to stop
void MainWin::netOwnFinish() {
	netOwnStop();
	QElapsedTimer t;
	t.start();
	while (netOwnWorkers && (t.elapsed() < NP_OWN_EXIT_MS)) QThread::msleep(5);
	if (netOwnWorkers) xlog(XLG_NET, XLL_WARN, "netplay: a read of this side's System/Next hangs, left behind");
}

// guest: a part of the host's SD card, or the head before them; the transfer shown as it goes
// (four times a second), and the wait for the machine not taken for a host gone quiet
void MainWin::netCardIn(const std::vector<uint8_t>& msg) {
	npwGet g(msg.data() + 1, msg.size() - 1);
	const int kind = npc_guest_in(g);
	if (!kind) {
		xlog(XLG_NET, XLL_WARN, "netplay: a broken part of the host's SD card dropped");
		return;
	}
	uint32_t serial;
	uint64_t got, total;
	int parts, of;
	npc_guest_progress(&serial, &got, &total, &parts, &of);
	const qint64 now = QDateTime::currentMSecsSinceEpoch();
	if (kind == 1) {
		xlog(XLG_NET, XLL_INFO, "netplay: the host's SD card coming, %i parts, %i KB", of, (int)(total >> 10));
		netCardHeadAt = now;
	} else if ((parts == of) && netCardHeadAt) {
		const double s = qMax<qint64>(1, now - netCardHeadAt) / 1000.0;
		xlog(XLG_NET, XLL_INFO, "netplay: the host's SD card came, %i KB in %.1f s (%.2f MB/s)", (int)(got >> 10), s, got / 1e6 / s);
		netCardHeadAt = 0;
	}
	netMachineComing();
	if ((parts < of) && (now - netCardSaidAt < 250)) return;
	netCardSaidAt = now;
	setMessage(QString(" Receiving the host's SD card: %0 of %1 MB ").arg(QString::number(got / 1048576.0, 'f', 1),
		QString::number(total / 1048576.0, 'f', 1)), (parts < of) ? 30.0 : 3.0, OSDT_CARD);
}

// host: a guest taking the card, in the status bar while it is on its way: what it was sent
// less what the link still holds for it
void MainWin::netCardOutShow(const npStatus& st) {
	const std::map<int, npCardSent> sent = np_sync_card_sent();
	for (const auto& s : sent) {
		if (netCardOutSeen.value(s.first) == s.second.serial) continue;
		netCardOutSeen[s.first] = s.second.serial;
		netCardOut[s.first] = s.second;		// a new one: shown from now on
		netCardOutAt[s.first] = QDateTime::currentMSecsSinceEpoch();
	}
	QStringList lines;
	for (auto it = netCardOut.begin(); it != netCardOut.end();) {
		const npPeerInfo* peer = nullptr;
		for (const npPeerInfo& p : st.peers)
			if (p.id == it.key()) peer = &p;
		// the stream never empties (frames go on it all the time): under a window is sent
		if (!peer || (peer->queued < NP_BACKLOG)) {
			if (peer) {
				const double s = qMax<qint64>(1, QDateTime::currentMSecsSinceEpoch() - netCardOutAt.value(it.key())) / 1000.0;
				xlog(XLG_NET, XLL_INFO, "netplay: the SD card to %s through, %i KB in %.1f s (%.2f MB/s)", peer->name.c_str(),
					(int)(it.value().parts >> 10), s, it.value().parts / 1e6 / s);
			}
			netCardOutAt.remove(it.key());
			it = netCardOut.erase(it);
			continue;
		}
		// the STATE goes behind the parts: what the link holds past it is of the card
		const npCardSent& c = it.value();
		const uint64_t left = (peer->queued > c.after) ? std::min<uint64_t>(peer->queued - c.after, c.parts) : 0;
		lines << QString("%0: %1 of %2 MB").arg(QString::fromStdString(peer->name), QString::number((c.parts - left) / 1048576.0, 'f', 1),
			QString::number(c.parts / 1048576.0, 'f', 1));
		++it;
	}
	if (!lines.isEmpty()) statusBar->showMessage(" Sending the SD card to " + lines.join(", ") + " ", 2000);
}

// A guest out of the session on its own, told why (logged too) in a box that holds nothing up
void MainWin::netLeaveSaying(const QString& text) {
	netOwnStop();
	// plain np_leave: a reason would be "lost" and hold the host
	np_sync_end(conf.zx);
	np_leave();
	xlog(XLG_NET, XLL_WARN, "netplay: %s", text.toUtf8().constData());
	QMessageBox* box = new QMessageBox(QMessageBox::Warning, "Netplay", text, QMessageBox::Ok, this);
	box->setTextFormat(Qt::PlainText);
	box->setAttribute(Qt::WA_DeleteOnClose);
	box->setWindowModality(Qt::NonModal);
	box->show();
}

// guest, the host's machine in: what stopped this side's own before the join holds none of the
// host's. A window open since then stays open, as one opened in a session
void MainWin::netOwnPausesEnd() {
	if (pause_has(PR_DEBUG)) emit s_debug_off();
	dezog_end();
	if (pause_has(PR_VIEW)) viewEnd();
	const int own = ~(PR_QUIT | PR_EXIT | PR_EXTRA | PR_NETLOST | PR_DEBUG);
	if (!((conf.emu.pause | conf.emu.pauseReq) & own)) return;
	pause_del(PR_PAUSE);		// not by pause(): that asks the host to go on
	conf.emu.pauseReq &= ~PR_PAUSE;
	pause(false, own & ~PR_PAUSE);
}

// A pause in a session: one for the window's sake (a menu, the focus, Save History) stops
// no one. The host's others hold the session (np_sync_phase); a guest's stop nothing - its
// Pause asks the host, when the host lets guests pause (a toggle; off: go on). What is left of
// the mask
int MainWin::netPauseMask(int msk, bool on) {
	// a guest's Pause: a player's or a navigator's, when the host lets it
	bool mine = np_sync_guest() && (netPauseRule != NPGP_OFF);
	const netPlayer* me = net_me(netRoster);
	if (me && (me->role == NPRO_OBSERVE)) mine = false;
	const bool host = (np_status().role == NP_ROLE_HOST);
	if (!on) {
		if ((msk & PR_PAUSE) && mine) np_sync_guest_pause(0);
		if ((msk & PR_PAUSE) && host) netPauseGiven.clear();	// gone on: the pause is no one's
		return msk;		// whatever stops this side goes off
	}
	msk &= ~(PR_MENU | PR_FOCUS | PR_SAVES);
	if ((msk & PR_PAUSE) && host && !netPauseAsk.isEmpty()) netPauseGive();	// the host's Pause answers
	if (!np_sync_guest()) return msk;
	if (msk & PR_PAUSE) {
		if (mine) np_sync_guest_pause(-1);
		else setMessage(" Only the host can pause ");
	}
	return msk & (PR_QUIT | PR_EXIT | PR_EXTRA);
}

// host: a guest's Pause, as Guests' Pause says
void MainWin::netPauseIn(int peer, int on) {
	const bool may = (netSyncGuests.value(peer, -1) > 0) || netNavigators.contains(peer);
	const int rule = conf.netplay.guestPause;
	if (!may || (rule == NPGP_OFF)) {
		netPauseAnswer(peer, NPPA_HOSTS);
		return;
	}
	const bool paused = (conf.emu.pause | conf.emu.pauseReq) & PR_PAUSE;
	if (rule == NPGP_ALL) {
		// any of them pauses and goes on, but a pause of the host's own stays the host's
		if (on && !paused) {
			netPauseGiven.insert(peer);
			pause(true, PR_PAUSE);
			setMessage(" Paused by a guest ");
		} else if (!on && paused && !netPauseGiven.isEmpty()) {
			pause(false, PR_PAUSE);
		} else if (!on) {
			netPauseAnswer(peer, NPPA_HOSTS);
		}
		return;
	}
	if (!on) {
		// only the one it was given to goes on
		if (netPauseGiven.contains(peer) && paused) pause(false, PR_PAUSE);
		else netPauseAnswer(peer, NPPA_HOSTS);
		return;
	}
	if (paused || netPauseAsk.contains(peer)) return;
	const qint64 now = QDateTime::currentMSecsSinceEpoch();
	const qint64 no = netPauseNo.value(peer, 0);
	if (no && (now - no < NP_PAUSE_AGAIN_MS)) {
		netPauseAnswer(peer, NPPA_WAIT, int((NP_PAUSE_AGAIN_MS - (now - no) + 999) / 1000));
		return;
	}
	netPauseAsk[peer] = now;
	netPauseAnswer(peer, NPPA_ASKED);
	netPauseShow();
}

void MainWin::netPauseAnswer(int peer, int what, int secs) {
	npwPut o;
	o.u8(NPW_PAUSED);
	o.u8(what);
	o.u8(qBound(0, secs, 255));
	np_send(peer, NPW_CHAN, o.b.data(), o.b.size(), true);
}

// host: the pause given to those asking (the bar's Pause, or the host's own)
void MainWin::netPauseGive() {
	const QList<int> who = netPauseAsk.keys();
	netPauseAsk.clear();
	netPauseShow();
	for (int peer : who) {
		netPauseGiven.insert(peer);
		netPauseAnswer(peer, NPPA_YOURS);
	}
	if (!((conf.emu.pause | conf.emu.pauseReq) & PR_PAUSE)) pause(true, PR_PAUSE);
}

// host: Not now; all: every request, else only those gone unanswered too long
void MainWin::netPauseRefuse(bool all) {
	const qint64 now = QDateTime::currentMSecsSinceEpoch();
	for (auto it = netPauseAsk.begin(); it != netPauseAsk.end();) {
		if (!all && (now - it.value() < NP_PAUSE_WAIT_MS)) {
			++it;
			continue;
		}
		netPauseNo[it.key()] = now;
		netPauseAnswer(it.key(), NPPA_NO);
		it = netPauseAsk.erase(it);
	}
	netPauseShow();
}

// host: the bar over the top of the picture, with who asks; gone with no one asking
void MainWin::netPauseShow() {
	if (netPauseAsk.isEmpty()) {
		if (netPauseBar) netPauseBar->hide();
		netPauseTimer.stop();
		netOverlaysChanged();
		return;
	}
	if (!netPauseBar) {
		netPauseBar = net_overlay(this, "npPauseBar");
		QHBoxLayout* lay = new QHBoxLayout(netPauseBar);
		lay->setContentsMargins(10, 6, 6, 6);
		netPauseText = new QLabel;
		netPauseText->setTextFormat(Qt::RichText);
		lay->addWidget(netPauseText);
		lay->addSpacing(8);
		QPushButton* give = net_button("Pause", "npPauseGive", ":/images/time-pause-16.png");
		QPushButton* no = net_button("Not now", "npPauseNo", ":/images/cancel.png");
		lay->addWidget(give);
		lay->addWidget(no);
		connect(give, &QPushButton::clicked, this, [this]() {netPauseGive();});
		connect(no, &QPushButton::clicked, this, [this]() {netPauseRefuse(true);});
		connect(&netPauseTimer, &QTimer::timeout, this, [this]() {
			netPauseRefuse(conf.netplay.guestPause != NPGP_ASK);	// at once if the rule changed
		});
	}
	// the names are the guests' own words: escaped
	QStringList names;
	const std::vector<netPlayer> list = netPlayers();
	for (int peer : netPauseAsk.keys())
		for (const netPlayer& p : list)
			if (p.peer == peer) names.push_back(QString("<b>%0</b>").arg(p.name.toHtmlEscaped()));
	QString who = names.isEmpty() ? QString("A guest") : names.last();
	if (names.size() > 1) who = QStringList(names.mid(0, names.size() - 1)).join(", ") + " and " + names.last();
	netPauseText->setText(QString("%0 %1 for a pause").arg(who, (names.size() > 1) ? "ask" : "asks"));
	netPauseBar->show();
	netOverlaysChanged();
	if (!netPauseTimer.isActive()) netPauseTimer.start(500);
}

// the session over: no requests, no one's pause
void MainWin::netPauseReset() {
	netPauseAsk.clear();
	netPauseGiven.clear();
	netPauseNo.clear();
	netPauseRule = NPGP_OFF;
	netPauseShow();
}

// host: Guests' Pause from the Netplay menu, kept as the Network page's; the guests learn it
// with the roster
void MainWin::netSetGuestPause(int rule) {
	conf.netplay.guestPause = rule;
	saveConfig();
	if (rule != NPGP_ASK) netPauseRefuse(true);
	if (rule == NPGP_OFF) netPauseGiven.clear();
	netSendRoster();
}

void MainWin::initNetplay() {
	np_refused = [this]() {setMessage(" Only the host can do that ");};
	npc_cache_open((QString::fromLocal8Bit(conf.path.confDir.c_str()) + "/netplay-cards").toUtf8().toStdString(), NPC_CACHE_MAX);
	connect(&netMarkTimer, &QTimer::timeout, this, &MainWin::netMarksTick);
	np_sync_install([this](int peer, const std::vector<uint8_t>& msg) {
		// the netplay thread
		QMetaObject::invokeMethod(this, [this, peer, msg]() {netSyncMessage(peer, msg);}, Qt::QueuedConnection);
	});
	np_on_change([this]() {
		// the netplay thread: one update queued at a time
		if (netDue.exchange(true)) return;
		QMetaObject::invokeMethod(this, [this]() {
			netDue = false;
			netUpdate();
		}, Qt::QueuedConnection);
	});
	// the light's figures go on changing with no news from the link
	QTimer* t = new QTimer(this);
	connect(t, &QTimer::timeout, this, [this]() {
		if (np_status().role != NP_ROLE_OFF) netUpdate();
	});
	t->start(1000);
	t = new QTimer(this);
	connect(t, &QTimer::timeout, this, []() {np_sync_alive();});
	t->start(100);
}

void MainWin::netUpdate() {
	const npStatus st = np_status();
	net_join_update(st);
	netGoneIn(st);
	if (grabMice && !np_sync_mouse_mine()) mouseGrabOff();	// the mouse went to another player
	// parts of a card that came for a link now gone go too, with or without a STATE
	if ((st.role != NP_ROLE_GUEST) || (st.state != NP_UP)) {
		netOwnStop();
		npc_guest_drop();
		osdLog.drop(OSDT_CARD);
	}
	if (np_sync_guest() && conf.zx->sdc->mem && conf.zx->sdc->mem->full)
		netLeaveSaying(QString("Left the session. The machine wrote more to the host's SD card than fits here (%0 MB)").arg(NPC_HELD_MAX));
	// the session: a guest says who it is once linked; it ends with the link, or for the
	// host when the last guest has gone
	if ((st.role == NP_ROLE_GUEST) && (st.state == NP_UP) && (netHelloFor != st.attempt)) {
		netHelloFor = st.attempt;
		netCardWants = netCardLists = 0;
		netCardAsked = false;
		npc_guest_drop();		// parts of a link before this one
		netOwnStop();
		netOwnLooked = false;
		netSendHello();
	}
	np_sync_card_ahead(st.role == NP_ROLE_HOST);		// the card read for a guest before one comes
	if (st.role == NP_ROLE_HOST) {
		for (auto it = netSyncGuests.begin(); it != netSyncGuests.end();) {
			bool here = false;
			for (const npPeerInfo& p : st.peers)
				if (p.id == it.key()) here = true;
			if (here) {
				++it;
				continue;
			}
			// the others play on: its slot empties at a frame end
			if (netSyncGuests.size() > 1) np_sync_part(it.key());
			netNavigators.remove(it.key());
			netColors.remove(it.key());
			netMarkOf.remove(it.key());
			// a pause it had goes with it, when no one else has one
			if (netPauseGiven.remove(it.key()) && netPauseGiven.isEmpty() && ((conf.emu.pause | conf.emu.pauseReq) & PR_PAUSE))
				pause(false, PR_PAUSE);
			if (netPauseAsk.remove(it.key())) netPauseShow();
			netPeerBuild.remove(it.key());
			it = netSyncGuests.erase(it);
		}
		netSendRoster();
		netCardOutShow(st);
	}
	if ((np_sync_on()) && ((st.role == NP_ROLE_OFF) || ((st.role == NP_ROLE_GUEST) && (st.state != NP_UP))
			|| ((st.role == NP_ROLE_HOST) && netSyncGuests.isEmpty()))) {
		// a guest's game over: the bar says why
		const bool guest = np_sync_guest();
		np_sync_end(conf.zx);
		netStallLog.clear();
		netGuestOver(st, guest);
		netHostRole = NPRO_PLAY;
		netSyncGuests.clear();
		netNavigators.clear();
		netColors.clear();
		netMarksClear();
		netPauseReset();
		netRosterSent.clear();
		netRoster.clear();
		netPeerBuild.clear();
		netCardWants = netCardLists = 0;
		netCardOut.clear();
		netCardOutSeen.clear();
		netCardOutAt.clear();
		setTape = nullptr;		// a tape of a set is one again (watchTapeSet)
		watchTapeSet(conf.zx);
	}
	netLostTick(st);
	// players in and out over the picture, the rest in the status bar
	if (st.screenSeq != netScreen) {
		const unsigned fresh = qMin<unsigned>(st.screenSeq - netScreen, (unsigned)st.screen.size());
		netScreen = st.screenSeq;
		QStringList lines;
		for (size_t i = st.screen.size() - fresh; i < st.screen.size(); i++) lines << QString::fromStdString(st.screen[i]);
		if (!lines.isEmpty()) setMessage(" " + lines.join(", ") + " ", 4.0);
	}
	if (st.noteSeq != netNotes) {
		netNotes = st.noteSeq;
		if (!st.notes.empty()) statusBar->showMessage(" " + QString::fromStdString(st.notes.back()) + " ", 6000);
	}
	// guest, out of the session: a join that failed before the game puts back the machine it
	// switched from; after the game the host's settings run on, said once - or, when the
	// Network page asks for it, its own machine comes back, started afresh even when it was
	// alike: the game in it is the host's
	if (st.role != NP_ROLE_GUEST) {
		if (!netOwnMac.empty()) {
			const std::string back = netOwnMac;
			netOwnMac.clear();
			if ((back != conf.macId) || xm_borrowed()) setMachine(back);
		}
		if (!netHomeMac.empty()) {
			const std::string home = netHomeMac;
			netHomeMac.clear();
			if (conf.netplay.endOwn) {
				setMachine(home);
				snowJoined.clear();
				snowRestart();
				netBorrowSaid = true;
				if ((conf.macId != home) || xm_borrowed())
					statusBar->showMessage(QString(" Your machine %0 is missing. The host's settings stay until you pick another machine ")
						.arg(QString::fromStdString(home)), 10000);
			}
		}
	}
	if (!netBorrowSaid && (!np_sync_on())) {
		netBorrowSaid = true;
		if (xm_borrowed()) statusBar->showMessage(" The host's machine settings stay until you pick another machine ", 10000);
	}
	// a wrong password ends a join with nothing else to show for it: said plainly, once
	if ((st.state == NP_ENDED) && (st.why == NP_WHY_PASSWORD) && (netPassWarned != st.attempt)) {
		netPassWarned = st.attempt;
		QMessageBox* box = new QMessageBox(QMessageBox::Warning, "Netplay",
			"Wrong password.\nThe host set a different one.", QMessageBox::Ok, this);
		box->setAttribute(Qt::WA_DeleteOnClose);
		box->setWindowModality(Qt::NonModal);
		box->show();
	}
	// the light
	const bool on = (st.role != NP_ROLE_OFF);
	if (!on) netResyncSeen = 0;
	if (sbNetBox) {
		sbNetBox->setVisible(on);
		if (on) {
			int up = 0, relay = 0, ping = -1, loss = -1;
			uint64_t resent = 0;
			QStringList tip;
			tip << ((st.role == NP_ROLE_HOST) ? QString("Hosting %0").arg(QString::fromStdString(st.sessionName)) : QString("Netplay"));
			tip << QString("Server: %0").arg(QUrl(QString::fromStdString(st.server)).host());
			// who does not play says so: navigators and observers counted apart. Ids are the
			// host's links: a guest knows the host's row by them, not the other guests'
			const std::vector<netPlayer> players = netPlayers();
			QMap<int, QString> roles;
			for (const netPlayer& w : players)
				roles.insert(w.id, net_drawing(w) ? " (drawing)" : (w.role == NPRO_NAV) ? " (navigator)" : (w.role == NPRO_OBSERVE) ? " (observer)" : "");
			for (const npPeerInfo& p : st.peers) {
				if (p.state == NP_PEER_UP) up++;
				if (p.path == NP_PATH_RELAY) relay++;
				if (p.ping > ping) ping = p.ping;
				if (p.loss > loss) loss = p.loss;
				resent += p.resent;
				const QString role = ((st.role == NP_ROLE_HOST) || (p.id == NP_HOST_ID)) ? roles.value(p.id) : QString();
				QString line = QString("%0: %1").arg(QString::fromStdString(p.name) + role, net_path(p));
				if ((p.state == NP_PEER_UP) && (p.path != NP_PATH_NONE)) line += (p.loss >= 0) ? QString(", loss %0%").arg(p.loss) : QString(", loss not known yet");
				tip << line;
			}
			// ping and loss: the worst link's; the field keeps its width (emw_bars.cpp)
			const QString figures = QString("%0 ms, loss %1").arg((ping > 999) ? QString(">999") : QString::number(qMax(0, ping)),
				(loss >= 0) ? QString("%0%").arg(loss) : QString("--"));
			QString text;
			if (st.role == NP_ROLE_HOST) {
				text = up ? figures : QString("open");
			} else {
				text = (st.state == NP_UP && ping >= 0) ? figures : QString("...");
			}
			if (up) tip << QString("Sent again: %0 packets").arg((qulonglong)resent);
			// the session: its delay by the ping, the frames run again a second, the resyncs
			const npSyncStatus ss = np_sync_status();
			const qint64 now = QDateTime::currentMSecsSinceEpoch();
			if (ss.state == NPS_OFF) {
				netReplayAt = 0;
				if ((st.role == NP_ROLE_GUEST) && (st.state == NP_UP)) {
					text = "...";
					tip << "Getting the host's machine";
				}
			} else {
				if (netReplayAt && (now > netReplayAt))
					netReplayRate = int((ss.replayed - netReplaySeen) * 1000 / (now - netReplayAt));
				if (!netReplayAt || (now - netReplayAt >= 1000)) {
					netReplaySeen = ss.replayed;
					netReplayAt = now;
				}
				text += QString(", D%0").arg(ss.delay);
				// the waits for the others' presses, the last minute's: each one a stutter. The count
				// as it changed; the one a minute back the base
				if (netStallLog.isEmpty() || (netStallLog.last().second != ss.starved)) netStallLog.push_back({now, ss.starved});
				while ((netStallLog.size() > 1) && (now - netStallLog.at(1).first >= 60000)) netStallLog.removeFirst();
				tip << QString("Delay: %0 frames").arg(ss.delay)
					<< QString("Replayed: %0 frames a second").arg(netReplayRate)
					<< QString("Waits for the others: %0 in the last minute").arg(ss.starved - netStallLog.front().second)
					<< QString("Resyncs: %0").arg(ss.resyncs);
				// a build of another core in the session: a resync may be its doing
				bool other = false;
				for (const netPlayer& w : players) {
					if (w.build.core.empty() || (w.build.core == xb_core())) continue;
					tip << QString("Another build, Xpeccy+ %0").arg(net_words(w.build));
					other = true;
				}
				if (other && (ss.resyncs > netResyncSeen))
					setMessage(" Back in sync. The same build on all sides plays smoother ", 4.0);
				netResyncSeen = ss.resyncs;
			}
			sbNetText = text;
			sbNet->setText(sbNetBrief ? text.section(',', 0, 0) : text);
			sbNetIcon->setPixmap(sbPix[!up ? SB_NET_IDLE : relay ? SB_NET_RELAY : SB_NET_DIRECT]);
			sbNetBox->setToolTip(net_tip(tip));
		}
	}
	// a host is asked about each guest knocking, once
	QSet<QString> waiting;
	for (const npRequestInfo& q : st.requests) {
		const QString join = QString::fromStdString(q.join);
		waiting.insert(join);
		if (netAsks.contains(join)) continue;
		// the password was checked before the question: Without asking lets it in now
		if ((netTest == NP_ROLE_HOST) || conf.netplay.admitAll) {
			netAsks.insert(join, nullptr);
			np_answer(q.join, true);
			continue;
		}
		QDialog* box = net_ask_window(this, QString::fromStdString(q.name), QString::fromStdString(q.app), [join](bool yes) {
			np_answer(join.toStdString(), yes);
		});
		netAsks.insert(join, box);
		box->show();
	}
	// gone by themselves (the guest gave up, the session ended): their questions go too
	for (auto it = netAsks.begin(); it != netAsks.end();) {
		if (waiting.contains(it.key())) {
			++it;
			continue;
		}
		if (it.value()) {
			it.value()->disconnect();		// no answer to a question that is gone
			it.value()->close();
		}
		it = netAsks.erase(it);
	}
}

// Tests: the host announces "test" and lets everyone in; a guest joins the first session
// the server lists, as soon as there is one
void MainWin::netTestStart(int role, const QString& server) {
	netTest = role;
	netTestServer = server;
	if (role == NP_ROLE_HOST) {
		npHostConf c;
		c.server = server.toStdString();
		c.session = "test";
		c.name = "host";
		c.machine = conf.macId;
		c.app = net_app();
		np_host(c);
		return;
	}
	np_list(server.toStdString(), [this](bool ok, const std::vector<npSessionInfo>& list, const std::string&) {
		std::string id = (ok && !list.empty()) ? list.front().id : std::string();
		QMetaObject::invokeMethod(this, [this, id]() {
			if (id.empty()) {
				QTimer::singleShot(500, this, [this]() {netTestStart(NP_ROLE_GUEST, netTestServer);});
				return;
			}
			npJoinConf c;
			c.server = netTestServer.toStdString();
			c.session = id;
			c.name = conf.netplay.name.empty() ? std::string("guest") : conf.netplay.name;
			c.app = net_app();
			np_join(c);
		}, Qt::QueuedConnection);
	});
}

// Tests (--np-events): the host does what a person at it would, at random, every ms ms
// or so while a guest plays - a reset, a poke, the CPU's clock, a pause, the Debugger in
// and out, the tape's Play or Stop, a hard reset, the cheats picked for the tape, a file of
// open (started: its machine, autostart). Each is a STATE to everyone, or a hold and then one
void MainWin::netTestEvents(int ms, unsigned seed, const QString& open) {
	static QStringList files;
	files = open.split(';', Qt::SkipEmptyParts);
	if (!files.isEmpty()) media_autorun_headless(1);	// nothing asked: a machine the file names is taken
	static unsigned r = 1;
	r = seed ? seed : 1;
	static int every = 1000;
	every = qMax(100, ms);
	// every sixth event switches machines, between the session's first one and a partner
	static std::string first;
	first = conf.macId;
	static int count = 0;
	count = 0;
	static std::function<void()> next;
	next = [this]() {
		r = r * 1103515245u + 12345u;
		int wait = every / 2 + (int)((r >> 8) % (unsigned)every);
		QTimer::singleShot(wait, this, [this]() {
			if (netSyncGuests.isEmpty() || conf.emu.pause) {
				next();
				return;
			}
			r = r * 1103515245u + 12345u;
			int kind = (++count % 6) ? (int)((r >> 16) % 16) : -1;
			const char* what = "";
			if (kind < 0) {
				what = "machine";
				const std::string partner = (first == "zx48") ? "zx128" : "zx48";
				setMachine((conf.macId == first) ? partner : first);
			} else if (kind == 0) {
				what = "reset";
				resetMachine(RES_DEFAULT);
			} else if (kind <= 3) {
				what = "poke";
				emu_lock();
				cheats_hand_poke(conf.zx, 0x5800 + (int)((r >> 4) % 768), (int)(r >> 24) & 0xff);
				emu_unlock();
			} else if (kind <= 5) {
				what = "clock";
				np_change(-1, []() {xspeed_set(xspeed_get() ? XSPD_NORMAL : XSPD_NORMAL + 1);});
			} else if (kind <= 7) {
				what = "pause";
				pause(true, PR_PAUSE);
				QTimer::singleShot(150 + (int)((r >> 3) % 400), this, [this]() {pause(false, PR_PAUSE);});
			} else if (kind <= 9) {
				what = "debugger";
				pause(true, PR_DEBUG);
				emu_lock();
				conf.zx->flgDBG = 1;
				emu_unlock();
				QTimer::singleShot(150 + (int)((r >> 3) % 400), this, [this]() {dbgReturn();});
			} else if (kind == 12) {
				what = "hard reset";
				hardReset();
			} else if (kind == 13) {
				what = "cheats pick";
				cheats_pick(QString::fromLocal8Bit(conf.zx->tape->path ? conf.zx->tape->path : ""));
			} else if ((kind >= 14) && !files.isEmpty()) {
				const QString f = files[(r >> 4) % files.size()];
				what = "file";
				xlog(XLG_INPUT, XLL_INFO, "netplay test: the host opens %s", f.toLocal8Bit().constData());
				openMedia(f, FG_ALL, 0, AR_RUN, false, false, QString());
			} else {
				what = "tape";
				tapStateChanged(TW_STATE, conf.zx->tape->on ? TWS_STOP : TWS_PLAY);
			}
			xlog(XLG_INPUT, XLL_INFO, "netplay test: the host's %s", what);
			next();
		});
	};
	next();
}

// Tests (--np-roles): every ms ms or so the host makes a guest that plays an observer, or
// one that observes a player
void MainWin::netTestRoles(int ms, unsigned seed) {
	static unsigned r = 1;
	r = (seed ? seed : 1) ^ 0x5bd1e995u;
	static int every = 1000;
	every = qMax(200, ms);
	static std::function<void()> next;
	next = [this]() {
		r = r * 1103515245u + 12345u;
		int wait = every / 2 + (int)((r >> 8) % (unsigned)every);
		QTimer::singleShot(wait, this, [this]() {
			if (!netSyncGuests.isEmpty() && !conf.emu.pause) {
				r = r * 1103515245u + 12345u;
				const QList<int> ids = netSyncGuests.keys();
				const int peer = ids[(int)((r >> 16) % (unsigned)ids.size())];
				const bool plays = netSyncGuests.value(peer) > 0;
				netSetRole(peer, plays ? NPRO_OBSERVE : NPRO_PLAY);
				xlog(XLG_INPUT, XLL_INFO, "netplay test: peer %i %s", peer, plays ? "observes" : "plays");
			}
			next();
		});
	};
	next();
}

// Tests (--np-hostile): a guest, once it is in at that frame end, does what no guest of ours
// does - greets again, points past the frame, sends records far ahead. The host lets it in once,
// keeps the point in the frame, and lets it go
void MainWin::netTestHostile(int frame) {
	QTimer* t = new QTimer(this);
	connect(t, &QTimer::timeout, this, [this, t, frame]() {
		const npSyncStatus ss = np_sync_status();
		if (!np_sync_guest() || (ss.state == NPS_CATCHING) || (ss.frame < frame)) return;
		t->stop();
		t->deleteLater();
		xlog(XLG_INPUT, XLL_INFO, "netplay test: a hostile guest at frame %i", np_sync_status().frame);
		netSendHello();
		npwPut o;
		o.u8(NPW_POINT);
		o.u8(0);
		o.u8(NPP_ON);
		o.u8(1);
		o.u16(0xffff);
		o.u16(0xffff);
		np_send(NP_HOST_ID, NPW_CHAN, o.b.data(), o.b.size(), true);
		np_sync_test_far(80);
	});
	t->start(20);
}

// Tests (--np-open): the host opens a file as a person would, once the session stands at
// that frame end with a guest in
void MainWin::netTestOpen(int frame, const QString& path) {
	QTimer* t = new QTimer(this);
	connect(t, &QTimer::timeout, this, [this, t, frame, path]() {
		if (netSyncGuests.isEmpty() || (np_sync_status().frame < frame)) return;
		t->stop();
		t->deleteLater();
		xlog(XLG_INPUT, XLL_INFO, "netplay test: the host opens %s", path.toLocal8Bit().constData());
		openMedia(path, FG_ALL, 0, AR_RUN);		// started, no question
	});
	t->start(50);
}

// the menu as the session stands: how to start one, or who is in and how to leave
// the session's players by slot: the host 0, its guest 1 (two play for now)
std::vector<netPlayer> MainWin::netPlayers() {
	std::vector<netPlayer> out;
	const npStatus st = np_status();
	netPlayer p;
	if (st.role == NP_ROLE_HOST) {
		p.id = NP_HOST_ID;
		p.slot = (netHostRole == NPRO_PLAY) ? 0 : -1;	// its slot's, with its hands
		p.role = netHostRole;
		p.color = netColors.value(NP_HOST_ID, 0);
		p.name = QString::fromStdString(net_name()) + " (host)";
		p.me = true;
		p.build = net_own_build();
		out.push_back(p);
		for (const npPeerInfo& i : st.peers) {
			if (!netSyncGuests.contains(i.id)) continue;
			p.peer = i.id;
			p.id = i.id;
			p.color = netColors.value(i.id, 0);
			p.slot = netSyncGuests.value(i.id);
			// a player drawing keeps its slot: a navigator with one
			p.role = netNavigators.contains(i.id) ? NPRO_NAV : (p.slot >= 0) ? NPRO_PLAY : NPRO_OBSERVE;
			p.name = QString::fromStdString(i.name);
			p.me = false;
			p.ping = i.ping;
			p.loss = i.loss;
			p.build = netPeerBuild.value(i.id);
			out.push_back(p);
		}
	} else if (st.role == NP_ROLE_GUEST) {
		// a guest's one link is the host's: its ping on the host's row
		const npPeerInfo* host = st.peers.empty() ? nullptr : &st.peers.front();
		if (!netRoster.empty()) {
			out = netRoster;
			for (netPlayer& r : out)
				if (host && (r.id == NP_HOST_ID)) {
					r.ping = host->ping;
					r.loss = host->loss;
				}
			return out;
		}
		if (host) {		// before the host's list: the host and this side
			p.slot = 0;
			p.name = QString::fromStdString(host->name) + " (host)";
			p.ping = host->ping;
			p.loss = host->loss;
			out.push_back(p);
			p.ping = p.loss = -1;
		}
		p.slot = np_sync_status().slot;
		p.role = (p.slot >= 0) ? NPRO_PLAY : NPRO_OBSERVE;
		p.name = QString::fromStdString(net_name());
		p.me = true;
		out.push_back(p);
	}
	return out;
}

// host: who is in the session to every guest, when it changed, each told its own row
void MainWin::netSendRoster() {
	if (np_status().role != NP_ROLE_HOST) return;
	const std::vector<netPlayer> list = netPlayers();
	npwPut body;
	body.u8(conf.netplay.guestPause);
	for (const netPlayer& p : list) {
		body.u8(p.id);
		body.u8((p.slot < 0) ? 255 : p.slot);
		body.u8(p.role);
		body.u8(p.color);
		body.str(p.name.toStdString());
		net_build_put(body, p.build);
	}
	const QByteArray now((const char*)body.b.data(), (int)body.b.size());
	if (now == netRosterSent) return;
	netRosterSent = now;
	for (size_t i = 0; i < list.size(); i++) {
		if (list[i].peer < 0) continue;
		npwPut o;
		o.u8(NPW_ROSTER);
		o.u8((unsigned)list.size());
		o.u8((unsigned)i);
		o.b.insert(o.b.end(), body.b.begin(), body.b.end());
		np_send(list[i].peer, NPW_CHAN, o.b.data(), o.b.size(), true);
	}
}

// host: a guest plays (a free slot), points or observes; the slot goes at a frame end
void MainWin::netSetRole(int peer, int role) {
	if (peer < 0) {
		netSetHostRole(role);
		return;
	}
	auto it = netSyncGuests.find(peer);
	if (it == netSyncGuests.end()) return;
	if (role == NPRO_PLAY) {
		if (it.value() > 0) {
			// a player drawing: back to playing, its slot as it was
			if (netNavigators.contains(peer)) {
				netPtrGone(peer);
				netNavigators.remove(peer);
				netSendRoster();
			}
			return;
		}
		const int slot = net_free_slot(netSyncGuests);
		if (!slot) {
			setMessage(" Netplay: no slot is free ");
			netRosterSent.clear();		// the window's choice goes back
			netSendRoster();
			return;
		}
		it.value() = slot;
		if (netNavigators.contains(peer)) netPtrGone(peer);	// a player draws nothing
		netNavigators.remove(peer);
		np_sync_role(peer, slot);
	} else {
		if (it.value() > 0) {
			it.value() = -1;
			np_sync_role(peer, -1);
		}
		if ((role == NPRO_OBSERVE) && netNavigators.contains(peer)) netPtrGone(peer);	// nor does an observer
		if (role == NPRO_NAV) netNavigators.insert(peer);
		else netNavigators.remove(peer);
	}
	netSendRoster();
}

// host: its own role. Its machine leads as ever and slot 0 stays its: a navigator or an
// observer only takes its hands off it
void MainWin::netSetHostRole(int role) {
	if ((np_status().role != NP_ROLE_HOST) || (!np_sync_on()) || (role == netHostRole)) return;
	if (netHostRole == NPRO_NAV) netPtrGone(NP_HOST_ID);
	netHostRole = role;
	np_sync_hands(role == NPRO_PLAY);
	if (grabMice && !np_sync_mouse_mine()) mouseGrabOff();
	netSendRoster();
}

// host: another colour for a participant's pointer and marks; one who had it takes the old one
void MainWin::netSetColor(int id, int color) {
	if ((np_status().role != NP_ROLE_HOST) || !netColors.contains(id)) return;
	const int was = netColors.value(id);
	for (auto it = netColors.begin(); it != netColors.end(); ++it)
		if (it.value() == color) it.value() = was;
	netColors[id] = color;
	netSendRoster();
}

// host: every guest to observe, the slots back, the host's own in its hands
void MainWin::netAllObserve() {
	if ((np_status().role != NP_ROLE_HOST) || (!np_sync_on())) return;
	for (int peer : netSyncGuests.keys())
		netSetRole(peer, NPRO_OBSERVE);
	netSetHostRole(NPRO_PLAY);
	setMessage(" Netplay: everyone observes ");
}

// A Netplay command, from its menu item or its key; one that cannot be done now says why
void MainWin::netCommand(int id) {
	const npStatus st = np_status();
	const bool off = (st.role == NP_ROLE_OFF);
	// the host's commands: why not, on any other side; empty on the host
	const QString notHost = off ? "no session" : (st.role == NP_ROLE_HOST) ? "" : "only for the host";
	QString why;
	switch (id) {
		case XCUT_NP_HOST:
			if (!off) {
				why = "in a session already";
			} else {
				net_host_dialog(this);
			}
			break;
		case XCUT_NP_JOIN:
			if (!off) {
				why = "in a session already";
			} else {
				net_join_window(this);
			}
			break;
		case XCUT_NP_PLAYERS:
			if (!np_sync_on()) {
				why = off ? "no session" : "no game yet";
			} else {
				net_players_window(this, [this]() {return netPlayers();}, [this](int peer, int role) {netSetRole(peer, role);},
					[this](int pid, int color) {netSetColor(pid, color);});
			}
			break;
		case XCUT_NP_DRAW:
			if (!np_sync_on()) {
				why = off ? "no session" : "no game yet";
			} else {
				netDrawToggle();
			}
			break;
		case XCUT_NP_LEAVE:
			if (off) {
				why = "no session";
			} else {
				np_leave();
			}
			break;
		case XCUT_NP_OPEN:
			if (!notHost.isEmpty()) {
				why = notHost;
			} else {
				np_set_open(!st.open);
				setMessage(st.open ? " Netplay: no new guests " : " Netplay: guests welcome ");
			}
			break;
		case XCUT_NP_UNASKED:
			if (!notHost.isEmpty()) {
				why = notHost;
			} else {
				conf.netplay.admitAll = conf.netplay.admitAll ? 0 : 1;
				saveConfig();
				setMessage(conf.netplay.admitAll ? " Netplay: guests let in without asking " : " Netplay: guests asked first ");
			}
			break;
		case XCUT_NP_OBSERVE_ALL:
			if (!notHost.isEmpty()) {
				why = notHost;
			} else if (!np_sync_on()) {
				why = "no game yet";
			} else {
				netAllObserve();
			}
			break;
	}
	if (!why.isEmpty()) setMessage(" Netplay: " + why + " ");
}

// the light's menu: the Netplay menu's
void MainWin::netContextMenu(const QPoint& at) {
	QMenu mnu(this);
	fillNetMenu(&mnu);
	mnu.exec(at);
}

void MainWin::fillNetMenu(QMenu* mnu) {
	mnu->clear();
	const npStatus st = np_status();
	auto item = [this, mnu](const QString& name, int id) {
		return mnu->addAction(menuKeyText(name, id), this, [this, id]() {netCommand(id);});
	};
	if (st.role == NP_ROLE_OFF) {
		item("Host...", XCUT_NP_HOST);
		item("Join...", XCUT_NP_JOIN);
		return;
	}
	QString head;
	if (st.role == NP_ROLE_HOST) {
		head = (st.state == NP_STARTING) ? QString("Announcing...") : QString("Hosting %0").arg(net_menu_text(st.sessionName));
	} else {
		head = (st.state == NP_UP) ? QString("Linked") : QString("Joining...");
	}
	mnu->addAction(head)->setEnabled(false);
	for (const npPeerInfo& p : st.peers) {
		const QString name = QString::fromStdString(p.name);
		const QString line = QString("%0 - %1").arg(net_menu_text(p.name), net_path(p));
		if (st.role == NP_ROLE_HOST) {
			// a guest can be let go
			const int id = p.id;
			mnu->addAction(line, this, [this, id, name]() {net_kick(this, id, name);});
		} else {
			mnu->addAction(line)->setEnabled(false);
		}
	}
	mnu->addSeparator();
	if (np_sync_on()) {
		item("Players...", XCUT_NP_PLAYERS);
		QAction* draw = item("Draw", XCUT_NP_DRAW);
		draw->setCheckable(true);
		draw->setChecked(netDrawMine());
	}
	if (st.role == NP_ROLE_HOST) {
		QAction* open = item("Take New Guests", XCUT_NP_OPEN);
		open->setCheckable(true);
		open->setChecked(st.open);
		QAction* unasked = item("Let In Without Asking", XCUT_NP_UNASKED);
		unasked->setCheckable(true);
		unasked->setChecked(conf.netplay.admitAll);
		QMenu* gp = mnu->addMenu(QIcon(":/images/time-pause-16.png"), "Guests' Pause");
		QActionGroup* grp = new QActionGroup(gp);
		for (int r : {NPGP_ALL, NPGP_ASK, NPGP_OFF}) {
			QAction* a = gp->addAction(net_guest_pause_name(r), this, [this, r]() {netSetGuestPause(r);});
			a->setCheckable(true);
			a->setChecked(conf.netplay.guestPause == r);
			grp->addAction(a);
		}
	}
	item("Leave", XCUT_NP_LEAVE);
}
