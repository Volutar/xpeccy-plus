// Netplay when a link goes (PR_NETLOST, a guest's bar, the host's wait) and a player drawing (NPW_PEN)

#include "emulwin.h"
#include "filer.h"
#include "xcore/netplay.h"
#include "xcore/npsync.h"
#include "xcore/npwire.h"
#include "xcore/vscalers.h"

#include <QFrame>
#include <QHBoxLayout>
#include <QLabel>
#include <QPushButton>
#include <QVBoxLayout>

#include <limits>

#define NET_WAIT_ENDLESS	0xffff	// WAIT's seconds: no limit, the host goes on when it will
#define NET_GET_S	20	// a guest linked with no machine from the host this long is told so
#define NET_QUIET_MS	2000	// a link of a guest's name this quiet as it is let in: the old one, given up later
#define NET_DRAW_MS	2000	// a guest's pen the host's list has not shown this long: the host has none
#define NET_PLAYING_AGAIN	" Netplay: playing again "

struct netLost {
	QString name;
	QString why;
};

struct MainWin::netLostState {
	// a guest's session ended
	QFrame* bar = nullptr;			// why, and what to do
	bool barGet = false;			// the bar is the one of the host's machine awaited
	qint64 getSince = 0;			// linked, the host's machine awaited since (ms)
	unsigned rejoinFor = 0;			// the attempt Rejoin started, the bar following it
	unsigned linkedFor = 0;			// the attempt linked to the host, its end not said yet
	QString hostName;			// the host's link's name, for the bar
	// the wait: the host's own, or as the host says on a guest
	QSet<int> rejoined;			// host: links whose guest came back on another before they ended
	unsigned goneSeen = 0;			// host: the links ended taken so far (npStatus::goneSeq)
	bool waitHost = false;			// the wait is this host's own
	QList<netLost> waiting;
	qint64 waitUntil = 0;			// when the game goes on by itself (ms); NET_NEVER: it does not
	QFrame* waitBox = nullptr;
	QLabel* waitText = nullptr;
	QPushButton* waitGo = nullptr;
	QTimer waitTimer;
	// guest: the pen asked for (ms, 0 not drawing); the host's list has shown it
	qint64 drawAsked = 0;
	bool drawSeen = false;
};

void MainWin::netLostFree::operator()(netLostState* p) const {
	delete p;
}

MainWin::netLostState& MainWin::NL() {
	if (!netLostSt) netLostSt.reset(new netLostState);
	return *netLostSt;
}

static qint64 net_now() {
	return QDateTime::currentMSecsSinceEpoch();
}

static const qint64 NET_NEVER = std::numeric_limits<qint64>::max();

// a peer's words cut to a length, never inside a character
static QString net_cut(const std::string& s, size_t n) {
	if (s.size() <= n) return QString::fromStdString(s);
	while ((n > 0) && ((s[n] & 0xc0) == 0x80)) n--;
	return QString::fromStdString(s.substr(0, n));
}

// a frame over the picture; the keyboard stays the game's
QFrame* net_overlay(QWidget* parent, const char* name) {
	QFrame* f = new QFrame(parent);
	f->setObjectName(name);
	over_picture(f);
	f->setFrameShape(QFrame::StyledPanel);
	f->setAutoFillBackground(true);
	f->setFocusPolicy(Qt::NoFocus);
	return f;
}

QPushButton* net_button(const QString& text, const char* name, const char* icon) {
	QPushButton* b = icon ? new QPushButton(QIcon(icon), text) : new QPushButton(text);
	b->setObjectName(name);
	b->setFocusPolicy(Qt::NoFocus);
	return b;
}

