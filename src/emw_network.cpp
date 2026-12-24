#include "emulwin.h"
#include "filer.h"
#include "libxpeccy/filetypes/filetypes.h"
#include "xcore/npsync.h"
#include "xcore/ownports.h"
#include "xcore/szxmount.h"

#include <algorithm>
#include <QApplication>
#include <QComboBox>
#include <QLabel>
#include <QLineEdit>
#include <QSpinBox>
#include <QTabBar>
#include <QMenu>
#include <QMenuBar>
#include <QKeyEvent>
#include <QMouseEvent>
#include <QContextMenuEvent>
#include <QHelpEvent>
#include <QToolTip>
#include <QDockWidget>
#include <QTimer>
#include <QWindow>
#include "xcore/vscalers.h"
#include <QToolButton>
#include <QPainter>
#include <QPointer>

// socket

static bool portCliOn = false;
static int portCliNum = 0;

// the command line's word for this run: on, on that port (0: the config's); -1: off
void MainWin::portCli(int port) {
	portCliOn = true;
	if (port) portCliNum = port;
}

// listen as conf.control and the command line say, or stop listening
void MainWin::portApply() {
	int port = portCliNum ? portCliNum : conf.control.port;
	if ((port < 0) || (!portCliOn && !conf.control.on)) port = 0;
	if (port == portAsked) return;		// asked, not taken: that may be the next free one
	closeServer();
	portAsked = port;
	if (port) openServer(port);
}

void MainWin::openServer(int port) {
	for (int i = 0; (i < 0x10000) && !srv.isListening(); i++) {
		const int num = (port + i) & 0xffff;
		if (!num) continue;		// any free one, by its meaning
		own_port_set(OWN_PORT_CONTROL, num);
		srv.listen(QHostAddress::LocalHost, num);
	}
	if (!srv.isListening()) {
		own_port_set(OWN_PORT_CONTROL, 0);
		shitHappens("Could not start the local server");
	} else {
		xlog(XLG_NET, XLL_INFO, "listening on port %i", srv.serverPort());
	}
}

// a client's socket goes when no command of its is running: one that opened a dialog is still
// inside the socket's own code
static void port_drop(QTcpSocket* sock) {
	if (sock->property("busy").toBool()) {
		sock->setProperty("gone", true);
	} else {
		sock->deleteLater();
	}
}

namespace {
struct xPortBusy {
	QPointer<QTcpSocket> sock;
	explicit xPortBusy(QTcpSocket* s): sock(s) {s->setProperty("busy", true);}
	~xPortBusy() {
		if (!sock) return;
		sock->setProperty("busy", false);
		if (sock->property("gone").toBool()) sock->deleteLater();
	}
};
}

void MainWin::closeServer() {
	if (srv.isListening()) {
		foreach(QTcpSocket* sock, clients) {
			sock->disconnect(this);
			sock->close();
			port_drop(sock);
		}
		clients.clear();
		srv.close();
		own_port_set(OWN_PORT_CONTROL, 0);
	}
}

#define PORT_LINE_MS	10000		// a first line begun is to end in this

void MainWin::connected() {
	QTcpSocket* sock = srv.nextPendingConnection();
	clients.append(sock);
	QTimer* late = new QTimer(sock);
	late->setObjectName("late");
	late->setSingleShot(true);
	connect(late, &QTimer::timeout, sock, [sock]() {
		xlog(XLG_NET, XLL_WARN, "control port: a line not ended, closed");
		sock->abort();
	});
	sock->write("Who's there?\n> ");
	connect(sock,SIGNAL(disconnected()),this,SLOT(disconnected()));
	connect(sock,SIGNAL(readyRead()),this,SLOT(socketRead()));
}

void MainWin::disconnected() {
	QTcpSocket* sock = (QTcpSocket*)sender();
	clients.removeAll(sock);
	port_drop(sock);
}

static char dasmbuf[256];
extern int dasmrd(int adr, void* ptr);
extern QString asm_labels(const QString&);

// A widget the port names, by object name or else class name - the one in the window in front,
// or in the modal one, first - in any window
static QWidget* port_widget(const QString& name) {
	QWidget* hit = NULL;
	foreach(QWidget* w, QApplication::allWidgets()) {
		if (!w->isVisible() || ((w->objectName() != name) && (name != w->metaObject()->className()))) continue;
		if (!hit || w->window()->isActiveWindow() || (w->window() == QApplication::activeModalWidget())) hit = w;
	}
	return hit;
}

