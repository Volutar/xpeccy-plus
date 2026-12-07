// Netplay when a link goes: the session's pause of its own (PR_NETLOST), a guest's bar
// saying why its session ended and what it can do, the host's "Waiting for players" for
// the guests lost; and a player drawing for a while, its slot kept (NPW_PEN)

#include "emulwin.h"
#include "xcore/netplay.h"
#include "xcore/npsync.h"
#include "xcore/npwire.h"
#include "xcore/vscalers.h"

#include <QFrame>
#include <QHBoxLayout>
#include <QLabel>
#include <QPushButton>
#include <QVBoxLayout>

#define NET_WAIT_S	30	// the game waits this long, then goes on without them
#define NET_GET_S	20	// a guest linked with no machine from the host this long is told so
#define NET_BACK_MS	12000	// a guest let in this soon before its old link is given up: back already
#define NET_DRAW_MS	2000	// a guest's pen the host's list has not shown this long: the host has none

static qint64 net_now() {
	return QDateTime::currentMSecsSinceEpoch();
}

// a guest's name as its link has it
static QString net_guest_name(int peer) {
	for (const npPeerInfo& p : np_status().peers)
		if (p.id == peer) return QString::fromStdString(p.name);
	return "A guest";
}

// a frame over the picture; the keyboard stays the game's
static QFrame* net_overlay(QWidget* parent, const char* name) {
	QFrame* f = new QFrame(parent);
	f->setObjectName(name);
	f->setFrameShape(QFrame::StyledPanel);
	f->setAutoFillBackground(true);
	f->setFocusPolicy(Qt::NoFocus);
	return f;
}

static QPushButton* net_button(const QString& text, const char* name) {
	QPushButton* b = new QPushButton(text);
	if (text == "Continue") b->setIcon(QIcon(":/images/play-green.png"));		// as Start at the start
	b->setObjectName(name);
	b->setFocusPolicy(Qt::NoFocus);
	return b;
}

// the frames over the picture where it stands now: the pause request's and the lost bar at
// its top, the wait in its middle
void MainWin::netOverlaysPlace() {
	int y = drawY + 8;
	for (QFrame* f : {netPauseBar, netLostBar}) {
		if (!f || !f->isVisible()) continue;
		f->adjustSize();
		f->move(qMax(0, drawX + (drawW - f->width()) / 2), y);
		f->raise();
		y += f->height() + 6;
	}
	if (netWaitBox && netWaitBox->isVisible()) {
		netWaitBox->adjustSize();
		netWaitBox->move(qMax(0, drawX + (drawW - netWaitBox->width()) / 2), qMax(y, drawY + (drawH - netWaitBox->height()) / 2));
		netWaitBox->raise();
	}
}

// ------------------------------------------------------------ a guest's session ended

// text: rich, the peers' words escaped; each button closes the bar and does its part
void MainWin::netLostShow(const QString& text, const QList<QPair<QString, std::function<void()>>>& buttons) {
	netLostHide();
	netLostBar = net_overlay(this, "npLostBar");
	QHBoxLayout* lay = new QHBoxLayout(netLostBar);
	lay->setContentsMargins(10, 6, 6, 6);
	QLabel* l = new QLabel(text);
	l->setObjectName("npLostText");
	l->setTextFormat(Qt::RichText);
	lay->addWidget(l);
	if (!buttons.isEmpty()) lay->addSpacing(8);
	int n = 0;
	for (const auto& b : buttons) {
		QPushButton* btn = net_button(b.first, (n++ == 0) ? "npLostFirst" : "npLostSecond");
		lay->addWidget(btn);
		const std::function<void()> fn = b.second;
		connect(btn, &QPushButton::clicked, this, [this, fn]() {
			netLostHide();
			if (fn) fn();
		});
	}
	netLostBar->show();
	netOverlaysPlace();
}

void MainWin::netLostHide() {
	if (!netLostBar) return;
	netLostBar->hide();
	netLostBar->deleteLater();
	netLostBar = nullptr;
	netOverlaysPlace();
}

// a guest's game over by anything but its own Leave: the machine stops and the bar says why;
// host: the host's name as the list had it
void MainWin::netGuestEnded(const npStatus& st, const QString& host) {
	const QString who = host.isEmpty() ? QString("the host") : host.toHtmlEscaped();
	QString text;
	bool again = false;
	const QString Who = host.isEmpty() ? QString("The host") : who;
	if (st.endKind == NP_GONE_LOST) {
		text = (st.why == NP_WHY_SILENT) ? QString("<b>%0 is not responding.</b>").arg(Who)
			: QString("<b>Lost connection to %0.</b>").arg(who);
		again = np_join_last(nullptr);
	} else if (st.endKind == NP_GONE_DROPPED) {
		text = QString("<b>Dropped by %0.</b>").arg(who);
	} else {
		text = QString("<b>%0 left the game.</b>").arg(Who);
	}
	xlog(XLG_NET, XLL_WARN, "netplay: the game ended here (%s), paused", st.why.c_str());
	pause(true, PR_NETLOST);
	QList<QPair<QString, std::function<void()>>> btn;
	if (again) btn.push_back({"Rejoin", [this]() {netJoinAgain();}});
	btn.push_back({"Continue", [this]() {pause(false, PR_NETLOST);}});
	netLostShow(text, btn);
}