// the frames over the picture where it stands now: the pause request's and the lost bar at
// its top, the wait in its middle
void MainWin::netOverlaysPlace() {
	int y = drawY + 8;
	for (QFrame* f : {netPauseBar, NL().bar}) {
		if (!f || !f->isVisible()) continue;
		f->adjustSize();
		f->move(qMax(0, drawX + (drawW - f->width()) / 2), y);
		f->raise();
		y += f->height() + 6;
	}
	QFrame* w = NL().waitBox;
	if (w && w->isVisible()) {
		w->adjustSize();
		w->move(qMax(0, drawX + (drawW - w->width()) / 2), qMax(y, drawY + (drawH - w->height()) / 2));
		w->raise();
	}
	raise_native(fsToolBox);	// the menu bar stays over them
	raise_native(fsBar);
}

void MainWin::netOverlaysChanged() {
	netOverlaysPlace();
	fsCompose(false);		// seen over a fullscreen picture only when that is composed
}

QList<QWidget*> MainWin::netOverlays() {
	QList<QWidget*> up;
	for (QWidget* w : std::initializer_list<QWidget*>{netPauseBar, NL().bar, NL().waitBox})
		if (w && w->isVisible()) up << w;
	return up;
}

// ------------------------------------------------------------ a guest's session ended

// text: rich, the peers' words escaped; each button closes the bar and does its part
void MainWin::netLostShow(const QString& text, const netButtons& buttons) {
	netLostHide();
	QFrame* bar = net_overlay(this, "npLostBar");
	NL().bar = bar;
	QHBoxLayout* lay = new QHBoxLayout(bar);
	lay->setContentsMargins(10, 6, 6, 6);
	QLabel* l = new QLabel(text);
	l->setObjectName("npLostText");
	l->setTextFormat(Qt::RichText);
	lay->addWidget(l);
	if (!buttons.isEmpty()) lay->addSpacing(8);
	int n = 0;
	for (const auto& b : buttons) {
		QPushButton* btn = net_button(b.first, (n++ == 0) ? "npLostFirst" : "npLostSecond",
			(b.first == "Continue") ? ":/images/play-green.png" : nullptr);		// as Start at the start
		lay->addWidget(btn);
		const std::function<void()> fn = b.second;
		connect(btn, &QPushButton::clicked, this, [this, fn]() {
			netLostHide();
			if (fn) fn();
		});
	}
	bar->show();
	netOverlaysChanged();
}

void MainWin::netLostHide() {
	netLostState& s = NL();
	s.barGet = false;
	if (!s.bar) return;
	s.bar->hide();
	s.bar->deleteLater();
	s.bar = nullptr;
	netOverlaysChanged();
}

// Rejoin when the last join can be asked again, and Continue
MainWin::netButtons MainWin::netRejoinButtons() {
	netButtons btn;
	if (np_join_last(nullptr)) btn.push_back({"Rejoin", [this]() {netJoinAgain();}});
	btn.push_back({"Continue", [this]() {pause(false, PR_NETLOST);}});
	return btn;
}

// a guest's game over by anything but its own Leave: the machine stops and the bar says why
void MainWin::netGuestEnded(const npStatus& st) {
	const QString& host = NL().hostName;
	const QString who = host.isEmpty() ? QString("the host") : host.toHtmlEscaped();
	const QString Who = host.isEmpty() ? QString("The host") : who;
	QString text;
	netButtons btn;
	if (st.endKind == NP_GONE_LOST) {
		text = (st.why == NP_WHY_SILENT) ? QString("<b>%0 is not responding.</b>").arg(Who)
			: QString("<b>Lost connection to %0.</b>").arg(who);
		btn = netRejoinButtons();
	} else {
		text = (st.endKind == NP_GONE_DROPPED) ? QString("<b>Dropped by %0.</b>").arg(who)
			: QString("<b>%0 left the game.</b>").arg(Who);
		btn.push_back({"Continue", [this]() {pause(false, PR_NETLOST);}});
	}
	xlog(XLG_NET, XLL_WARN, "netplay: the game ended here (%s), paused", st.why.c_str());
	pause(true, PR_NETLOST);
	netLostShow(text, btn);
}

