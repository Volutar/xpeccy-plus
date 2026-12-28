// Netplay's Host and Join windows (netplaywin.h)

#include "netplaywin.h"
#include "../xcore/npwire.h"
#include "xgui.h"
#include "../xcore/xcore.h"
#include "../xcore/netplay.h"
#include "../xcore/download.h"
#include "../xcore/npsync.h"
#include "version.h"
#include "../xcore/buildinfo.h"
#include "../filer.h"

#include <QAbstractItemView>
#include <QCheckBox>
#include <QComboBox>
#include <QGridLayout>
#include <QTimer>
#include <QDialog>
#include <QDialogButtonBox>
#include <QHBoxLayout>
#include <QHeaderView>
#include <QLabel>
#include <QLineEdit>
#include <QMap>
#include <QMenu>
#include <QMessageBox>
#include <QPainter>
#include <QPointer>
#include <QPushButton>
#include <QRandomGenerator>
#include <QStyle>
#include <QToolButton>
#include <QTreeWidget>
#include <memory>
#include <QUrl>
#include <QVBoxLayout>

QString net_tip(const QStringList& lines) {
	QStringList out;
	for (const QString& l : lines) if (!l.isEmpty()) out << l.toHtmlEscaped();
	if (out.isEmpty()) return QString();		// no tooltip
	return "<p style='white-space:pre'>" + out.join("<br>") + "</p>";
}

QString net_menu_text(const std::string& text) {
	return QString::fromStdString(text).replace("&", "&&");
}

QDialog* net_ask_window(QWidget* parent, const QString& name, const QString& app, std::function<void(bool)> answer) {
	QDialog* dlg = new QDialog(parent);
	dlg->setWindowTitle("Netplay");
	dlg->setAttribute(Qt::WA_DeleteOnClose);
	dlg->setWindowModality(Qt::NonModal);
	QLabel* icon = new QLabel;
	const int side = dlg->style()->pixelMetric(QStyle::PM_MessageBoxIconSize, nullptr, dlg);
	icon->setPixmap(dlg->style()->standardIcon(QStyle::SP_MessageBoxQuestion, nullptr, dlg).pixmap(side, side));
	icon->setAlignment(Qt::AlignTop);
	// the name and the program are the guest's own words: escaped, never markup
	QLabel* head = new QLabel(QString("<b>%0</b> asks to join.").arg(name.toHtmlEscaped()));
	head->setTextFormat(Qt::RichText);
	QFont fnt = head->font();
	fnt.setPointSizeF(fnt.pointSizeF() * 1.4);
	head->setFont(fnt);
	// the guest's version in words, or why its build plays otherwise
	QString said;
	net_app_compatible(app.toStdString(), &said);
	QLabel* prog = new QLabel(said);
	prog->setTextFormat(Qt::PlainText);		// one line, however long
	QVBoxLayout* words = new QVBoxLayout;
	words->setSpacing(side / 4);
	words->addWidget(head);
	words->addWidget(prog);
	words->addStretch(1);
	QHBoxLayout* row = new QHBoxLayout;
	row->addWidget(icon);
	row->addSpacing(side / 3);
	row->addLayout(words, 1);
	QDialogButtonBox* bbox = new QDialogButtonBox;
	QPushButton* yes = bbox->addButton("Let In", QDialogButtonBox::AcceptRole);
	yes->setIcon(QIcon(":/images/ok-apply.png"));
	yes->setObjectName("npLetIn");
	QPushButton* no = bbox->addButton("Refuse", QDialogButtonBox::RejectRole);
	no->setIcon(QIcon(":/images/cancel.png"));
	no->setObjectName("npRefuse");
	yes->setDefault(true);
	QVBoxLayout* lay = new QVBoxLayout(dlg);
	lay->addLayout(row);
	lay->addSpacing(side / 3);
	lay->addWidget(bbox);
	lay->setContentsMargins(side / 2, side / 2, side / 2, side / 2);
	lay->addStrut(side * 10);		// room around a short name
	lay->setSizeConstraint(QLayout::SetFixedSize);
	QObject::connect(bbox, &QDialogButtonBox::accepted, dlg, &QDialog::accept);
	QObject::connect(bbox, &QDialogButtonBox::rejected, dlg, &QDialog::reject);
	QObject::connect(dlg, &QDialog::finished, dlg, [answer](int r) {answer(r == QDialog::Accepted);});
	return dlg;
}

static QString net_url(const QString& text);

// the build's own lobby, as net_url gives it
static QString net_own() {
	return net_url(QString(XP_NETPLAY_SERVER));
}

// the lobby: the one set in the config, else the build's own
static QString net_server() {
	if (!conf.netplay.server.empty()) return QString::fromStdString(conf.netplay.server);
	return net_own();
}

// "https://host", or plain "http://" to this machine (a server run here for tests), no
// slash at the end; empty if not one - as dl_request() takes them
static QString net_url(const QString& text) {
	QString s = text.trimmed();
	while (s.endsWith('/')) s.chop(1);
	const QUrl url(s);
	if (url.host().isEmpty() || !((url.scheme() == "https") || dl_local_http(s.toStdString()))) return QString();
	return s;
}

// the lobbies an address stands for: the build's own is both of the build's, any other itself
static QStringList net_servers(const QString& url) {
	QStringList out{url};
	const QString second = net_url(QString(XP_NETPLAY_SERVER2));
	if ((url == net_own()) && !second.isEmpty() && (second != url)) out << second;
	return out;
}

