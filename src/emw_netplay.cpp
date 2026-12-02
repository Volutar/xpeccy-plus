// Netplay in the main window: the Netplay menus, the light in the status bar, the
// host's questions about guests asking in (the link itself is xcore/netplay.cpp)

#include "emulwin.h"
#include "xcore/netplay.h"
#include "xgui/netplaywin.h"

#include <QLabel>
#include <QMessageBox>
#include <QPushButton>

static QString net_path(const npPeerInfo& p) {
	if (p.state != NP_PEER_UP) return "connecting";
	QString s = (p.ping >= 0) ? QString("%0 ms").arg(p.ping) : QString("linked");
	if (p.path == NP_PATH_RELAY) s += ", relay";
	else if (p.path == NP_PATH_DIRECT) s += ", direct";
	return s;
}

void MainWin::initNetplay() {
	np_on_change([this]() {
		// the netplay thread: one update queued at a time
		if (netDue.exchange(true)) return;
		QMetaObject::invokeMethod(this, [this]() {
			netDue = false;
			netUpdate();
		}, Qt::QueuedConnection);
	});
}

void MainWin::netUpdate() {
	const npStatus st = np_status();
	net_join_update(st);
	// what happened, briefly, where the status bar has room for it
	if (st.noteSeq != netNotes) {
		netNotes = st.noteSeq;
		if (!st.notes.empty()) statusBar->showMessage(" " + QString::fromStdString(st.notes.back()) + " ", 6000);
	}
	// the light
	const bool on = (st.role != NP_ROLE_OFF);
	if (sbNetBox) {
		sbNetBox->setVisible(on);
		if (on) {
			int up = 0, relay = 0, ping = -1;
			QStringList tip;
			tip << ((st.role == NP_ROLE_HOST) ? QString("Hosting %0").arg(QString::fromStdString(st.sessionName)) : QString("Netplay"));
			for (const npPeerInfo& p : st.peers) {
				if (p.state == NP_PEER_UP) up++;
				if (p.path == NP_PATH_RELAY) relay++;
				if (p.ping > ping) ping = p.ping;
				tip << QString("%0: %1").arg(QString::fromStdString(p.name), net_path(p));
			}
			QString text;
			if (st.role == NP_ROLE_HOST) {
				text = up ? QString("%0 ms").arg(ping < 0 ? 0 : ping) : QString("open");
			} else {
				text = (st.state == NP_UP && ping >= 0) ? QString("%0 ms").arg(ping) : QString("...");
			}
			sbNet->setText(text);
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
		// the name and the program are the guest's own words: plain text
		QMessageBox* box = new QMessageBox(QMessageBox::Question, "Netplay",
			QString("%0 asks to join.").arg(QString::fromStdString(q.name)), QMessageBox::NoButton, this);
		box->setAttribute(Qt::WA_DeleteOnClose);
		box->setTextFormat(Qt::PlainText);
		box->setInformativeText(QString::fromStdString(q.app));
		if (QLabel* info = box->findChild<QLabel*>("qt_msgbox_informativelabel")) info->setTextFormat(Qt::PlainText);
		QPushButton* yes = box->addButton("Let In", QMessageBox::AcceptRole);
		yes->setObjectName("npLetIn");
		box->addButton("Refuse", QMessageBox::RejectRole)->setObjectName("npRefuse");
		box->setWindowModality(Qt::NonModal);
		connect(box, &QMessageBox::buttonClicked, this, [join, yes](QAbstractButton* btn) {
			np_answer(join.toStdString(), btn == yes);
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
		if (it.value()) it.value()->close();
		it = netAsks.erase(it);
	}
}

// the menu as the session stands: how to start one, or who is in and how to leave
void MainWin::fillNetMenu(QMenu* mnu) {
	mnu->clear();
	const npStatus st = np_status();
	if (st.role == NP_ROLE_OFF) {
		mnu->addAction("Host...", this, [this]() {net_host_dialog(this);});
		mnu->addAction("Join...", this, [this]() {net_join_window(this);});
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
			mnu->addAction(line, this, [this, id, name]() {
				QMessageBox box(QMessageBox::Question, "Netplay", QString("Drop %0?").arg(name), QMessageBox::Yes | QMessageBox::No, this);
				box.setTextFormat(Qt::PlainText);
				if (box.exec() == QMessageBox::Yes) np_drop(id);
			});
		} else {
			mnu->addAction(line)->setEnabled(false);
		}
	}
	mnu->addSeparator();
	if (st.role == NP_ROLE_HOST) {
		QAction* open = mnu->addAction("Take New Guests", this, [](bool on) {np_set_open(on);});
		open->setCheckable(true);
		open->setChecked(st.open);
	}
	mnu->addAction("Leave", this, []() {np_leave();});
}