// not joined again (cancelled, or refused): the choice as it was
static QList<QPair<QString, std::function<void()>>> net_again_buttons(MainWin* w, std::function<void()> again) {
	QList<QPair<QString, std::function<void()>>> btn;
	btn.push_back({"Rejoin", again});
	btn.push_back({"Continue", [w]() {w->pause(false, PR_NETLOST);}});
	return btn;
}

// the last join asked for again, as it was: the bar says how it goes (netUpdate)
void MainWin::netJoinAgain() {
	npJoinConf c;
	if (!np_join_last(&c) || (np_status().role != NP_ROLE_OFF)) return;
	netRejoinFor = np_status().attempt + 1;
	np_join(c);
	netLostShow("<b>Rejoining...</b>", {{"Cancel", [this]() {
		netRejoinFor = 0;
		np_leave();
		netLostShow("<b>Could not rejoin.</b>", net_again_buttons(this, [this]() {netJoinAgain();}));
	}}});
}

// the window's second look (netUpdate): a join again as it goes, a guest linked with no machine
// from the host, a pen the host never showed
void MainWin::netLostTick(const npStatus& st) {
	// linked and over before the game began (the host's machine awaited): said all the same
	if ((st.role == NP_ROLE_GUEST) && (st.state == NP_UP)) netLinkedFor = st.attempt;
	if (netLinkedFor && (st.attempt == netLinkedFor) && (st.role == NP_ROLE_OFF)) {
		netLinkedFor = 0;
		if ((st.state == NP_ENDED) && (netRejoinFor != st.attempt)) netGuestEnded(st, QString());
	}
	if (netRejoinFor && (st.attempt == netRejoinFor)) {
		if (np_sync_on()) {
			netRejoinFor = 0;		// the STATE took the bar and the pause
		} else if ((st.state == NP_ENDED) || (st.role == NP_ROLE_OFF)) {
			// ended with a why, or refused (the refusal's own window says why)
			netRejoinFor = 0;
			const QString txt = st.why.empty() ? QString("<b>Could not rejoin.</b>")
				: QString("<b>Could not rejoin:</b> %0.").arg(QString::fromStdString(st.why).toHtmlEscaped());
			netLostShow(txt, net_again_buttons(this, [this]() {netJoinAgain();}));
		}
	}
	// hosting now: a lost link's pause and bar from before are not this session's
	if ((st.role == NP_ROLE_HOST) && !netWaitHost && pause_has(PR_NETLOST)) {
		pause(false, PR_NETLOST);
		netLostHide();
	}
	// linked, the host's machine awaited: said after a while, the host may be waiting itself
	if ((st.role == NP_ROLE_GUEST) && (st.state == NP_UP) && !np_sync_on() && !netWaitUntil) {
		const qint64 now = net_now();
		if (!netGetSince) {
			netGetSince = now;
		} else if ((now - netGetSince > NET_GET_S * 1000) && !netLostBar) {
			netGetSince = now;		// Wait: said again as long again after
			xlog(XLG_NET, XLL_WARN, "netplay: no machine from the host in %i s", NET_GET_S);
			netLostShow("<b>The host is not responding.</b>",
				{{"Wait", nullptr}, {"Leave", []() {np_leave();}}});
		}
	} else {
		netGetSince = 0;
	}
	netDrawRoster();
}

// ------------------------------------------------------------ the host waits for the lost