// the lobby used last (empty while it is the build's own); a new one typed joins the list
void net_keep_server(const QString& url) {
	conf.netplay.server = (url == net_own()) ? std::string() : url.toStdString();
	if (net_build_servers().contains(url)) return;
	for (const std::string& s : conf.netplay.servers) if (s == url.toStdString()) return;
	conf.netplay.servers.push_back(url.toStdString());
}

QStringList net_build_servers() {
	return net_own().isEmpty() ? QStringList() : net_servers(net_own());
}

QString net_lobby_url(const QString& text) {
	return net_url(text);
}

int net_join_role = NPRO_PLAY;
int net_host_role = -1;

// This player's name in a session. One who gave none gets a random one, made when it is
// first needed and kept: nothing of the computer or its user is in it
std::string net_name() {
	const QString n = QString::fromStdString(conf.netplay.name).trimmed();
	if (!n.isEmpty()) return n.toStdString();
	// no 0 O 1 I, which look alike, and no vowels, so that no word comes out
	static const char sym[] = "23456789BCDFGHJKLMNPQRSTVWXYZ";
	conf.netplay.name = "Player-";
	for (int i = 0; i < 4; i++) conf.netplay.name += sym[QRandomGenerator::system()->bounded((int)sizeof(sym) - 1)];
	return conf.netplay.name;
}

// The program, as a lobby lists it and a host is asked: the tag first (the lobby keeps 40
// characters), for the other side to tell before Join whether it plays, then the version
std::string net_app() {
	return xb_own_tag(6) + " " XPRODUCT " " XVERSION;
}

int net_app_compatible(const std::string& app, QString* words) {
	const QStringList w = QString::fromStdString(app).split(' ', X_SkipEmptyParts);
	int proto = 0;
	std::string core;
	const bool tagged = !w.isEmpty() && xb_tag_read(w[0].toStdString(), &proto, &core);
	const int at = tagged ? 1 : 0;		// "Xpeccy+ <version>" from here
	if ((w.size() < at + 2) || (w[at] != XPRODUCT)) {
		*words = "Another program: " + QString::fromStdString(app);
		return NET_APP_NO;
	}
	const QString ver = QString::fromStdString(xb_version_words(w[at + 1].toStdString()));
	if (!tagged) {		// a build before the tag: it plays only with its own commit
		*words = QString("Xpeccy+ %0 needs the exact same build").arg(ver);
		return NET_APP_NO;
	}
	if (proto != NP_PROTO) {
		*words = QString("Xpeccy+ %0 differs in netplay. Use the same build").arg(ver);
		return NET_APP_NO;
	}
	if (core != xb_core().substr(0, core.size())) {
		*words = QString("Xpeccy+ %0 is another build. Play may jump back").arg(ver);
		return NET_APP_OTHER;
	}
	*words = XPRODUCT " " + ver;
	return NET_APP_SAME;
}

static QString net_machine() {
	const xMachine* mac = xm_find(conf.macId);
	return mac ? QString::fromLocal8Bit(mac->name.c_str()) : QString();
}

QString net_guest_pause_name(int rule) {
	if (rule == NPGP_ALL) return "Pauses all";
	if (rule == NPGP_ASK) return "Asks you";
	return "Off";
}

QComboBox* net_guest_pause_box() {
	QComboBox* box = new QComboBox;
	static const char* const tip[] = {
		"Guests cannot pause",
		"A guest's Pause stops the game.\nEither of you can resume",
		"A guest asks. You answer on a bar\nover the picture or with your Pause",
	};
	for (int r : {NPGP_ALL, NPGP_ASK, NPGP_OFF}) {
		box->addItem(net_guest_pause_name(r), r);
		box->setItemData(box->count() - 1, tip[r], Qt::ToolTipRole);
	}
	box->setCurrentIndex(qMax(0, box->findData((int)conf.netplay.guestPause)));
	return box;
}

// the lobby's address: the build's own and the one kept to pick from, any other typed in
static QComboBox* net_server_box() {
	QComboBox* box = new QComboBox;
	box->setEditable(true);
	box->setInsertPolicy(QComboBox::NoInsert);
	const QStringList own = net_build_servers();
	for (const QString& s : own) box->addItem(s);
	for (const std::string& s : conf.netplay.servers)
		if (box->findText(QString::fromStdString(s)) < 0) box->addItem(QString::fromStdString(s));
	if (own.size() > 1)
		box->setItemData(0, net_tip({"The second server backs it up.", "Host falls back to it. Join lists both"}), Qt::ToolTipRole);
	const QString mine = net_server();
	if (!mine.isEmpty() && (box->findText(mine) < 0)) box->addItem(mine);
	box->setCurrentText(mine);
	box->lineEdit()->setPlaceholderText("https://...");
	box->setMinimumWidth(300);
	return box;
}

// the player's name, Options > Network's: changed here before a session, kept there too
QLineEdit* net_name_edit() {
	QLineEdit* name = new QLineEdit;
	name->setMaxLength(NET_NAME_MAX);
	name->setPlaceholderText("A new random name");
	return name;
}

void net_name_keep(QLineEdit* name) {
	conf.netplay.name = name->text().trimmed().toStdString();
	name->setText(QString::fromStdString(net_name()));	// emptied: another one, seen where the window stays
}

static QComboBox* net_role_box() {
	QComboBox* box = new QComboBox;
	box->addItem("Player", NPRO_PLAY);
	box->addItem("Navigator", NPRO_NAV);
	box->addItem("Observer", NPRO_OBSERVE);
	box->setToolTip("A player gets a slot. Navigators point and\ndraw, observers watch, with no slot");
	return box;
}