// the session's end (emw_netplay.cpp), this file's part
void MainWin::netGuestOver(const npStatus& st, bool guest) {
	NL().drawAsked = 0;
	if (guest) {
		netWaitEnd();
		if (st.state == NP_ENDED) netGuestEnded(st);
	}
	NL().linkedFor = 0;		// said, or left by its own Leave
}

// a guest in a game again: a link lost before it is over
void MainWin::netStateTaken() {
	if (pause_has(PR_NETLOST)) pause(false, PR_NETLOST);
	netLostHide();
	NL().getSince = 0;
}

void MainWin::netMachineComing() {
	NL().getSince = 0;
}

// the last join asked for again, as it was: the bar says how it goes (netUpdate)
void MainWin::netJoinAgain() {
	npJoinConf c;
	if (!np_join_last(&c) || (np_status().role != NP_ROLE_OFF)) {
		// a join from the menu under way, or none to repeat: the choice stays
		netLostShow("<b>Could not rejoin.</b>", netRejoinButtons());
		return;
	}
	if (!saveChangedMedia(conf.zx, true, true)) {		// the host's media take the place of this side's own
		netLostShow("<b>Not rejoined.</b>", netRejoinButtons());
		return;
	}
	NL().rejoinFor = np_status().attempt + 1;
	np_join(c);
	netLostShow("<b>Rejoining...</b>", {{"Cancel", [this]() {
		NL().rejoinFor = 0;
		np_leave();
		netLostShow("<b>Could not rejoin.</b>", netRejoinButtons());
	}}});
}

// the window's second look (netUpdate): a join again as it goes, a guest linked with no machine
// from the host, a pen the host never showed
void MainWin::netLostTick(const npStatus& st) {
	netLostState& s = NL();
	if ((st.role == NP_ROLE_OFF) && s.waitUntil) netWaitEnd();		// the host left: no more waiting
	if ((st.role == NP_ROLE_GUEST) && !st.peers.empty()) s.hostName = QString::fromStdString(st.peers.front().name);
	// linked and over before the game began (the host's machine awaited): said all the same
	if ((st.role == NP_ROLE_GUEST) && (st.state == NP_UP)) s.linkedFor = st.attempt;
	if (s.linkedFor && (st.attempt == s.linkedFor) && (st.role == NP_ROLE_OFF)) {
		s.linkedFor = 0;
		if ((st.state == NP_ENDED) && (s.rejoinFor != st.attempt)) netGuestEnded(st);
	}
	if (s.rejoinFor && (st.attempt == s.rejoinFor)) {
		if (np_sync_on()) {
			s.rejoinFor = 0;		// the STATE took the bar and the pause
		} else if ((st.state == NP_ENDED) || (st.role == NP_ROLE_OFF)) {
			// ended with a why, or refused (the refusal's own window says why)
			s.rejoinFor = 0;
			const QString txt = st.why.empty() ? QString("<b>Could not rejoin.</b>")
				: QString("<b>Could not rejoin:</b> %0.").arg(QString::fromStdString(st.why).toHtmlEscaped());
			netLostShow(txt, netRejoinButtons());
		}
	}
	// hosting now: a lost link's pause and bar from before are not this session's
	if ((st.role == NP_ROLE_HOST) && !s.waitHost && pause_has(PR_NETLOST)) {
		pause(false, PR_NETLOST);
		netLostHide();
	}
	// linked, the host's machine awaited: said after a while, the host may be waiting itself
	if ((st.role == NP_ROLE_GUEST) && (st.state == NP_UP) && !np_sync_on() && !s.waitUntil) {
		const qint64 now = net_now();
		if (!s.getSince) {
			s.getSince = now;
		} else if ((now - s.getSince > NET_GET_S * 1000) && !s.bar) {
			s.getSince = now;		// Wait: said again as long again after
			xlog(XLG_NET, XLL_WARN, "netplay: no machine from the host in %i s", NET_GET_S);
			netLostShow("<b>Waiting for the host.</b>", {{"Wait", nullptr}, {"Leave", []() {np_leave();}}});
			s.barGet = true;
		}
	} else {
		s.getSince = 0;
		// over with no word (its own Leave, refused): the question goes too
		if (s.barGet && (st.role == NP_ROLE_OFF) && !s.rejoinFor) netLostHide();
	}
	netDrawRoster();
}