void MainWin::socketRead() {
	// a dialog or a menu a command opens runs a nested loop, which may close the server
	QPointer<QTcpSocket> sock = qobject_cast<QTcpSocket*>(sender());
	if (!sock) return;
	xPortBusy busy(sock);
	const bool known = sock->property("known").toBool();
	QTimer* late = sock->findChild<QTimer*>("late");
	if (!known && !sock->canReadLine()) {		// who it is shows in its first line, whole
		if (sock->bytesAvailable() > 0x1000) sock->abort();
		else if (!late->isActive()) late->start(PORT_LINE_MS);
		return;
	}
	late->stop();
	QByteArray arr = sock->readAll();
	if (!known && arr.contains(" HTTP/")) {		// an HTTP request line, whatever its method
		xlog(XLG_NET, XLL_WARN, "control port: an HTTP request, closed");
		sock->abort();
		return;
	}
	QString com = QString::fromUtf8(arr.constData(), arr.size());		// by size: Qt 5 stops at a zero byte
	com = com.remove("\n");
	com = com.remove("\r");
	QStringList prm = com.split(" ",X_SkipEmptyParts);
	if (prm.size() == 0) return;
	com = prm[0];
	xMnem mnm;
	bool f;
	int adr, cnt, val;
	Computer* comp = conf.zx;
	// what changes the machine: a guest's is the host's, the host's goes to everyone
	static const QStringList writes = {"step", "setreg", "load", "asm", "poke", "memwr", "pokew", "memwrw", "memfill", "memcopy"};
	struct pokeEnd {
		bool on = false;
		~pokeEnd() {
			if (!on) return;
			np_event(NPV_POKE);
			emu_unlock();
		}
	} poked;
	if (writes.contains(com)) {
		if (np_sync_guest()) {
			sock->write("netplay: the machine is the host's\r\n");
			return;
		}
		emu_lock();		// between two cycles; the write, then its event, with no frame end between
		np_settle_host();
		poked.on = true;
	}
	// and do something with this
	if ((com == "debug") || (com == "dbg")) {
		doDebug();
	} else if (com == "closedbg") {
		emit s_debug_off();
	} else if (com == "quit") {
		frame->close();
	} else if (com == "exit") {
		sock->close();
	} else if (com == "pause") {
		pause(true, PR_PAUSE);
	} else if ((com == "cont") || (com == "unpause")) {
		pause(false, PR_PAUSE);
	} else if (com == "step") {
		emit s_step();
	} else if (com == "reset") {
		resetMachine(RES_DEFAULT);
	} else if (com == "cpu") {
		//sock->write(getCoreName(comp->cpu->type));
		sock->write(comp->cpu->core->name);
		sock->write("\n");
	} else if (com == "getreg") {
		if (prm.size() > 1) {
			val = cpu_get_reg(comp->cpu, prm[1].toUpper().toLocal8Bit().data(), &f);
			if (!f) {
				sock->write(QString::number(val, 16).toUpper().toUtf8());
				sock->write("\r\n");
			} else {
				sock->write("Wrong register name\r\n");
			}
		}
	} else if (com == "setreg") {
		rzx_rec_touch();
		if (prm.size() > 2) {
			if (!cpu_set_reg(comp->cpu, prm[1].toUpper().toLocal8Bit().data(), str_to_adr(comp, prm[2])))
				sock->write("Wrong register name\r\n");
		}
	} else if (com == "cpuregs") {
		xRegBunch rb = cpuGetRegs(comp->cpu);
		xRegister reg;
		for (cnt = 0; cnt < 32; cnt++) {
			reg = rb.regs[cnt];
			if (reg.id == REG_EOT) break;		// past it the bunch is not filled
			if (reg.id != REG_EMPTY) {
				sock->write(reg.name);
				sock->write(" : ");
				switch(reg.size) {
					case REG_BIT: sock->write(reg.value ? "1" : "0"); break;
					case REG_2: sock->write(gethexbyte(reg.value & 3).toUtf8()); break;
					case REG_BYTE: sock->write(gethexbyte(reg.value).toUtf8()); break;
					case REG_WORD: sock->write(gethexword(reg.value).toUtf8()); break;
					case REG_24: sock->write(gethex6(reg.value).toUtf8()); break;
					case REG_32: sock->write(gethexint(reg.value).toUtf8()); break;
					default: sock->write("??"); break;
				}
				sock->write("\r\n");
			}
		}
	} else if (com == "eval") {
		if (prm.size() > 1) {
			xResult xr = xEval(prm[1].toLocal8Bit().data());
			if (xr.err) {
				sock->write("Syntax error");
			} else {
				sock->write(gethexint(xr.value).toUtf8());
			}
			sock->write("\r\n");
		}
	} else if (com == "load") {
		if (prm.size() > 1) {
			emu_lock();
			szx_set_trusted(true);		// a script's file: no box to wait on
			load_file(comp, prm[1].toLocal8Bit().data(), FG_ALL, 0);
			szx_set_trusted(false);
			emu_unlock();
		}
	} else if (com == "asm") {
		rzx_rec_touch();
		// asm ADR instruction: what the listing does with one typed into it
		if (prm.size() > 2) {
			adr = str_to_adr(comp, prm[1]);
			QString src = QString(arr).trimmed().mid(com.size()).trimmed();
			src = src.mid(src.indexOf(' ') + 1).replace("#", "0x");
			char buf[16];
			cnt = cpuAsm(comp->cpu, asm_labels(src).toLocal8Bit().data(), buf, adr);
			for (int i = 0; i < cnt; i++)
				comp->hw->mwr(comp, adr + i, buf[i] & 0xff);
			sock->write(QString("%0 bytes\r\n").arg(qMax(cnt, 0)).toUtf8());
		}
	} else if ((com == "poke") || (com == "memwr")) {
		rzx_rec_touch();
		if (prm.size() > 2) {
			adr = str_to_adr(comp, prm[1]);
			val = str_to_adr(comp, prm[2]);
			comp->hw->mwr(comp, adr, val & 0xff);
		}
	} else if ((com == "pokew") || (com == "memwrw")) {
		rzx_rec_touch();
		if (prm.size() > 2) {
			adr = str_to_adr(comp, prm[1]);
			val = str_to_adr(comp, prm[2]);
			comp->hw->mwr(comp, adr, val & 0xff);
			comp->hw->mwr(comp, adr+1, (val >> 8) & 0xff);
		}
	} else if (com == "memfill") {
		rzx_rec_touch();
		if (prm.size() > 3) {
			adr = str_to_adr(comp, prm[1]);
			cnt = str_to_adr(comp, prm[2]);
			val = str_to_adr(comp, prm[3]);
			while (cnt > 0) {
				comp->hw->mwr(comp, adr, val);
				adr++;
				cnt--;
			}
		}
	} else if (com == "memcopy") {
		rzx_rec_touch();
		if (prm.size() > 3) {
			adr = str_to_adr(comp, prm[1]);
			cnt = str_to_adr(comp, prm[2]);
			val = str_to_adr(comp, prm[3]);
			qDebug() << adr << cnt << val;
			while (cnt > 0) {
				if (adr > val) {
					comp->hw->mwr(comp, val, comp->hw->mrd(comp, adr, 0));		// dst < src
					adr++;
					val++;
				} else {								// dst >= src
					comp->hw->mwr(comp, val+cnt-1, comp->hw->mrd(comp, adr+cnt-1, 0));
				}
				cnt--;
			}
		}
	} else if (com == "disasm") {
		if (prm.size() > 1) {
			adr = str_to_adr(comp, prm[1]);
			cnt = (prm.size() > 2) ? prm[2].toInt() : 1;
			// qDebug() << cnt;
			while (cnt > 0) {
				snprintf(dasmbuf, sizeof(dasmbuf), "%.6X : ", adr);
				sock->write(dasmbuf);
				mnm = cpuDisasm(comp->cpu, adr, dasmbuf, dasmrd, comp);
				sock->write(dasmbuf);
				sock->write("\r\n");
				adr += mnm.len;
				cnt--;
			}
		}
	} else if (com == "dump") {
		if (prm.size() > 1) {
			adr = str_to_adr(comp, prm[1]);
			if (prm.size() > 2) {
				cnt = prm[2].toInt();
				if (cnt < 1) {
					cnt = 16;
				} else {
					cnt <<= 4;
				}
			} else {
				cnt = 16;
			}
			while (cnt > 0) {
				snprintf(dasmbuf, sizeof(dasmbuf), "%.6X : ", adr);
				sock->write(dasmbuf);
				dasmbuf[0] = 0x00;
				do {
					snprintf(dasmbuf, sizeof(dasmbuf), "%.2X ", dasmrd(adr, comp));
					sock->write(dasmbuf);
					adr++;
					cnt--;
				} while (cnt & 15);
				sock->write("\r\n");
			}
		}
	} else if ((com == "winshot") || (com == "winshot-menus") || (com == "winshot-main")) {
		// winshot FILE: the window as painted, or the menu or dialog open over it.
		// winshot-main FILE: the window as painted, whatever is open over it.
		// winshot-menus FILE: the window with every menu open over it, where it
		// stands, and a tip up over them; the answer adds a "menu x y w h" line
		// for each menu. A path may have spaces
		QWidget* w = NULL;
		if (com == "winshot") {
			w = QApplication::activePopupWidget();
			if (!w) w = QApplication::activeModalWidget();
			if (!w && QApplication::activeWindow() && (QApplication::activeWindow() != frame))
				w = QApplication::activeWindow();		// a tool window
		}
		QPixmap pic = w ? w->grab() : QPixmap();
		// The picture is read from the framebuffer, where the last frame left
		// it, and the window rendered around it: rendering the picture widget
		// itself would clear its framebuffer.
		if (!w && glw && glw->isValid()) {	// not before the window is first shown
			const qreal r = widgetDpr(this);
			QImage img(devSize(), QImage::Format_RGBA8888);
			glw->makeCurrent();
			glBindFramebuffer(GL_FRAMEBUFFER, glw->defaultFramebufferObject());
			glPixelStorei(GL_PACK_ALIGNMENT, 4);
			glReadPixels(0, 0, img.width(), img.height(), GL_RGBA, GL_UNSIGNED_BYTE, img.bits());
			glw->doneCurrent();
			img.setDevicePixelRatio(r);
			QRect scr(mapTo(frame, QPoint(0, 0)), size());
			QRegion around = QRegion(frame->rect()).subtracted(scr);
			pic = QPixmap(frame->size() * widgetDpr(frame));
			pic.setDevicePixelRatio(widgetDpr(frame));
			pic.fill(Qt::black);
			// render() puts the region's corner at the offset; an empty region renders the lot
			if (!around.isEmpty())
				frame->render(&pic, around.boundingRect().topLeft(), around);
			QPainter pnt(&pic);
#if QT_VERSION >= QT_VERSION_CHECK(6, 9, 0)
			pnt.drawImage(scr.topLeft(), img.flipped(Qt::Vertical));
#else
			pnt.drawImage(scr.topLeft(), img.mirrored());
#endif
			if (fsBar && fsBar->isVisible())		// it is over the picture
				fsBar->render(&pnt, fsBar->pos());
			if (mbHint && mbHint->isVisible())
				mbHint->render(&pnt, mbHint->pos(), QRegion(), QWidget::DrawChildren);	// see-through: no background
			if (snowFall->isVisible())
				snowFall->render(&pnt, scr.topLeft() + snowFall->pos(), QRegion(), QWidget::DrawChildren);
			if (fsToolBox && fsToolBox->isVisible())
				fsTool->render(&pnt, fsTool->mapTo(frame, QPoint(0, 0)));
			// netplay's over the picture: a guest asks for a pause, a link lost, the wait for one
			for (QWidget* w : netOverlays())
				if (w && w->isVisible()) w->render(&pnt, scr.topLeft() + w->pos());
			// the window's own, laid out over the picture when its arrow is open
			if (toolBar->isVisible() && toolBar->geometry().intersects(scr))
				toolBar->render(&pnt, toolBar->pos());
		}
		if (pic.isNull()) pic = frame->grab();
		QString menus;
		if (com == "winshot-menus") {
			// the menus are windows of their own: each drawn where it stands, a
			// submenu after the menu it came out of, over the window they belong
			// to - a tool window such as the Debugger, or the main window
			QWidget* base = frame;
			foreach(QWidget* t, QApplication::topLevelWidgets()) {
				if ((t != frame) && t->isVisible() && !qobject_cast<QMenu*>(t) && t->isActiveWindow())
					base = t;
			}
			if (base != frame) pic = base->grab();
			QList<QMenu*> pops;
			QList<QWidget*> tips;
			foreach(QWidget* t, QApplication::topLevelWidgets()) {
				QMenu* m = qobject_cast<QMenu*>(t);
				if (m && m->isVisible()) pops.append(m);
				if (t->isVisible() && (t->inherits("QTipLabel") || (t->objectName() == "xMenuPreview"))) tips.append(t);
			}
			std::sort(pops.begin(), pops.end(), [](QMenu* a, QMenu* b) {return a->x() < b->x();});
			QRect all(QPoint(0, 0), base->size());
			foreach(QMenu* m, pops)
				all |= QRect(base->mapFromGlobal(m->mapToGlobal(QPoint(0, 0))), m->size());
			foreach(QWidget* t, tips)
				all |= QRect(base->mapFromGlobal(t->mapToGlobal(QPoint(0, 0))), t->size());
			const qreal r = widgetDpr(base);
			QPixmap out(all.size() * r);
			out.setDevicePixelRatio(r);
			out.fill(Qt::transparent);
			QPainter pnt(&out);
			pnt.drawPixmap(-all.topLeft(), pic);
			foreach(QMenu* m, pops) {
				QRect rc(base->mapFromGlobal(m->mapToGlobal(QPoint(0, 0))), m->size());
				pnt.drawPixmap(rc.topLeft() - all.topLeft(), m->grab());
				menus += QString("menu %0 %1 %2 %3\r\n").arg(rc.x() - all.x()).arg(rc.y() - all.y()).arg(rc.width()).arg(rc.height());
			}
			foreach(QWidget* t, tips)
				pnt.drawPixmap(base->mapFromGlobal(t->mapToGlobal(QPoint(0, 0))) - all.topLeft(), t->grab());
			pnt.end();
			pic = out;
		}
		QString path = QString(arr).trimmed().mid(com.size()).trimmed();
		if (!path.isEmpty() && pic.save(path)) {
			// where it is, in the coordinates click takes
			QRect rc((w ? w : frame)->geometry());
			rc.moveTopLeft(frame->mapFromGlobal(w ? w->mapToGlobal(QPoint(0, 0)) : frame->mapToGlobal(QPoint(0, 0))));
			sock->write(QString("ok %0 %1 %2 %3\r\n").arg(rc.x()).arg(rc.y()).arg(rc.width()).arg(rc.height()).toUtf8());
			sock->write(menus.toUtf8());
		} else {
			sock->write("failed\r\n");
		}
	} else if ((com == "open-menu") || (com == "menu-action")) {
		// open-menu Machine/Reset: a menu bar menu and its submenus, opened as a
		// click opens them but without the click's wait for the menu to close, so
		// winshot-menus can be asked next. @picture/Machine starts from the menu
		// over the picture, @tbTool from the menu of the tool button of that name.
		// menu-action Machine/Pause: what picking that item does, without opening
		// anything - the answer comes first, a dialog it opens after it
		QStringList names = QString(arr).trimmed().mid(com.size()).trimmed().split('/', X_SkipEmptyParts);
		const bool pick = (com == "menu-action");
		menuPick = pick;		// its aboutToShow opens no menu, none will close: no menu pause
		struct Unpick {bool& on; ~Unpick() {on = false;}} unpick{menuPick};
		auto plain = [](QString t) {return t.remove('&').section('\t', 0, 0).trimmed();};
		QMenu* menu = NULL;
		QPoint at;
		if (names.isEmpty()) {
		} else if (names[0] == "@picture") {
			menu = userMenu;
			at = mapToGlobal(QPoint(width() / 4, height() / 5));
		} else if (names[0].startsWith("@")) {
			foreach(QWidget* w, QApplication::allWidgets()) {
				if (w->objectName() != names[0].mid(1)) continue;
				QToolButton* tb = qobject_cast<QToolButton*>(w);
				if (tb && tb->menu()) {
					menu = tb->menu();
					at = tb->mapToGlobal(QPoint(0, tb->height()));
					break;
				}
				// a button that lists its own actions rather than a menu: those
				// can be picked, not opened
				QAction* own = NULL;
				foreach(QAction* a, w->actions())
					if ((names.size() == 2) && (plain(a->text()) == names[1])) own = a;
				if (own && pick) {
					sock->write("ok\r\n");
					QTimer::singleShot(0, own, &QAction::trigger);
					if (sock->isOpen()) sock->write("> ");
					return;
				}
			}
		} else {
			QMenuBar* bar = frame->menuBar();
			foreach(QAction* a, bar->actions()) {
				if (a->menu() && (plain(a->text()) == names[0])) {
					menu = a->menu();
					at = bar->mapToGlobal(bar->actionGeometry(a).bottomLeft());
					break;
				}
			}
		}
		if (menu) {
			if (pick) emit menu->aboutToShow();		// some are filled only then
			else menu->popup(at);
		}
		QAction* hit = NULL;
		for (int i = 1; menu && (i < names.size()); i++) {
			hit = NULL;
			foreach(QAction* a, menu->actions())
				if (plain(a->text()) == names[i]) hit = a;
			if (!pick) menu->setActiveAction(hit);
			if (!hit) {
				menu = NULL;
			} else if (hit->menu()) {
				if (pick) {
					emit hit->menu()->aboutToShow();
				} else {
					hit->menu()->popup(menu->mapToGlobal(menu->actionGeometry(hit).topRight()));
				}
				menu = hit->menu();
			}
		}
		if (pick && menu && hit && !hit->menu()) {
			sock->write("ok\r\n");
			QTimer::singleShot(0, hit, &QAction::trigger);
		} else if (pick) {
			sock->write("no such item\r\n");
		} else {
			sock->write(menu ? "ok\r\n" : "no such menu\r\n");
		}
	} else if (com == "show-panel") {
		// show-panel NAME: a panel of a window - a dock, by object name or title -
		// brought to the front of the tabs it shares its place with
		QString name = QString(arr).trimmed().mid(com.size()).trimmed();
		QDockWidget* hit = NULL;
		foreach(QWidget* w, QApplication::allWidgets()) {
			QDockWidget* d = qobject_cast<QDockWidget*>(w);
			if (d && !name.isEmpty() && ((d->objectName() == name) || (d->windowTitle() == name))) {
				hit = d;
				break;
			}
		}
		if (hit) {
			hit->show();
			hit->raise();
		}
		sock->write(hit ? "ok\r\n" : "nothing\r\n");
	} else if (com == "move") {
		// move X Y: the pointer seen at a point of the window, buttons up
		if (prm.size() > 2) {
			const QPoint at(prm[1].toInt(), prm[2].toInt());
			QPoint gp = frame->mapToGlobal(at);
			QWidget* w = frame->childAt(at);		// this window's, as drag
			if (w) {
				QMouseEvent mev(QEvent::MouseMove, w->mapFromGlobal(gp), gp, Qt::NoButton, Qt::NoButton, Qt::NoModifier);
				QApplication::sendEvent(w, &mev);
			}
			sock->write(w ? w->metaObject()->className() : "nothing");
			sock->write("\r\n");
		}
	} else if (com == "drag") {
		// drag [NAME] X1 Y1 X2 Y2 ... [hold]: the left button down at the first point of the
		// window - or of a widget by NAME, in any window (click-widget's) - through the others,
		// up at the last (hold: still down there)
		const bool hold = (prm.last() == "hold");
		bool num = false;
		prm.value(1).toInt(&num);
		QPointer<QWidget> on = num ? NULL : port_widget(prm.value(1));
		const int first = num ? 1 : 2;
		const int n = (num || on) ? (prm.size() - first - (hold ? 1 : 0)) / 2 : 0;
		QPointer<QWidget> w;
		QPoint gp;
		for (int i = 0; i < n; i++) {
			const QPoint at(prm[first + 2 * i].toInt(), prm[first + 1 + 2 * i].toInt());
			// this window's own widget there, whatever window is over it (copies side by side)
			if (!i) w = on ? on.data() : frame->childAt(at);
			if (!w) break;
			gp = on ? w->mapToGlobal(at) : frame->mapToGlobal(at);
			QMouseEvent mev(i ? QEvent::MouseMove : QEvent::MouseButtonPress, w->mapFromGlobal(gp), gp,
				i ? Qt::NoButton : Qt::LeftButton, Qt::LeftButton, Qt::NoModifier);
			QApplication::sendEvent(w, &mev);
		}
		if (w && !hold) {
			QMouseEvent rls(QEvent::MouseButtonRelease, w->mapFromGlobal(gp), gp, Qt::LeftButton, Qt::NoButton, Qt::NoModifier);
			QApplication::sendEvent(w, &rls);
		}
		sock->write(w ? w->metaObject()->className() : "nothing");
		sock->write("\r\n");
	} else if (com == "tip") {
		// tip X Y TITLE: the tip a resting mouse gets at winshot's X Y (Qt sends it only
		// to the active window, which a hidden desktop never has); answers it or nothing.
		// TITLE @menu: the open menu at the main window's X Y, as click counts them
		QString name = prm.mid(3).join(" ");
		QWidget* win = NULL;
		if ((name == "@menu") && (prm.size() > 3)) {
			// by geometry: the window system finds nothing on a hidden desktop; the
			// submenu open last is over the others
			QPoint gp = frame->mapToGlobal(QPoint(prm[1].toInt(), prm[2].toInt()));
			QWidget* top = QApplication::activePopupWidget();
			if (qobject_cast<QMenu*>(top) && top->geometry().contains(gp)) win = top;
			foreach(QWidget* t, QApplication::topLevelWidgets()) {
				if (!win && qobject_cast<QMenu*>(t) && t->isVisible() && t->geometry().contains(gp)) win = t;
			}
			if (win) {
				prm[1] = QString::number(win->mapFromGlobal(gp).x());
				prm[2] = QString::number(win->mapFromGlobal(gp).y());
			}
		}
		foreach(QWidget* w, QApplication::topLevelWidgets()) {
			if (!win && w->isVisible() && !name.isEmpty() && w->windowTitle().startsWith(name)) {
				win = w;
				break;
			}
		}
		if (win && (prm.size() > 3)) {
			QPoint pos(prm[1].toInt(), prm[2].toInt());
			QWidget* at = win->childAt(pos);
			if (!at) at = win;
			// a tip from before goes at once: hideText lets it linger
			foreach(QWidget* w, QApplication::topLevelWidgets())
				if (w->isVisible() && w->inherits("QTipLabel")) w->hide();
			QHelpEvent hev(QEvent::ToolTip, at->mapFrom(win, pos), win->mapToGlobal(pos));
			QApplication::sendEvent(at, &hev);
			QString txt = QToolTip::isVisible() ? QToolTip::text() : QString("nothing");
			foreach(QWidget* w, QApplication::topLevelWidgets()) {
				QLabel* pv = qobject_cast<QLabel*>(w);		// a menu's own tip (xMenu)
				if (pv && pv->isVisible() && (pv->objectName() == "xMenuPreview")) txt = pv->text();
			}
			sock->write(QString("%0 %1\r\n").arg(at->metaObject()->className(), txt.remove('\n')).toUtf8());
		} else {
			sock->write("nothing\r\n");
		}
	} else if (com == "click") {
		// click X Y [right|double]: at a point of the window, whatever is there
		if (prm.size() > 2) {
			QPoint gp = frame->mapToGlobal(QPoint(prm[1].toInt(), prm[2].toInt()));
			Qt::MouseButton btn = ((prm.size() > 3) && (prm[3] == "right")) ? Qt::RightButton : Qt::LeftButton;
			// a dialog or a menu the click opens runs its own loop, which may delete the widget
			QPointer<QWidget> w = QApplication::widgetAt(gp);
			QByteArray name("nothing");
			if (w) {
				QMouseEvent prs(QEvent::MouseButtonPress, w->mapFromGlobal(gp), gp, btn, btn, Qt::NoModifier);
				QApplication::sendEvent(w, &prs);
				w = QApplication::widgetAt(gp);		// the press may have put a menu there
				if (w) {
					name = w->metaObject()->className();
					QMouseEvent rls(QEvent::MouseButtonRelease, w->mapFromGlobal(gp), gp, btn, Qt::NoButton, Qt::NoModifier);
					QApplication::sendEvent(w, &rls);
					if (w && (btn == Qt::RightButton)) {	// the window system makes this one of a real click
						QContextMenuEvent cme(QContextMenuEvent::Mouse, w->mapFromGlobal(gp), gp);
						QApplication::sendEvent(w, &cme);
					}
					if (w && (prm.size() > 3) && (prm[3] == "double")) {	// click X Y double: the second press as Qt gives it
						QMouseEvent dbl(QEvent::MouseButtonDblClick, w->mapFromGlobal(gp), gp, btn, btn, Qt::NoModifier);
						QApplication::sendEvent(w, &dbl);
						if (w) {
							QMouseEvent rls2(QEvent::MouseButtonRelease, w->mapFromGlobal(gp), gp, btn, Qt::NoButton, Qt::NoModifier);
							QApplication::sendEvent(w, &rls2);
						}
					}
				}
			}
			if (sock) {
				sock->write(name);
				sock->write("\r\n");
			}
		}
	} else if (com == "wheel") {
		// wheel X Y STEPS [alt|ctrl|shift]: up for STEPS above 0 (a posted one goes where the
		// real pointer is); Qt's names - on macOS ctrl is Cmd
		if (prm.size() > 3) {
			QPoint gp = frame->mapToGlobal(QPoint(prm[1].toInt(), prm[2].toInt()));
			Qt::KeyboardModifiers mods = Qt::NoModifier;
			if (prm.size() > 4) {
				if (prm[4] == "alt") mods = Qt::AltModifier;
				else if (prm[4] == "ctrl") mods = Qt::ControlModifier;
				else if (prm[4] == "shift") mods = Qt::ShiftModifier;
			}
			QWidget* w = QApplication::widgetAt(gp);
			QByteArray name("nothing");
			if (w) {
				name = w->metaObject()->className();
				QWheelEvent whl(QPointF(w->mapFromGlobal(gp)), QPointF(gp), QPoint(), QPoint(0, 120 * prm[3].toInt()),
					Qt::NoButton, mods, Qt::NoScrollPhase, false);
				QApplication::sendEvent(w, &whl);
			}
			if (sock) {
				sock->write(name);
				sock->write("\r\n");
			}
		}
	} else if (com == "click-widget") {
		// click-widget NAME DX DY [right|shift]: at that point of a widget, by object name or
		// else class name - the one in the window in front first - wherever the window is;
		// shift: a left click with Shift held
		QWidget* hit = (prm.size() > 3) ? port_widget(prm[1]) : NULL;
		if (hit) {
			QPoint pos(prm[2].toInt(), prm[3].toInt());
			QPoint gp = hit->mapToGlobal(pos);
			// what is under that point takes it, as with a real mouse
			QWidget* in = hit->childAt(pos);
			if (in) {
				pos = in->mapFrom(hit, pos);
				hit = in;
			}
			Qt::MouseButton btn = ((prm.size() > 4) && (prm[4] == "right")) ? Qt::RightButton : Qt::LeftButton;
			Qt::KeyboardModifiers mod = ((prm.size() > 4) && (prm[4] == "shift")) ? Qt::ShiftModifier : Qt::NoModifier;
			sock->write(QString("%0\r\n").arg(hit->metaObject()->className()).toUtf8());
			sock->flush();		// a menu or a dialog the click opens holds the rest
			QPointer<QWidget> to(hit);	// the press or the release may delete it in a nested loop
			QMouseEvent prs(QEvent::MouseButtonPress, pos, gp, btn, btn, mod);
			QApplication::sendEvent(to, &prs);
			if (to) {
				QMouseEvent rls(QEvent::MouseButtonRelease, pos, gp, btn, Qt::NoButton, mod);
				QApplication::sendEvent(to, &rls);
			}
			if (to && (btn == Qt::RightButton)) {
				QContextMenuEvent cme(QContextMenuEvent::Mouse, pos, gp);
				QApplication::sendEvent(to, &cme);
			}
		} else {
			sock->write("nothing\r\n");
		}
	} else if (com == "pick") {
		// pick NAME TEXT: a list's item picked as the user picks it (its activated goes out,
		// which set-value's change does not send), by object name - the window in front first
		QComboBox* hit = NULL;
		foreach(QWidget* w, QApplication::allWidgets()) {
			QComboBox* cb = qobject_cast<QComboBox*>(w);
			if (!cb || !cb->isVisible() || !cb->isEnabled() || (cb->objectName() != prm.value(1))) continue;
			if (!hit || cb->window()->isActiveWindow()) hit = cb;
		}
		const QString val = QString(arr).trimmed().mid(com.size()).trimmed().mid(prm.value(1).size()).trimmed();
		const int idx = hit ? hit->findText(val) : -1;
		if (idx >= 0) {
			hit->setCurrentIndex(idx);
			emit hit->activated(idx);
		}
		sock->write((idx >= 0) ? "ok\r\n" : "nothing\r\n");
	} else if (com == "set-value") {
		// set-value NAME VALUE: a field filled in, by object name - the one in the window
		// in front first. A hex field takes hex, a spin box a number, a list the text of
		// an item (an editable one any text), a tab bar the text of a tab, a box to tick 1 or 0,
		// a slider its position, a line the rest of the command, spaces and all
		QWidget* hit = port_widget(prm.value(1));
		QString val = QString(arr).trimmed().mid(com.size()).trimmed().mid(prm.value(1).size()).trimmed();
		bool ok = (hit != NULL);
		if (xHexSpin* hs = qobject_cast<xHexSpin*>(hit)) {
			hs->setValue(val.toInt(&ok, 16));
		} else if (QSpinBox* sb = qobject_cast<QSpinBox*>(hit)) {
			sb->setValue(val.toInt(&ok));
		} else if (QComboBox* cb = qobject_cast<QComboBox*>(hit)) {
			int idx = cb->findText(val);
			// a two-part item by its name, where the list takes no text of its own
			if ((idx < 0) && !cb->isEditable())
				idx = cb->findText(val + detail_sep, Qt::MatchStartsWith | Qt::MatchCaseSensitive);
			ok = (idx >= 0) || cb->isEditable();
			if (idx >= 0) cb->setCurrentIndex(idx);
			else if (ok) cb->setEditText(val);		// an editable list takes any text
		} else if (QTabBar* tb = qobject_cast<QTabBar*>(hit)) {
			int idx = -1;
			for (int i = 0; i < tb->count(); i++)
				if (tb->tabText(i) == val) idx = i;
			ok = (idx >= 0);
			if (ok) tb->setCurrentIndex(idx);
		} else if (QAbstractSlider* sl = qobject_cast<QAbstractSlider*>(hit)) {
			const int pos = val.toInt(&ok);
			if (ok) sl->setValue(pos);
		} else if (QAbstractButton* ab = qobject_cast<QAbstractButton*>(hit)) {
			ab->setChecked(val == "1");
		} else if (QLineEdit* le = qobject_cast<QLineEdit*>(hit)) {
			le->setText(val);
		} else {
			ok = false;
		}
		sock->write(ok ? "ok\r\n" : "nothing\r\n");
	} else if (com == "type") {
		// type NAME TEXT: keys typed into a widget, by object name or else class name - the
		// one in the window in front first - as its own key events, so it reacts as to
		// typing; \n is Enter
		QWidget* hit = port_widget(prm.value(1));
		QString txt = QString(arr).trimmed().mid(com.size()).trimmed().mid(prm.value(1).size()).trimmed();
		txt.replace("\\n", "\n");
		if (hit) {
			hit->setFocus();
			foreach(QChar ch, txt) {
				// to whatever has the focus in that window now: Enter may have moved it
				QWidget* to = hit->window()->focusWidget();
				if (!to) to = hit;
				bool enter = (ch == '\n');
				int key = enter ? Qt::Key_Return : ch.toUpper().unicode();
				QString text = enter ? QString("\r") : QString(ch);
				QKeyEvent prs(QEvent::KeyPress, key, Qt::NoModifier, text);
				QApplication::sendEvent(to, &prs);
				QKeyEvent rls(QEvent::KeyRelease, key, Qt::NoModifier, text);
				QApplication::sendEvent(to, &rls);
			}
		}
		sock->write(hit ? "ok\r\n" : "nothing\r\n");
	} else if (com == "run-action") {
		// run-action key.options: what a main window hotkey does, by its config name
		xShortcut* cut = (prm.size() > 1) ? find_shortcut_name(prm[1].toUtf8().constData()) : NULL;
		if (cut && (cut->grp & SCG_MAIN)) {
			// the action may open a modal window and not come back until it is closed
			sock->write("ok\r\n");
			sock->flush();
			xkey_press(cut->id, true);
			xcut_release(cut->id);
		} else {
			sock->write("unknown action\r\n");
		}
	} else if (com == "activate-window") {
		// activate-window TITLE: a window of the program brought to the front, by the
		// start of its title, object name or class - shown is not always in front
		QString name = QString(arr).trimmed().mid(com.size()).trimmed();
		QWidget* hit = NULL;
		foreach(QWidget* w, QApplication::topLevelWidgets()) {
			if (w->isVisible() && !name.isEmpty() && (w->windowTitle().startsWith(name)
					|| (w->objectName() == name) || (name == w->metaObject()->className()))) {
				hit = w;
				break;
			}
		}
		if (hit) {
			hit->raise();
			hit->activateWindow();
		}
		sock->write(hit ? "ok\r\n" : "nothing\r\n");
	} else if ((com == "widget-rect") || (com == "widget-list")) {
		// widget-rect NAME: a visible widget, by object name or else class name, as
		// "x y w h" in the coordinates of its window - the ones winshot pictures have;
		// one in the window winshot takes comes first.
		// widget-list [WINDOW]: every visible named widget of that window (or of the
		// window with this object name), one "name class x y w h" a line
		QString name = prm.value(1);
		QWidget* top = QApplication::activePopupWidget();
		if (!top) top = QApplication::activeModalWidget();
		if (!top) top = QApplication::activeWindow();
		if (!top) top = frame;
		auto line = [](QWidget* w) {
			QRect rc(w->mapTo(w->window(), QPoint(0, 0)), w->size());
			return QString("%0 %1 %2 %3").arg(rc.x()).arg(rc.y()).arg(rc.width()).arg(rc.height());
		};
		QWidget* hit = NULL;
		QString list;
		foreach(QWidget* w, QApplication::allWidgets()) {
			if (!w->isVisible()) continue;
			if (com == "widget-list") {
				if (w->objectName().isEmpty() || w->objectName().startsWith("qt_")) continue;
				if (name.isEmpty() ? (w->window() != top) : (w->window()->objectName() != name)) continue;
				list += QString("%0 %1 %2\r\n").arg(w->objectName(), w->metaObject()->className(), line(w));
			} else if ((w->objectName() == name) || (name == w->metaObject()->className())) {
				if (!hit || (w->window() == top)) hit = w;
				if (w->window() == top) break;
			}
		}
		if (hit) list = line(hit) + "\r\n";
		sock->write(list.isEmpty() ? "nothing\r\n" : list.toUtf8());
	} else if (com == "shader-info") {
		// shader-info: the shader's chain as built - each pass, its target, cached or
		// compiled and in how long, the parameters, the last load's errors
		sock->write(glw ? chain.info().toUtf8() : QByteArray("no OpenGL\r\n"));
	} else if (com == "display-looks") {
		// display-looks: the Display list as it stands - title | file | preset, the
		// chosen look with a star, the knobs it has turned after it
		const xLook cur = look_current();
		QString out;
		foreach(const xLook& lk, look_list()) {
			out += QString("%1 %2 | %3 | %4").arg((lk == cur) ? "*" : " ", lk.title, lk.file, lk.preset);
			if (lk == cur) {
				foreach(const xShdValue& v, look_values(lk))
					out += QString(" | %1 %2").arg(v.name).arg(v.value);
			}
			out += "\r\n";
		}
		sock->write(out.toUtf8());
	} else if (com == "shader-param") {
		// shader-param NAME [VALUE]: a parameter of the loaded shader, read or set
		if (prm.size() < 2) {
			sock->write("shader-param NAME [VALUE]\r\n");
		} else {
			bool found = (prm.size() < 3) || chain.setParam(prm[1], prm[2].toFloat());
			QString out = "no such parameter\r\n";
			for (const xShdParam& sp : chain.params()) {
				if (!found || (sp.name != prm[1])) continue;
				out = QString("%0 = %1 (%2 .. %3)\r\n").arg(sp.name).arg(sp.value).arg(sp.min).arg(sp.max);
			}
			sock->write(out.toUtf8());
		}
	} else if (com == "bezel-light") {
		// bezel-light SECONDS|run: the hexagons' running light held at that time (shots that
		// repeat), or running again
		bool ok = (prm.size() > 1);
		if (ok && (prm[1] == "run")) {
			backHold = -1;
		} else if (ok) {
			const double t = prm[1].toDouble(&ok);
			if (ok && (t >= 0)) backHold = t;
			else ok = false;
		}
		if (ok) presentFrame();
		sock->write(ok ? "ok\r\n" : "nothing\r\n");
	} else if (com == "gpu-time") {
		// gpu-time [on|off]: GPU time of each pass, the picture and the side fill, a
		// mean of about 60 paints. Timed only while on
		if (prm.size() > 1) {
			gpuAsked = (prm[1] == "on");
			// off while a sheet of knobs shows the times leaves them running for it
			if (gpuAsked || (conf.vid.shdTiming <= 0)) chain.timing(gpuAsked);
		}
		sock->write(chain.timeReport().toUtf8());
	} else if (com == "message") {
		// message TEXT: said over the picture
		setMessage(prm.mid(1).join(" "));
	} else if (com == "messages") {
		// messages: what is over the picture now, and the console's lines
		sock->write(osdLog.report().toUtf8());
	} else if (com == "uistate") {
		// uistate: what holds the input and where the picture goes - the modal window,
		// the popup, the grabs, the window's state, the crop and the draw rectangle
		auto wname = [](QWidget* w) {
			if (!w) return QString("none");
			QRect g = w->geometry();
			return QString("%0 \"%1\" %2,%3 %4x%5%6%7").arg(w->metaObject()->className(), w->windowTitle())
				.arg(g.x()).arg(g.y()).arg(g.width()).arg(g.height())
				.arg(w->isVisible() ? "" : " hidden").arg(w->isModal() ? " modal" : "");
		};
		QString out;
		out += QString("fps: %0\r\n").arg(conf.vid.curfps, 0, 'f', 1);
		out += QString("paints: %0, longest gap %1 ms\r\n").arg(paintCount).arg(paintGapMax / 1e6, 0, 'f', 1);
		paintGapMax = 0;
		out += QString("modal: %0\r\n").arg(wname(QApplication::activeModalWidget()));
		out += QString("popup: %0\r\n").arg(wname(QApplication::activePopupWidget()));
		out += QString("active: %0\r\n").arg(wname(QApplication::activeWindow()));
		out += QString("focus: %0\r\n").arg(wname(QApplication::focusWidget()));
		out += QString("kbgrab: %0\r\n").arg(wname(QWidget::keyboardGrabber()));
		out += QString("mgrab: %0\r\n").arg(wname(QWidget::mouseGrabber()));
		QWindow* win = frame->windowHandle();
		out += QString("frame: state %0 qwindow %1 fullscreen %2 geo %3,%4 %5x%6 picture %7x%8\r\n")
			.arg(int(frame->windowState()), 0, 16).arg(win ? int(win->windowStates()) : -1, 0, 16)
			.arg(frame->isFullScreen() ? 1 : 0).arg(frame->x()).arg(frame->y())
			.arg(frame->width()).arg(frame->height()).arg(width()).arg(height());
		out += QString("conf: fullScreen %0 keepRatio %1 scale %2 border %3 lowLatency %4 fsTall %5 pause %6\r\n")
			.arg(conf.vid.fullScreen).arg(conf.vid.keepRatio).arg(conf.vid.scale).arg(conf.vid.border)
			.arg(conf.vid.lowLatency).arg(fsTall).arg(conf.emu.pause, 0, 16);
		// the client area on the screen, the frame's own flags and the places kept
		const QRect cg = frame->geometry();
		const QRect br = conf.win.blRect;
		out += QString("window: borderless %0 frameless %1 maximized %2 client %3,%4 %5x%6 blRect %7,%8 %9x%10 winpos %11,%12 winsize %13x%14 cursor %15\r\n")
			.arg(conf.win.borderless).arg(frame->windowFlags().testFlag(Qt::FramelessWindowHint) ? 1 : 0)
			.arg(conf.vid.maximized).arg(cg.x()).arg(cg.y()).arg(cg.width()).arg(cg.height())
			.arg(br.x()).arg(br.y()).arg(br.width()).arg(br.height())
			.arg(conf.xpos).arg(conf.ypos).arg(conf.wsizeX).arg(conf.wsizeY).arg(int(cursor().shape()));
		Video* vid = comp->vid;
		out += QString("crop: vsze %0x%1 lcut %2,%3 rcut %4,%5 full %6x%7 brdmode %8\r\n")
			.arg(vid->vsze.x).arg(vid->vsze.y).arg(vid->lcut.x).arg(vid->lcut.y)
			.arg(vid->rcut.x).arg(vid->rcut.y).arg(vid->full.x).arg(vid->full.y).arg(vid->brdmode);
		out += QString("draw: %0,%1 %2x%3 zoom %4\r\n").arg(drawX).arg(drawY).arg(drawW).arg(drawH).arg(drawZoom);
		out += QString("drawdev: %0,%1 %2x%3 dpr %4 intScale %5\r\n").arg(drawPX).arg(drawPY).arg(drawPW).arg(drawPH)
			.arg(drawDpr).arg(conf.vid.intScale);
		out += QString("pointer: hidden %0 shape %1 idle %2 mode %3\r\n").arg(ptrHidden ? 1 : 0)
			.arg(int(cursor().shape())).arg(ptrIdle.isActive() ? 1 : 0).arg(conf.win.ptrHide ? 1 : 0);
		out += QString("fsbar: %0 fstool: %1\r\n").arg(fsBar && fsBar->isVisible() ? 1 : 0).arg(fsToolBox && fsToolBox->isVisible() ? 1 : 0);
		// the size the icons are drawn at, and the one set (0 = Auto)
		out += QString("toolbar: icons %0 set %1 fstool %2\r\n").arg(toolBar->iconSize().width()).arg(conf.win.tbIcons)
			.arg(fsTool ? fsTool->iconSize().width() : 0);
		foreach(QWidget* w, QApplication::topLevelWidgets()) {
			if (!w->isVisible()) continue;
			out += QString("top: %0 type %1\r\n").arg(wname(w)).arg(int(w->windowType()), 0, 16);
		}
		sock->write(out.toUtf8());
	} else if (!known) {
		// the first thing it sent is no command: not a client of this port, nothing more is read
		xlog(XLG_NET, XLL_WARN, "control port: a connection that does not start with a command, closed");
		sock->abort();
		return;
	} else {
		sock->write("Unrecognized command\r\n");
	}
	if (!sock) return;
	sock->setProperty("known", true);
	if (sock->isOpen())
		sock->write("> ");
}