// a row's role as the window shows it: a navigator with a slot is a player drawing for a while
#define NET_ROLE_DRAW	3
static int net_role_shown(const netPlayer& p) {
	return net_drawing(p) ? NET_ROLE_DRAW : p.role;
}

bool net_kick(QWidget* parent, int peer, const QString& name) {
	QMessageBox box(QMessageBox::Question, "Netplay", QString("Kick %0 from the game?").arg(name), QMessageBox::Yes | QMessageBox::No, parent);
	box.setTextFormat(Qt::PlainText);		// a guest's own words
	if (box.exec() != QMessageBox::Yes) return false;
	np_drop(peer, "Kicked by the host");
	return true;
}

const netPlayer* net_me(const std::vector<netPlayer>& list) {
	for (const netPlayer& p : list)
		if (p.me) return &p;
	return nullptr;
}

void net_host_dialog(QWidget* parent) {
	QDialog dlg(parent);
	dlg.setWindowTitle("Host a Session");
	xOptSheet sheet;
	QLineEdit* name = net_name_edit();
	name->setText(QString::fromStdString(net_name()));
	QLineEdit* session = new QLineEdit(QString::fromStdString(conf.netplay.session));
	session->setMaxLength(NET_SESSION_MAX);
	session->setPlaceholderText(net_machine());
	QLineEdit* pass = new QLineEdit;
	pass->setEchoMode(QLineEdit::Password);
	QComboBox* server = net_server_box();
	QCheckBox* relay = new QCheckBox;
	relay->setChecked(conf.netplay.relayOnly);
	QCheckBox* unasked = new QCheckBox;
	unasked->setChecked(conf.netplay.admitAll);
	unasked->setObjectName("npUnasked");
	QComboBox* guestPause = net_guest_pause_box();
	guestPause->setObjectName("npGuestPause");
	guestPause->setFixedWidth(guestPause->sizeHint().width());
	// names for the control port's tests
	name->setObjectName("npName");
	session->setObjectName("npSession");
	pass->setObjectName("npPassword");
	server->setObjectName("npServer");
	relay->setObjectName("npRelay");
	// what each is: a tooltip on the name and the field both
	auto tip = [](QLabel* lab, QWidget* w, const QString& t) {
		lab->setToolTip(t);
		w->setToolTip(t);
	};
	// one width for the four, as long as a lobby's address needs
	for (QWidget* w : {(QWidget*)name, (QWidget*)session, (QWidget*)pass, (QWidget*)server})
		w->setFixedWidth(NET_FIELD_W);
	sheet.field("Your name", name, QString(), ":/images/profile.png");
	tip(sheet.field("Session name", session, QString(), ":/images/label.png"), session, "In the session list");
	tip(sheet.field("Password", pass, QString(), ":/images/lock.png"), pass, "If set, guests need it to join");
	sheet.field("Server", server, QString(), ":/images/server.png");
	sheet.line();
	sheet.check(relay, "Relay only", "Guests never see your address");
	sheet.check(unasked, "Without asking", "Guests with the password come straight in");
	tip(sheet.field("Guests' Pause", guestPause, QString(), ":/images/time-pause-16.png"), guestPause,
		"What a guest's Pause does");
	QVBoxLayout* lay = new QVBoxLayout(&dlg);
	lay->addWidget(sheet.body);
	QDialogButtonBox* bbox = new QDialogButtonBox(QDialogButtonBox::Ok | QDialogButtonBox::Cancel, &dlg);
	bbox->button(QDialogButtonBox::Ok)->setText("Host");
	bbox->button(QDialogButtonBox::Ok)->setObjectName("npHostOk");
	bbox->button(QDialogButtonBox::Ok)->setIcon(QIcon(":/images/ok-apply.png"));
	bbox->button(QDialogButtonBox::Cancel)->setIcon(QIcon(":/images/cancel.png"));
	lay->addWidget(bbox);
	QObject::connect(bbox, &QDialogButtonBox::rejected, &dlg, &QDialog::reject);
	QObject::connect(bbox, &QDialogButtonBox::accepted, &dlg, [&]() {
		if (net_url(server->currentText()).isEmpty()) {
			QMessageBox::warning(&dlg, "Host a Session", "The server's address starts with https://");
			server->setFocus();
			return;
		}
		dlg.accept();
	});
	if (dlg.exec() != QDialog::Accepted) return;
	// kept, then hosted from what is kept, as --host does
	net_name_keep(name);
	conf.netplay.session = session->text().trimmed().toStdString();
	conf.netplay.relayOnly = relay->isChecked() ? 1 : 0;
	conf.netplay.admitAll = unasked->isChecked() ? 1 : 0;
	conf.netplay.guestPause = guestPause->currentData().toInt();
	net_keep_server(net_url(server->currentText()));
	saveConfig();
	net_host_now(pass->text());
}

void net_host_now(const QString& password) {
	const QString url = net_url(net_server());
	if (url.isEmpty()) return;
	const QStringList servers = net_servers(url);
	npHostConf c;
	c.server = servers[0].toStdString();
	if (servers.size() > 1) c.fallback = servers[1].toStdString();
	c.name = net_name();
	const QString kept = QString::fromStdString(conf.netplay.session).trimmed();
	c.session = kept.isEmpty() ? net_machine().toStdString() : kept.toStdString();
	c.machine = net_machine().toStdString();
	c.app = net_app();
	c.password = password.toStdString();
	c.relayOnly = conf.netplay.relayOnly;
	np_host(c);
}

#define NET_JOIN_TRIES	120		// --join looks for its session once a second this many times