// host: links ended since the last look; the lost ones the setting waits for stop the game
void MainWin::netGoneIn(const npStatus& st) {
	if (st.goneSeq == netGoneSeen) return;
	const unsigned fresh = qMin<unsigned>(st.goneSeq - netGoneSeen, (unsigned)st.gone.size());
	netGoneSeen = st.goneSeq;
	if (st.role != NP_ROLE_HOST) return;
	bool more = false;
	for (size_t i = st.gone.size() - fresh; i < st.gone.size(); i++) {
		const npGoneInfo& g = st.gone[i];
		if ((g.kind != NP_GONE_LOST) || !netSyncGuests.contains(g.id)) continue;
		// joined again before its old link was given up (10 s of silence at most): not waited for
		const QString name = QString::fromStdString(g.name);
		if (netLetIn.contains(name) && (net_now() - netLetIn.value(name) < NET_BACK_MS)) continue;
		const bool player = netSyncGuests.value(g.id) > 0;
		if ((conf.netplay.lostWait == NPLW_GO) || ((conf.netplay.lostWait == NPLW_PLAYERS) && !player)) continue;
		netWaiting.push_back({g.id, QString::fromStdString(g.name), QString::fromStdString(g.why)});
		more = true;
	}
	if (!more) return;
	netWaitHost = true;
	xlog(XLG_NET, XLL_WARN, "netplay: the game waits for %i lost", (int)netWaiting.size());
	netWaitUntil = net_now() + NET_WAIT_S * 1000;		// a new one lost: the time again
	pause(true, PR_NETLOST);
	netWaitShow();
	netWaitSend();
}

// host: one lost let in again (its HELLO), by name: crossed off; none left, the game goes on
void MainWin::netWaitBack(int peer) {
	netLetIn[net_guest_name(peer)] = net_now();
	if (!netWaitHost) return;
	if (netWaiting.isEmpty()) {
		if (netWaitUntil) netWaitSend(peer);
		return;
	}
	const QString name = net_guest_name(peer);
	for (int i = 0; i < netWaiting.size(); i++) {
		if (netWaiting[i].name != name) continue;
		netWaiting.removeAt(i);
		break;
	}
	if (netWaiting.isEmpty()) {
		netWaitEnd();
		return;
	}
	netWaitShow();
	netWaitSend();
}

// host: the wait to the guests in the game (or to one let in meanwhile); none: it is over
void MainWin::netWaitSend(int peer) {
	if (np_status().role != NP_ROLE_HOST) return;
	npwPut o;
	o.u8(NPW_WAIT);
	o.u8((unsigned)qBound(qint64(0), (netWaitUntil - net_now() + 999) / 1000, qint64(255)));
	o.u8(netWaiting.size());
	for (const netLost& l : netWaiting) {
		o.str(l.name.toStdString());
		o.str(l.why.toStdString());
	}
	if (peer >= 0) {
		np_send(peer, NPW_CHAN, o.b.data(), o.b.size(), true);
		return;
	}
	for (int g : netSyncGuests.keys()) {
		bool gone = false;
		for (const netLost& l : netWaiting) gone |= (l.peer == g);
		if (!gone) np_send(g, NPW_CHAN, o.b.data(), o.b.size(), true);
	}
}

// host: the game goes on (all back, or its Go On); guest: the host said so. The window goes
void MainWin::netWaitEnd() {
	const bool mine = netWaitHost;
	const bool was = netWaitUntil != 0;
	netWaiting.clear();
	netWaitUntil = 0;
	netWaitHost = false;
	netWaitTimer.stop();
	if (netWaitBox) netWaitBox->hide();
	netOverlaysPlace();
	if (!was || !mine) return;
	netWaitSend();
	xlog(XLG_NET, XLL_INFO, "netplay: the game goes on");
	pause(false, PR_NETLOST);
}

// guest: the host's wait, [seconds left]{[name][why]}
void MainWin::netWaitIn(const uint8_t* data, size_t size) {
	npwGet g(data, size);
	const int secs = g.u8();
	const int n = g.u8();
	QList<netLost> list;
	for (int i = 0; i < n; i++) {
		netLost l;
		l.peer = -1;
		l.name = QString::fromStdString(g.str().substr(0, 64));
		l.why = QString::fromStdString(g.str().substr(0, 120));
		list.push_back(l);
	}
	if (g.bad) return;
	if (netWaitHost) return;		// a host's own wait is its own
	if (list.isEmpty()) {
		netWaitEnd();
		return;
	}
	netWaiting = list;
	netWaitUntil = net_now() + secs * 1000;
	netWaitShow();
}