// ------------------------------------------------------------ the host waits for the lost

// host: links ended since the last look; the lost ones the setting waits for stop the game
void MainWin::netGoneIn(const npStatus& st) {
	netLostState& s = NL();
	if (st.goneSeq == s.goneSeen) return;
	const unsigned fresh = qMin<unsigned>(st.goneSeq - s.goneSeen, (unsigned)st.gone.size());
	s.goneSeen = st.goneSeq;
	if (st.role != NP_ROLE_HOST) return;
	bool more = false;
	for (size_t i = st.gone.size() - fresh; i < st.gone.size(); i++) {
		const npGoneInfo& g = st.gone[i];
		const bool back = s.rejoined.remove(g.id);		// in again on another link already
		if (back || (g.kind != NP_GONE_LOST) || !netSyncGuests.contains(g.id)) continue;
		const QString name = QString::fromStdString(g.name);
		const bool player = netSyncGuests.value(g.id) > 0;
		if ((conf.netplay.lostWait == NPLW_GO) || ((conf.netplay.lostWait == NPLW_PLAYERS) && !player)) continue;
		s.waiting.push_back({name, QString::fromStdString(g.why)});
		more = true;
	}
	if (!more) return;
	s.waitHost = true;
	xlog(XLG_NET, XLL_WARN, "netplay: the game waits for %i lost", (int)s.waiting.size());
	// a new one lost: the time again
	s.waitUntil = conf.netplay.lostWaitS ? net_now() + conf.netplay.lostWaitS * 1000LL : NET_NEVER;
	pause(true, PR_NETLOST);
	netWaitShow();
	netWaitSend();
}

// host: a guest let in (its HELLO); one the game waits for is crossed off by name, and with
// none left the game goes on
void MainWin::netWaitBack(int peer) {
	netLostState& s = NL();
	const QString name = net_peer_name(peer);
	// a link of its name gone quiet: its old one, to be given up later and not waited for
	for (const npPeerInfo& p : np_status().peers)
		if ((p.id != peer) && (QString::fromStdString(p.name) == name) && (p.state == NP_PEER_UP) && (p.quiet > NET_QUIET_MS))
			s.rejoined.insert(p.id);
	if (!s.waitHost) return;
	for (int i = 0; i < s.waiting.size(); i++) {
		if (s.waiting[i].name != name) continue;
		s.waiting.removeAt(i);
		break;
	}
	if (s.waiting.isEmpty()) {
		netWaitEnd();
		return;
	}
	netWaitShow();
	netWaitSend();
}

// host: the wait to the guests in the game; none: it is over
void MainWin::netWaitSend() {
	if (np_status().role != NP_ROLE_HOST) return;
	netLostState& s = NL();
	npwPut o;
	o.u8(NPW_WAIT);
	o.u16((s.waitUntil == NET_NEVER) ? NET_WAIT_ENDLESS : (unsigned)qBound(qint64(0), (s.waitUntil - net_now() + 999) / 1000, qint64(NET_WAIT_ENDLESS - 1)));
	o.u8(s.waiting.size());
	for (const netLost& l : s.waiting) {
		o.str(l.name.toStdString());
		o.str(l.why.toStdString());
	}
	for (int g : netSyncGuests.keys())
		np_send(g, NPW_CHAN, o.b.data(), o.b.size(), true);
}