struct netJoinHunt {
	QString session, password;
	std::function<void(const QString&)> say;
	int left = NET_JOIN_TRIES;
	QString cannot;		// a session found that this build cannot join: why
};

// one round: every lobby kept asked; the first answer with the session joins it, and with
// none in any, again a second later. Nothing is asked about changed media (join() does):
// --join is for tests, which start with none changed
static void net_join_hunt(std::shared_ptr<netJoinHunt> h) {
	if (np_status().role != NP_ROLE_OFF) return;		// in a session meanwhile: done
	const QString url = net_url(net_server());
	if (url.isEmpty()) {
		h->say(" No server set ");
		return;
	}
	const QStringList servers = net_servers(url);
	auto answers = std::make_shared<int>(0);
	auto done = std::make_shared<bool>(false);
	for (const QString& from : servers) {
		np_list(from.toStdString(), [h, from, answers, done, n = (int)servers.size()](bool ok, const std::vector<npSessionInfo>& sessions, const std::string&) {
			// the list comes on the lobby's thread
			QMetaObject::invokeMethod(qApp, [h, from, answers, done, n, ok, sessions]() {
				if (*done) return;
				(*answers)++;
				for (const npSessionInfo& s : ok ? sessions : std::vector<npSessionInfo>()) {
					if (!h->session.isEmpty() && QString::fromStdString(s.name).compare(h->session, Qt::CaseInsensitive)) continue;
					QString why;
					if (net_app_compatible(s.app, &why) == NET_APP_NO) {
						if (h->cannot.isEmpty()) h->cannot = why;
						continue;
					}
					*done = true;
					if (np_status().role != NP_ROLE_OFF) return;
					npJoinConf c;
					c.server = from.toStdString();
					c.session = s.id;
					c.name = net_name();
					c.app = net_app();
					c.password = h->password.toStdString();
					np_join(c);
					return;
				}
				if (*answers < n) return;
				*done = true;
				if (--h->left <= 0) {
					h->say(h->cannot.isEmpty() ? QString(" No such session on the server ") : QString(" %0 ").arg(h->cannot));
					return;
				}
				QTimer::singleShot(1000, qApp, [h]() {net_join_hunt(h);});
			}, Qt::QueuedConnection);
		});
	}
}

void net_join_now(const QString& session, const QString& password, std::function<void(const QString&)> say) {
	auto h = std::make_shared<netJoinHunt>();
	h->session = session.trimmed();
	h->password = password;
	h->say = say;
	h->say(h->session.isEmpty() ? QString(" Looking for a session ") : QString(" Looking for %0 ").arg(h->session));
	net_join_hunt(h);
}

// ------------------------------------------------------------ Join

class xNetJoinWin : public QDialog {
	public:
		xNetJoinWin(QWidget* parent);
		void refresh();
		void look(const npStatus& st);
	private:
		QComboBox* server;
		QTreeWidget* list;
		QLineEdit* name;
		QLineEdit* pass;
		QLabel* state;
		QPushButton* joinBtn;
		QComboBox* role;
		bool asking = false;		// a request of ours is under way
		unsigned attempt = 0;		// its number in np_status(): what is older is not about it
		// the answers so far of the lobbies a refresh asks (net_servers), in the order asked
		unsigned listing = 0;		// which refresh the answers are for
		QStringList listed;
		QMap<QString, std::vector<npSessionInfo>> found;
		QMap<QString, QString> failed;
		QString shownWhy;		// the picked session's build, said in state
		void pick();
		void join();
		void got(unsigned refresh, const QString& from, bool ok, const std::vector<npSessionInfo>& sessions, const QString& why);
		void reject() override;
};

enum {COL_NAME = 0, COL_HOST, COL_MACHINE, COL_PLAYERS, COL_PASS};