// "Waiting for players": who and why, the time to go; the host's Go On all along
void MainWin::netWaitShow() {
	if (netWaiting.isEmpty() || !netWaitUntil) {
		if (netWaitBox) netWaitBox->hide();
		netWaitTimer.stop();
		return;
	}
	if (netWaitHost && (net_now() >= netWaitUntil)) {
		netWaitEnd();		// the time is up: the game goes on without them
		return;
	}
	const bool host = netWaitHost;
	if (!netWaitBox) {
		netWaitBox = net_overlay(this, "npWaitBox");
		QVBoxLayout* lay = new QVBoxLayout(netWaitBox);
		lay->setContentsMargins(16, 10, 16, 10);
		QLabel* head = new QLabel("<b>Waiting for players</b>");
		head->setAlignment(Qt::AlignCenter);
		lay->addWidget(head);
		netWaitText = new QLabel;
		netWaitText->setObjectName("npWaitText");
		netWaitText->setTextFormat(Qt::RichText);
		netWaitText->setAlignment(Qt::AlignCenter);
		lay->addWidget(netWaitText);
		netWaitGo = net_button("Continue", "npWaitGo");
		lay->addWidget(netWaitGo, 0, Qt::AlignCenter);
		connect(netWaitGo, &QPushButton::clicked, this, [this]() {netWaitEnd();});
		connect(&netWaitTimer, &QTimer::timeout, this, [this]() {netWaitShow();});
	}
	const qint64 left = qMax<qint64>(0, (netWaitUntil - net_now() + 999) / 1000);
	QStringList lines;
	for (const netLost& l : netWaiting)
		lines << QString("%0 - %1").arg(l.name.toHtmlEscaped(), l.why.isEmpty() ? QString(NP_WHY_LOST) : l.why.toHtmlEscaped());
	lines << "";
	lines << QString("Resuming in %0:%1").arg(left / 60).arg(left % 60, 2, 10, QChar('0'));
	if (host) lines << "&nbsp;";		// a line between it and the button
	netWaitText->setText(lines.join("<br>"));
	netWaitGo->setVisible(host);		// the host goes on at once if it wants; at zero by itself
	netWaitBox->show();
	netOverlaysPlace();
	if (!netWaitTimer.isActive()) netWaitTimer.start(250);
}

// ------------------------------------------------------------ a player draws for a while

// this side draws with its slot kept: a host as a navigator (its slot always stays), a guest
// once the host's list says so
bool MainWin::netDrawMine() {
	if (!np_sync_on()) return false;
	if (!np_sync_guest()) return (np_status().role == NP_ROLE_HOST) && (netHostRole == NPRO_NAV);
	return netDrawing;
}

// Draw: a player takes the pen and back; its keys, pads and mouse off the game meanwhile
void MainWin::netDrawToggle() {
	if (!np_sync_guest()) {
		if (netHostRole == NPRO_OBSERVE) {
			setMessage(" Netplay: you observe ");
			return;
		}
		const bool on = (netHostRole != NPRO_NAV);
		netSetHostRole(on ? NPRO_NAV : NPRO_PLAY);
		setMessage(on ? " Netplay: drawing, your hands off the game " : " Netplay: playing again ");
		return;
	}
	npwPut o;
	o.u8(NPW_PEN);
	if (!netDrawing) {
		const netPlayer* me = net_me(netRoster);
		if (me && (me->slot >= 0) && (me->role == NPRO_NAV)) {
			// the host shows a pen this side gave up (shown past its time): taken back
			o.u8(0);
			np_send(NP_HOST_ID, NPW_CHAN, o.b.data(), o.b.size(), true);
			setMessage(" Netplay: playing again ");
			return;
		}
		if (!me || (me->slot < 0) || (me->role != NPRO_PLAY)) {
			setMessage(" Netplay: you do not play ");
			return;
		}
		netDrawing = true;
		netDrawSeen = false;
		netDrawAsked = net_now();
		np_sync_hands(0);		// what it holds goes up in its slot, at the next frame end
		if (grabMice) mouseGrabOff();
		o.u8(1);
		setMessage(" Netplay: drawing, your hands off the game ");
	} else {
		netDrawing = false;
		np_sync_hands(1);
		o.u8(0);
		setMessage(" Netplay: playing again ");
	}
	np_send(NP_HOST_ID, NPW_CHAN, o.b.data(), o.b.size(), true);
}

// guest: the host's list against the pen asked for - shown (it draws), taken back by the host,
// or never shown (a host before it): the hands back on
void MainWin::netDrawRoster() {
	if (!netDrawing) return;
	const netPlayer* me = net_me(netRoster);
	if (me && (me->role == NPRO_NAV) && (me->slot >= 0)) {
		netDrawSeen = true;
		return;
	}
	if (!netDrawSeen && (net_now() - netDrawAsked < NET_DRAW_MS)) return;
	netDrawing = false;
	np_sync_hands(1);
	if (!netDrawSeen) {
		// not shown in time: taken back, so one shown late does not stay
		npwPut o;
		o.u8(NPW_PEN);
		o.u8(0);
		np_send(NP_HOST_ID, NPW_CHAN, o.b.data(), o.b.size(), true);
		setMessage(" Netplay: the host's Xpeccy+ does not let players draw ");
	}
	else if (me && (me->slot >= 0)) setMessage(" Netplay: playing again ");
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
	setMessage(QString(" %0 %1 ").arg(net_guest_name(peer), on ? "draws" : "plays again"), 3.0);
	netSendRoster();
}