// host: the game goes on (all back, or its Continue); guest: the host said so. The window goes
void MainWin::netWaitEnd() {
	netLostState& s = NL();
	const bool mine = s.waitHost;
	const bool was = s.waitUntil != 0;
	s.waiting.clear();
	s.waitUntil = 0;
	s.waitHost = false;
	s.waitTimer.stop();
	if (s.waitBox) s.waitBox->hide();
	netOverlaysChanged();
	if (!was || !mine) return;
	netWaitSend();
	xlog(XLG_NET, XLL_INFO, "netplay: the game goes on");
	pause(false, PR_NETLOST);
}

// guest: the host's wait, [seconds left 2, NET_WAIT_ENDLESS: no limit]{[name][why]}
void MainWin::netWaitIn(const uint8_t* data, size_t size) {
	netLostState& s = NL();
	npwGet g(data, size);
	const int secs = g.u16();
	const int n = g.u8();
	QList<netLost> list;
	for (int i = 0; i < n; i++) {
		netLost l;
		l.name = net_cut(g.str(), 64);
		l.why = net_cut(g.str(), 120);
		list.push_back(l);
	}
	if (g.bad) return;
	if (s.waitHost) return;		// a host's own wait is its own
	if (list.isEmpty()) {
		netWaitEnd();
		return;
	}
	s.waiting = list;
	s.waitUntil = (secs == NET_WAIT_ENDLESS) ? NET_NEVER : net_now() + secs * 1000LL;
	netWaitShow();
}

// "Waiting for players": who and why, the time to go; the host's Continue all along
void MainWin::netWaitShow() {
	netLostState& s = NL();
	if (s.waiting.isEmpty() || !s.waitUntil) {
		if (s.waitBox) s.waitBox->hide();
		s.waitTimer.stop();
		return;
	}
	if (s.waitHost && (net_now() >= s.waitUntil)) {
		netWaitEnd();		// the time is up: the game goes on without them
		return;
	}
	if (!s.waitBox) {
		s.waitBox = net_overlay(this, "npWaitBox");
		QVBoxLayout* lay = new QVBoxLayout(s.waitBox);
		lay->setContentsMargins(16, 10, 16, 10);
		QLabel* head = new QLabel("<b>Waiting for players</b>");
		head->setAlignment(Qt::AlignCenter);
		lay->addWidget(head);
		s.waitText = new QLabel;
		s.waitText->setObjectName("npWaitText");
		s.waitText->setTextFormat(Qt::RichText);
		s.waitText->setAlignment(Qt::AlignCenter);
		lay->addWidget(s.waitText);
		s.waitGo = net_button("Continue", "npWaitGo", ":/images/play-green.png");
		lay->addWidget(s.waitGo, 0, Qt::AlignCenter);
		connect(s.waitGo, &QPushButton::clicked, this, [this]() {netWaitEnd();});
		connect(&s.waitTimer, &QTimer::timeout, this, [this]() {netWaitShow();});
	}
	QStringList lines;
	for (const netLost& l : s.waiting)
		lines << QString("%0 - %1").arg(l.name.toHtmlEscaped(), l.why.isEmpty() ? QString(NP_WHY_LOST) : l.why.toHtmlEscaped());
	if (s.waitUntil != NET_NEVER) {		// no limit: until the host's Continue, no time to tell
		const qint64 left = qMax<qint64>(0, (s.waitUntil - net_now() + 999) / 1000);
		lines << "";
		lines << QString("Resuming in %0:%1").arg(left / 60).arg(left % 60, 2, 10, QChar('0'));
	}
	if (s.waitHost) lines << "&nbsp;";		// a line between it and the button
	s.waitText->setText(lines.join("<br>"));
	s.waitGo->setVisible(s.waitHost);
	s.waitBox->show();
	netOverlaysChanged();
	if (!s.waitTimer.isActive()) s.waitTimer.start(250);
}

// ------------------------------------------------------------ a player draws for a while