xNetJoinWin::xNetJoinWin(QWidget* parent) : QDialog(parent) {
	setWindowTitle("Join a Session");
	setAttribute(Qt::WA_DeleteOnClose);
	QVBoxLayout* lay = new QVBoxLayout(this);
	QHBoxLayout* top = new QHBoxLayout;
	server = net_server_box();
	QPushButton* again = new QPushButton(QIcon(":/images/refresh.png"), "Refresh");
	// an icon, then the name, as in the fields below: the names start at one line
	QLabel* pic = new QLabel;
	pic->setPixmap(QIcon(":/images/server.png").pixmap(16, 16));
	pic->setFixedWidth(16 + 8);
	QHBoxLayout* named = new QHBoxLayout;
	named->setSpacing(0);
	named->addWidget(pic);
	named->addWidget(new QLabel("Server"));
	top->addLayout(named);
	top->addWidget(server, 1);
	top->addWidget(again);
	lay->addLayout(top);
	list = new QTreeWidget;
	list->setRootIsDecorated(false);
	list->setHeaderLabels({"Session", "Host", "Machine", "Players", "Password"});
	// widths set once: fitted to the rows they would jump as sessions come and go
	const QFontMetrics fm(list->font());
	const int pad = fm.horizontalAdvance("MM");
	int macW = fm.horizontalAdvance("Machine");
	for (const xMachine& m : xm_list()) macW = qMax(macW, fm.horizontalAdvance(QString::fromLocal8Bit(m.name.c_str())));
	list->header()->setStretchLastSection(false);
	list->header()->setSectionResizeMode(QHeaderView::Interactive);
	list->header()->setSectionResizeMode(COL_NAME, QHeaderView::Stretch);
	list->setColumnWidth(COL_HOST, fm.horizontalAdvance("Player Player") + pad);
	list->setColumnWidth(COL_MACHINE, qMin(macW, fm.horizontalAdvance("ZX Spectrum 128K +2A Ab")) + pad);
	list->setColumnWidth(COL_PLAYERS, fm.horizontalAdvance("Players") + pad);
	list->setColumnWidth(COL_PASS, fm.horizontalAdvance("Password") + pad);
	list->setMinimumSize(520, 200);
	lay->addWidget(list, 1);
	xOptSheet sheet;
	name = net_name_edit();
	name->setText(QString::fromStdString(net_name()));
	name->setObjectName("npJoinName");
	pass = new QLineEdit;
	pass->setEchoMode(QLineEdit::Password);
	pass->setEnabled(false);
	role = net_role_box();
	role->setObjectName("npJoinRole");
	role->setCurrentIndex(qMax(0, role->findData(net_join_role)));		// the last pick, or --role's
	for (QWidget* w : {(QWidget*)name, (QWidget*)role, (QWidget*)pass}) w->setFixedWidth(NET_FIELD_W);	// as in Host
	sheet.field("Your name", name, QString(), ":/images/profile.png");
	QLabel* roleName = sheet.field("Join as", role);
	// after field(), which clears a field's tooltip
	role->setToolTip("A navigator points and draws over the picture, an observer watches.\nNeither has a slot, and both see the game a little later");
	roleName->setToolTip(role->toolTip());
	sheet.field("Password", pass, QString(), ":/images/lock.png");
	lay->addWidget(sheet.body);
	server->setObjectName("npJoinServer");
	list->setObjectName("npJoinList");
	pass->setObjectName("npJoinPass");
	state = new QLabel;
	state->setTextFormat(Qt::PlainText);		// the server's words
	QFont fnt = state->font();
	fnt.setItalic(true);
	state->setFont(fnt);
	state->setWordWrap(true);
	lay->addWidget(state);
	QDialogButtonBox* bbox = new QDialogButtonBox(QDialogButtonBox::Close, this);
	joinBtn = bbox->addButton("Join", QDialogButtonBox::AcceptRole);
	joinBtn->setIcon(QIcon(":/images/ok-apply.png"));
	joinBtn->setObjectName("npJoinBtn");
	joinBtn->setEnabled(false);
	bbox->button(QDialogButtonBox::Close)->setIcon(QIcon(":/images/cancel.png"));
	lay->addWidget(bbox);
	connect(bbox, &QDialogButtonBox::rejected, this, &xNetJoinWin::reject);
	connect(joinBtn, &QPushButton::clicked, this, &xNetJoinWin::join);
	connect(again, &QPushButton::clicked, this, &xNetJoinWin::refresh);
	// Enter on an address in the list comes as activated too
	connect(server->lineEdit(), &QLineEdit::returnPressed, this, [this]() {if (server->findText(server->currentText()) < 0) refresh();});
	// a server picked from the list: its sessions at once
	connect(server, QOverload<int>::of(&QComboBox::activated), this, [this](int) {refresh();});
	connect(list, &QTreeWidget::itemSelectionChanged, this, &xNetJoinWin::pick);
	connect(list, &QTreeWidget::itemDoubleClicked, this, &xNetJoinWin::join);
}

void xNetJoinWin::refresh() {
	const QString url = net_url(server->currentText());
	if (url.isEmpty()) {
		state->setText("The server's address starts with https://");
		return;
	}
	state->setText("Asking the server...");
	const unsigned ask = ++listing;
	listed = net_servers(url);
	found.clear();
	failed.clear();
	QPointer<xNetJoinWin> me(this);
	for (const QString& from : listed) {
		np_list(from.toStdString(), [me, ask, from](bool ok, const std::vector<npSessionInfo>& sessions, const std::string& why) {
			// the list comes on the lobby's thread
			QMetaObject::invokeMethod(qApp, [me, ask, from, ok, sessions, why]() {
				if (me) me->got(ask, from, ok, sessions, QString::fromStdString(why));
			}, Qt::QueuedConnection);
		});
	}
}

// one lobby's answer: the list is all those in so far, the first lobby's first
void xNetJoinWin::got(unsigned refresh, const QString& from, bool ok, const std::vector<npSessionInfo>& sessions, const QString& why) {
	if (refresh != listing) return;		// a refresh before the last
	if (ok) found.insert(from, sessions);
	else failed.insert(from, why);
	QTreeWidgetItem* cur = list->currentItem();
	const QString was = cur ? cur->data(COL_NAME, Qt::UserRole).toString() : QString();
	const QString wasOn = cur ? cur->data(COL_HOST, Qt::UserRole).toString() : QString();
	list->clear();
	bool any = false;
	for (const QString& on : listed) for (const npSessionInfo& s : found.value(on)) {
		any = true;
		QTreeWidgetItem* it = new QTreeWidgetItem(list);
		it->setData(COL_HOST, Qt::UserRole, on);		// the lobby to join it on
		if ((QString::fromStdString(s.id) == was) && (on == wasOn)) list->setCurrentItem(it);
		it->setText(COL_NAME, QString::fromStdString(s.name));
		it->setText(COL_HOST, QString::fromStdString(s.host));
		it->setText(COL_MACHINE, QString::fromStdString(s.machine));
		it->setText(COL_PLAYERS, QString("%0 / %1").arg(s.players).arg(s.maxPlayers));
		it->setText(COL_PASS, s.password ? "Yes" : "");
		it->setTextAlignment(COL_PLAYERS, Qt::AlignCenter);
		it->setData(COL_NAME, Qt::UserRole, QString::fromStdString(s.id));
		it->setData(COL_PASS, Qt::UserRole, s.password);
		// a build that cannot play here is grey and says why; one of another core plays
		QString words;
		const int fit = net_app_compatible(s.app, &words);
		it->setData(COL_PLAYERS, Qt::UserRole, fit != NET_APP_NO);
		it->setData(COL_NAME, Qt::UserRole + 1, (fit == NET_APP_SAME) ? QString() : words);	// said in state
		if (fit == NET_APP_NO) for (int c = COL_NAME; c <= COL_PASS; c++) it->setForeground(c, list->palette().color(QPalette::Disabled, QPalette::Text));
		it->setToolTip(COL_NAME, net_tip({words, QUrl(on).host()}));
		it->setToolTip(COL_HOST, net_tip({it->text(COL_HOST)}));		// cut short in a narrow column
		it->setToolTip(COL_MACHINE, net_tip({it->text(COL_MACHINE)}));
	}
	// with no session to show: still asking, the first failure's why if none answered, or none
	if (any) state->clear();
	else if (found.size() + failed.size() < listed.size()) state->setText("Asking the server...");
	else if (found.isEmpty()) state->setText(failed.value(listed[0], failed.first()));
	else if (failed.isEmpty()) state->setText("No sessions on this server now");
	else state->setText(QString("No sessions. %0: %1").arg(QUrl(failed.firstKey()).host(), failed.first()));
	pick();
}

void xNetJoinWin::pick() {
	QTreeWidgetItem* it = list->currentItem();
	const bool locked = it && it->data(COL_PASS, Qt::UserRole).toBool();
	pass->setEnabled(locked);
	joinBtn->setEnabled(it && !asking && it->data(COL_PLAYERS, Qt::UserRole).toBool());
	const QString why = it ? it->data(COL_NAME, Qt::UserRole + 1).toString() : QString();
	if (!why.isEmpty() && !asking) state->setText(why);
	else if (!shownWhy.isEmpty() && (state->text() == shownWhy)) state->clear();
	shownWhy = asking ? QString() : why;
}

void xNetJoinWin::join() {
	QTreeWidgetItem* it = list->currentItem();
	const QString url = listed.isEmpty() ? QString() : listed[0];		// what was listed, not typed since
	if (!it || asking || url.isEmpty()) return;
	if (!it->data(COL_PLAYERS, Qt::UserRole).toBool()) return;		// grey: pick() says why
	// joining ends the session this copy is in: not without asking
	const npStatus now = np_status();
	if ((now.role != NP_ROLE_OFF) && (QMessageBox::question(this, "Join a Session",
			"Joining leaves the session you are in. Join?") != QMessageBox::Yes)) return;
	if (!saveChangedMedia(conf.zx, true, true)) return;		// the host's media take the place of this side's own
	attempt = now.attempt + 1;
	net_name_keep(name);
	npJoinConf c;
	c.server = it->data(COL_HOST, Qt::UserRole).toString().toStdString();		// the lobby it is on
	c.session = it->data(COL_NAME, Qt::UserRole).toString().toStdString();
	c.name = net_name();
	c.app = net_app();
	c.password = pass->isEnabled() ? pass->text().toStdString() : std::string();
	net_join_role = role->currentData().toInt();
	net_keep_server(url);
	saveConfig();
	asking = true;
	joinBtn->setEnabled(false);
	state->setText("Asking the server...");
	np_join(c);
}

// how the request stands; up: done, the window goes
void xNetJoinWin::look(const npStatus& st) {
	if (!asking) return;
	if (st.attempt < attempt) return;		// the session before ours, not yet ended
	switch (st.state) {
		case NP_STARTING: state->setText("Asking the server..."); break;
		case NP_ASKING: state->setText("Waiting for the host to let you in..."); break;
		case NP_CONNECTING: state->setText("Connecting to the host..."); break;
		case NP_UP:
			asking = false;
			close();
			break;
		case NP_ENDED:
		case NP_OFF:
			asking = false;
			state->setText(st.why.empty() ? QString("Not joined") : QString::fromStdString(st.why));
			pick();
			break;
	}
}

// closed while asking: the request is withdrawn
void xNetJoinWin::reject() {
	if (asking) np_leave();
	asking = false;
	QDialog::reject();
}

// ------------------------------------------------------------ Players

// Who is in the session and what of the machine each reaches, a row each: the host's to
// set, a guest's to see. A change goes to everyone at the next frame end, with the machine
class xNetPlayersWin : public QDialog {
	public:
		xNetPlayersWin(QWidget* parent, std::function<std::vector<netPlayer>()> who, std::function<void(int, int)> setRole,
			std::function<void(int, int)> setColor);
	private:
		struct row {
			netPlayer who;
			QLabel* name;
			QComboBox* role;
			QToolButton* color;
			QCheckBox* keys;
			QCheckBox* mouse;
			QLabel* ping;
			QLabel* loss;
			QLabel* ver;
			QToolButton* kick;		// the host's, on a guest's row
		};
		std::function<std::vector<netPlayer>()> who;
		std::function<void(int, int)> setRole;
		std::function<void(int, int)> setColor;
		QGridLayout* grid;
		QLabel* note;
		std::vector<row> rows;
		bool host = false;
		bool asking = false;		// a Kick's question open
		void look();
		void put(const row&);
};

// bright on the picture's colours, apart from each other
QColor net_color(int i) {
	static const QRgb pal[NET_COLORS] = {0xff8c1a, 0x22c8ff, 0x7ce83a, 0xff4fc8, 0xffe03a, 0xff4848, 0xa680ff, 0xf0f0f0};
	return QColor(pal[((i % NET_COLORS) + NET_COLORS) % NET_COLORS]);
}