// this side draws with its slot kept: a host as a navigator (its slot always stays), a guest
// once the host's list says so
bool MainWin::netDrawMine() {
	if (!np_sync_on()) return false;
	if (!np_sync_guest()) return (np_status().role == NP_ROLE_HOST) && (netHostRole == NPRO_NAV);
	return netDrawingNow();
}

bool MainWin::netDrawingNow() {
	return NL().drawAsked != 0;
}

// guest: the pen asked for, or given back, at the host
void MainWin::netPenSend(bool on) {
	npwPut o;
	o.u8(NPW_PEN);
	o.u8(on ? 1 : 0);
	np_send(NP_HOST_ID, NPW_CHAN, o.b.data(), o.b.size(), true);
}

// guest: the hands back on the slot, the pen given up
void MainWin::netHandsBack(const char* msg) {
	NL().drawAsked = 0;
	np_sync_hands(1);
	if (msg) setMessage(msg);
}

// Draw: a player takes the pen and back; its keys, pads and mouse off the game meanwhile
void MainWin::netDrawToggle() {
	if (!np_sync_guest()) {
		if (netHostRole == NPRO_OBSERVE) {
			setMessage(" Netplay: only players can draw ");
			return;
		}
		const bool on = (netHostRole != NPRO_NAV);
		netSetHostRole(on ? NPRO_NAV : NPRO_PLAY);
		setMessage(on ? " Netplay: drawing, your controls are off " : NET_PLAYING_AGAIN);
		return;
	}
	netLostState& s = NL();
	if (s.drawAsked) {
		netHandsBack(NET_PLAYING_AGAIN);
		netPenSend(false);
		return;
	}
	const netPlayer* me = net_me(netRoster);
	if (me && net_drawing(*me)) {
		// the host shows a pen this side gave up (shown past its time): taken back
		netPenSend(false);
		setMessage(NET_PLAYING_AGAIN);
		return;
	}
	if (!me || (me->slot < 0) || (me->role != NPRO_PLAY)) {
		setMessage(" Netplay: only players can draw ");
		return;
	}
	s.drawAsked = net_now();
	s.drawSeen = false;
	np_sync_hands(0);		// what it holds goes up in its slot, at the next frame end
	if (grabMice) mouseGrabOff();
	netPenSend(true);
	setMessage(" Netplay: drawing, your controls are off ");
}

// guest: the host's list against the pen asked for - shown (it draws), taken back by the host,
// or never shown (a host before it): the hands back on
void MainWin::netDrawRoster() {
	netLostState& s = NL();
	if (!s.drawAsked) return;
	const netPlayer* me = net_me(netRoster);
	if (me && net_drawing(*me)) {
		s.drawSeen = true;
		return;
	}
	if (!s.drawSeen && (net_now() - s.drawAsked < NET_DRAW_MS)) return;
	if (!s.drawSeen) {
		// not shown in time: taken back, so one shown late does not stay
		netPenSend(false);
		netHandsBack(" Netplay: the host's Xpeccy+ does not let players draw ");
	} else {
		netHandsBack((me && (me->slot >= 0)) ? NET_PLAYING_AGAIN : nullptr);
	}
}

// host: a player's pen on or off; its slot stays, its pointer and marks shown meanwhile
void MainWin::netPenIn(int peer, int on) {
	if (netSyncGuests.value(peer, -1) <= 0) return;		// a player only: a navigator draws anyway
	if (!on == !netNavigators.contains(peer)) return;
	if (on) {
		netNavigators.insert(peer);
	} else {
		netPtrGone(peer);
		netNavigators.remove(peer);
	}
	xlog(XLG_NET, XLL_INFO, "netplay: peer %i %s", peer, on ? "draws" : "plays again");
	setMessage(QString(" %0 %1 ").arg(net_peer_name(peer), on ? "draws" : "plays again"), 3.0);
	netSendRoster();
}