static QIcon net_swatch(int i) {
	QPixmap pix(14, 14);
	pix.fill(Qt::transparent);
	QPainter p(&pix);
	p.setRenderHint(QPainter::Antialiasing);
	p.setPen(QPen(QColor(0, 0, 0, 160), 1));
	p.setBrush(net_color(i));
	p.drawEllipse(QRectF(1.5, 1.5, 11, 11));
	return QIcon(pix);
}

// a participant's colour: a swatch; the host's opens the palette
static QToolButton* net_color_button(int color, bool host, std::function<void(int)> pick) {
	QToolButton* btn = new QToolButton;
	btn->setIcon(net_swatch(color));
	btn->setAutoRaise(true);
	btn->setToolTip(host ? "Pointer and marks. Click to change color" : "Pointer and marks");
	if (!host) return btn;
	QMenu* menu = new QMenu(btn);
	for (int i = 0; i < NET_COLORS; i++)
		menu->addAction(net_swatch(i), QString(), [pick, i]() {pick(i);});
	btn->setMenu(menu);
	btn->setPopupMode(QToolButton::InstantPopup);
	return btn;
}

// a participant's Xpeccy+ in words, its commit and core in the tooltip, another core in italics
static QLabel* net_build_label(const netBuild& b) {
	QLabel* l = new QLabel;
	l->setTextFormat(Qt::PlainText);
	if (b.version.empty()) {
		l->setText("-");
		return l;
	}
	l->setText(QString::fromStdString(xb_version_words(b.version)));
	QStringList tip;
	if (!b.commit.empty()) tip << QString("Commit %0").arg(QString::fromStdString(b.commit.substr(0, 7)));
	if (!b.core.empty()) tip << QString("Core %0").arg(QString::fromStdString(b.core));
	if (!b.core.empty() && (b.core != xb_core())) {
		tip << "Different build. Play may jump back";
		QFont f = l->font();
		f.setItalic(true);
		l->setFont(f);
	}
	l->setToolTip(net_tip(tip));
	return l;
}

xNetPlayersWin::xNetPlayersWin(QWidget* parent, std::function<std::vector<netPlayer>()> w, std::function<void(int, int)> r,
		std::function<void(int, int)> c) : QDialog(parent), who(w), setRole(r), setColor(c) {
	setWindowTitle("Players");
	setAttribute(Qt::WA_DeleteOnClose);
	QVBoxLayout* lay = new QVBoxLayout(this);
	grid = new QGridLayout;
	grid->setHorizontalSpacing(12);
	// joysticks are not here: everyone's go to the machine's, as at one keyboard
	const char* const head[] = {"Player", "Color", "Role", "Keys", "Mouse", "Ping", "Loss", "Version"};
	for (int c = 0; c < 8; c++) {
		QLabel* l = new QLabel(QString("<b>%0</b>").arg(head[c]));
		if (c == 5) l->setToolTip("Round-trip time to this player");
		if (c == 6) l->setToolTip("Pings lost in the last 15 seconds");
		if (c == 7) l->setToolTip("The Xpeccy+ version each player runs");
		grid->addWidget(l, 0, c, ((c == 0) || (c == 7)) ? Qt::AlignLeft : Qt::AlignHCenter);
	}
	grid->setColumnStretch(0, 1);
	lay->addLayout(grid);
	note = new QLabel;
	note->setStyleSheet("font-style: italic; color: palette(placeholder-text);");
	lay->addWidget(note);
	QDialogButtonBox* bbox = new QDialogButtonBox(QDialogButtonBox::Close, this);
	bbox->button(QDialogButtonBox::Close)->setIcon(QIcon(":/images/cancel.png"));
	connect(bbox, &QDialogButtonBox::rejected, this, &QDialog::reject);
	lay->addWidget(bbox);
	look();
	QTimer* t = new QTimer(this);
	connect(t, &QTimer::timeout, this, [this]() {look();});
	t->start(500);
}

// the rows as the session stands: a player in or gone, the table as it came
void xNetPlayersWin::look() {
	if (asking) return;		// a Kick's question over its own row: the window waits, as it is
	const npSyncStatus ss = np_sync_status();
	if (ss.state == NPS_OFF) {
		close();
		return;
	}
	host = (np_status().role == NP_ROLE_HOST);
	note->setText(host ? "Changes reach everyone at once" : "The host sets these");
	std::vector<netPlayer> players = who();
	bool same = (players.size() == rows.size());
	for (size_t i = 0; same && (i < rows.size()); i++) {
		const netPlayer& a = rows[i].who;
		const netPlayer& b = players[i];
		same = (a.peer == b.peer) && (a.id == b.id) && (a.slot == b.slot) && (a.role == b.role) && (a.color == b.color)
			&& (a.name == b.name) && (a.me == b.me) && (a.build == b.build);
	}
	if (!same) {
		for (row& r : rows) {
			delete r.name;
			delete r.role;
			delete r.color;
			delete r.keys;
			delete r.mouse;
			delete r.ping;
			delete r.loss;
			delete r.ver;
			delete r.kick;
		}
		rows.clear();
		int y = 1;
		for (auto& p : players) {
			row r;
			r.who = p;
			r.name = new QLabel(p.me ? QString("<b>%0</b>").arg(p.name.toHtmlEscaped()) : p.name.toHtmlEscaped());
			r.name->setTextFormat(Qt::RichText);
			r.role = net_role_box();
			// drawing for a while: Player takes it back to the game
			if (net_role_shown(p) == NET_ROLE_DRAW) r.role->insertItem(1, "Drawing", NET_ROLE_DRAW);
			r.role->setCurrentIndex(r.role->findData(net_role_shown(p)));
			r.role->setEnabled(host);
			const int id = p.id;
			r.color = net_color_button(p.color, host && (id >= 0), [this, id](int c) {if (setColor) setColor(id, c);});
			r.color->setObjectName(QString("npColor%0").arg(y));
			r.keys = new QCheckBox;
			r.mouse = new QCheckBox;
			const int slot = p.slot;
			r.role->setObjectName(QString("npRole%0").arg(y));		// for the control port's tests
			r.keys->setObjectName(QString("npKeys%0").arg(slot));
			r.mouse->setObjectName(QString("npMouse%0").arg(slot));
			grid->addWidget(r.name, y, 0);
			grid->addWidget(r.color, y, 1, Qt::AlignHCenter);
			grid->addWidget(r.role, y, 2);
			grid->addWidget(r.keys, y, 3, Qt::AlignHCenter);
			grid->addWidget(r.mouse, y, 4, Qt::AlignHCenter);
			r.ping = new QLabel;
			r.ping->setObjectName(QString("npPing%0").arg(y));
			grid->addWidget(r.ping, y, 5, Qt::AlignRight);
			r.loss = new QLabel;
			r.loss->setObjectName(QString("npLoss%0").arg(y));
			grid->addWidget(r.loss, y, 6, Qt::AlignRight);
			r.ver = net_build_label(p.build);
			r.ver->setObjectName(QString("npVersion%0").arg(y));
			grid->addWidget(r.ver, y, 7, Qt::AlignLeft);
			r.kick = new QToolButton;
			r.kick->setObjectName(QString("npKick%0").arg(y));
			r.kick->setIcon(QIcon(":/images/cancel.png"));
			r.kick->setAutoRaise(true);
			r.kick->setToolTip("Kick from the game");
			r.kick->setVisible(host && !p.me && (p.peer >= 0));
			grid->addWidget(r.kick, y, 8, Qt::AlignHCenter);
			connect(r.kick, &QToolButton::clicked, this, [this, peer = p.peer, name = p.name]() {
				// the rows stay as they are meanwhile: this button among them
				asking = true;
				net_kick(this, peer, name);
				asking = false;
			});
			// no slot: nothing of the machine to reach
			r.keys->setVisible(slot >= 0);
			r.mouse->setVisible(slot >= 0);
			y++;
			rows.push_back(r);
			const int peer = p.peer;
			QComboBox* box = r.role;
			connect(r.role, QOverload<int>::of(&QComboBox::activated), this, [this, peer, box](int i) {
				const int role = box->itemData(i).toInt();
				if (setRole && (role != NET_ROLE_DRAW)) setRole(peer, role);
			});
			auto changed = [this, slot]() {
				for (const row& q : rows) if (q.who.slot == slot) put(q);
			};
			connect(r.keys, &QCheckBox::toggled, this, changed);
			connect(r.mouse, &QCheckBox::toggled, this, changed);
		}
		adjustSize();
	}
	// the pings change all the time: the labels, not the rows; a role the host picked and
	// was refused (no slot free) goes back to the one it has
	for (size_t i = 0; i < rows.size(); i++) {
		const netPlayer& p = players[i];
		QComboBox* rb = rows[i].role;
		if (!rb->view()->isVisible() && (rb->currentData().toInt() != net_role_shown(p))) {
			rb->blockSignals(true);
			rb->setCurrentIndex(rb->findData(net_role_shown(p)));
			rb->blockSignals(false);
		}
		rows[i].ping->setText((p.ping >= 0) ? QString("%0 ms").arg(p.ping) : QString());
		// from the first pings counted on; a link with fewer shows a dash
		rows[i].loss->setText((p.loss >= 0) ? QString("%0 %").arg(p.loss) : (p.ping >= 0) ? QString("-") : QString());
	}
	npSlotRule table[NP_SLOTS];
	np_sync_table(table);
	for (row& r : rows) {
		if (r.who.slot < 0) continue;
		const npSlotRule& t = table[r.who.slot];
		QWidget* w[] = {r.keys, r.mouse};
		for (QWidget* x : w) {
			x->blockSignals(true);
			x->setEnabled(host);
		}
		r.keys->setChecked(t.keys);
		r.mouse->setChecked(t.mouse);
		for (QWidget* x : w)
			x->blockSignals(false);
	}
}

void xNetPlayersWin::put(const row& r) {
	if (!host || (r.who.slot < 0)) return;
	npSlotRule table[NP_SLOTS];
	np_sync_table(table);
	npSlotRule t = table[r.who.slot];
	t.keys = r.keys->isChecked() ? 1 : 0;
	t.mouse = r.mouse->isChecked() ? 1 : 0;
	np_sync_set_rule(r.who.slot, t);
}

static QPointer<xNetPlayersWin> playersWin;

void net_players_window(QWidget* parent, std::function<std::vector<netPlayer>()> who, std::function<void(int, int)> role,
		std::function<void(int, int)> color) {
	if (!playersWin) {
		playersWin = new xNetPlayersWin(parent, who, role, color);
		playersWin->show();
	}
	playersWin->raise();
	playersWin->activateWindow();
}

static QPointer<xNetJoinWin> joinWin;

void net_join_window(QWidget* parent) {
	if (!joinWin) {
		joinWin = new xNetJoinWin(parent);
		joinWin->show();
		joinWin->refresh();
	}
	joinWin->raise();
	joinWin->activateWindow();
}

void net_join_update(const npStatus& st) {
	if (joinWin) joinWin->look(st);
}
