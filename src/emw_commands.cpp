// The commands the Console, the control port and scripts take, and the settings by name (convars.h)

#include "convars.h"
#include "emulwin.h"
#include "filer.h"

#include <QCoreApplication>
#include <QDir>
#include <QElapsedTimer>
#include <QEventLoop>
#include <QFile>
#include <QFileInfo>
#include <QTimer>
#include <algorithm>
#include <cmath>

#include "libxpeccy/filetypes/filetypes.h"
#include "libxpeccy/xlog.h"
#include "xcore/arcpath.h"
#include "xcore/buildinfo.h"
#include "xcore/dezog.h"
#include "xcore/log.h"
#include "xcore/npsync.h"
#include "xcore/press.h"
#include "xcore/sound.h"
#include "xcore/szxmount.h"
#include "xcore/vscalers.h"
#include "xgui/xgui.h"

extern int dasmrd(int adr, void* ptr);
extern QString asm_labels(const QString&);

#define EXEC_DEPTH	8		// scripts called by scripts
#define EXEC_SIZE	0x100000
#define EXEC_LINES	10000		// for one command, the scripts its scripts run included
#define EXEC_MB		4		// ...and their size
#define MOUNT_WAIT_MS	30000
#define START_MS	3000		// images named at the start are in by then
#define PORT_SAVE_MS	500		// a program at the port sets many at once: one save for them
#define RUN_MAX		100000		// frames of one run
#define CON_ROWS	500		// what one command may fill the Console with
#define LIST_VALUES	24		// more names found than this: no values beside them

struct xCmdCall {
	MainWin* win;
	Computer* comp;
	QString name;			// the table's, whatever was typed
	QStringList prm;		// [0] is the name
	QString rest;			// all after the name, as typed
	int from;			// CMD_*
	const xCmdPut& put;

	void say(const QString& text) const {put(text, OSDL_ANSWER);}
	void hint(const QString& text) const {put(text, OSDL_HINT);}
	void fail(const QString& text) const {put(text, OSDL_ERROR);}
	void unknown() const {fail(QString("%0: no such command or setting").arg(name));}
	bool guest() const {
		if (np_sync_guest()) fail("Only the host can do that");
		return np_sync_guest();
	}
	// bare numbers: the port has always taken them as hex, the Console reads them as the Debugger does
	int adr(int i) const {return str_to_adr(comp, prm[i], from != CMD_PORT);}
	// an address or a byte typed wrong changes nothing; the port's own went on with -1, and does
	bool read(int i, int* res) const {
		*res = adr(i);
		if ((from == CMD_PORT) || (*res >= 0)) return true;
		bool hex = false;
		prm[i].toUInt(&hex, 16);		// as in the Debugger, no sign is decimal
		fail(hex ? QString("%0: a hex number is #%0").arg(prm[i]) : QString("%0: not a number, a label or .REGISTER").arg(prm[i]));
		return false;
	}
	int rows(int n) const {return (from == CMD_PORT) ? n : std::min(n, CON_ROWS);}
};

enum {
	CMF_WRITE = 1,		// changes the machine: not a guest's, sent to the guests of a host
	CMF_OLD = 2,		// the port's since long: too few words are passed over there
	CMF_HIDDEN = 4,		// not in help and Tab
	CMF_TEXT = 8,		// what follows is typed as it is, whatever the keyboard's layout
	CMF_RUNS = 16,		// CMF_WRITE that only runs the machine: an RZX recording goes on
	CMF_COMMA = 32		// a comma parts its words too, as in BASIC: poke 32768,5
};

struct xCommand {
	const char* name;
	const char* old;	// another name
	const char* args;
	const char* help;
	int least;		// words it needs
	int flags;
	void (*run)(const xCmdCall&);
};

struct xCommands {
	static const std::vector<xCommand>& all();
	static const xCommand* find(const QString& name);

	static void cpuregs(const xCmdCall& c);
	static void eval(const xCmdCall& c);
	static void assemble(const xCmdCall& c);
	static void memcopy(const xCmdCall& c);
	static void disasm(const xCmdCall& c);
	static void dump(const xCmdCall& c);
	static bool allowed(const xCmdCall& c, QString* path);
	static void open(const xCmdCall& c);
	static void machine(const xCmdCall& c);
	static void turbo(const xCmdCall& c);
	static void overclock(const xCmdCall& c);
	static void toggle(const xCmdCall& c);
	static void press(const xCmdCall& c);
	static void release(const xCmdCall& c);
	static void run(const xCmdCall& c);
	static void exec(const xCmdCall& c);
	static void help(const xCmdCall& c);
	static void info(const xCmdCall& c);
	static void names(const xCmdCall& c);

	static void setting(const xCmdCall& c, const xConVar& v, const QString& val);
	static bool action(const xCmdCall& c, const xShortcut* cut);
};

// ------------------------------------------------------- the hotkeys' actions

// names of config.conf that read badly without "key."
static const struct {
	const char* key;
	const char* name;
} actNames[] = {
	{"debuger", "debugger"}, {"load", "open"}, {"keywin", "keyboard"}, {"speed.up", "overclock.up"},
	{"speed.down", "overclock.down"}, {"noflick", "antiflicker"}, {"smalltext", "crisptext"}
};

static QString act_name(const xShortcut* cut) {
	const QString key = QString(cut->name).mid(4);
	for (const auto& a : actNames)
		if (key == a.key) return a.name;
	return key;
}

static QList<const xShortcut*> act_all() {
	QList<const xShortcut*> res;
	for (const xShortcut* cut = shortcut_tab(); cut->id >= 0; cut++)
		if (cut->grp & SCG_MAIN) res << cut;
	return res;
}

static const xShortcut* act_find(const QString& name) {
	const bool whole = name.startsWith("key.", Qt::CaseInsensitive);
	const QString bare = whole ? name.mid(4) : name;
	for (const xShortcut* cut : act_all()) {
		if (!act_name(cut).compare(bare, Qt::CaseInsensitive)) return cut;
		if (!QString(cut->name).mid(4).compare(bare, Qt::CaseInsensitive)) return cut;
	}
	return nullptr;
}

// ---------------------------------------------------------------- the machine

void xCommands::cpuregs(const xCmdCall& c) {
	const xRegBunch rb = cpuGetRegs(c.comp->cpu);
	for (int i = 0; i < 32; i++) {
		const xRegister& reg = rb.regs[i];
		if (reg.id == REG_EOT) break;		// past it the bunch is not filled
		if (reg.id == REG_EMPTY) continue;
		QString val = "??";
		switch (reg.size) {
			case REG_BIT: val = reg.value ? "1" : "0"; break;
			case REG_2: val = gethexbyte(reg.value & 3); break;
			case REG_BYTE: val = gethexbyte(reg.value); break;
			case REG_WORD: val = gethexword(reg.value); break;
			case REG_24: val = gethex6(reg.value); break;
			case REG_32: val = gethexint(reg.value); break;
		}
		c.say(QString("%0 : %1").arg(reg.name, val));
	}
}

void xCommands::eval(const xCmdCall& c) {
	const xResult xr = xEval(((c.from == CMD_PORT) ? c.prm[1] : c.rest).toLocal8Bit().data());
	if (xr.err) c.fail("Syntax error");
	else if (c.from == CMD_PORT) c.say(gethexint(xr.value));
	else c.say(QString("#%0  %1").arg(QString::number(uint(xr.value), 16).toUpper().rightJustified(4, '0')).arg(xr.value));
}

// asm ADR instruction: what the listing does with one typed into it
void xCommands::assemble(const xCmdCall& c) {
	int adr;
	if (!c.read(1, &adr)) return;
	QString src = c.rest.mid(c.rest.indexOf(' ') + 1).trimmed();
	src.replace("#", "0x");
	char buf[16];
	const int cnt = cpuAsm(c.comp->cpu, asm_labels(src).toLocal8Bit().data(), buf, adr);
	for (int i = 0; i < cnt; i++)
		c.comp->hw->mwr(c.comp, adr + i, buf[i] & 0xff);
	if ((cnt < 1) && (c.from != CMD_PORT)) c.fail("no such instruction");
	else c.say(QString("%0 bytes").arg(qMax(cnt, 0)));
}

void xCommands::memcopy(const xCmdCall& c) {
	int from, cnt, to;
	if (!c.read(1, &from) || !c.read(2, &cnt) || !c.read(3, &to)) return;
	Computer* comp = c.comp;
	while (cnt > 0) {
		if (from > to) {
			comp->hw->mwr(comp, to, comp->hw->mrd(comp, from, 0));		// dst < src
			from++;
			to++;
		} else {								// dst >= src
			comp->hw->mwr(comp, to + cnt - 1, comp->hw->mrd(comp, from + cnt - 1, 0));
		}
		cnt--;
	}
}

void xCommands::disasm(const xCmdCall& c) {
	static char buf[256];
	int adr;
	if (!c.read(1, &adr)) return;
	for (int cnt = c.rows((c.prm.size() > 2) ? c.prm[2].toInt() : 1); cnt > 0; cnt--) {
		const xMnem mnm = cpuDisasm(c.comp->cpu, adr, buf, dasmrd, c.comp);
		c.say(QString::asprintf("%.6X : ", adr) + buf);
		adr += mnm.len;
	}
}

void xCommands::dump(const xCmdCall& c) {
	int adr;
	if (!c.read(1, &adr)) return;
	for (int cnt = c.rows(qMax((c.prm.size() > 2) ? c.prm[2].toInt() : 1, 1)); cnt > 0; cnt--) {
		QString row = QString::asprintf("%.6X : ", adr);
		for (int i = 0; i < 16; i++) row += QString::asprintf("%.2X ", dasmrd(adr++, c.comp));
		c.say(row);
	}
}

// between two cycles; the write, then its event, with no frame end between
template <typename F>
static void machine_write(bool touch, F run) {
	emu_lock();
	np_settle_host();
	if (touch) rzx_rec_touch();
	run();
	np_event(NPV_POKE);
	emu_unlock();
}

// a number of frames, decimal at the port too; 0: none there
static bool read_frames(const xCmdCall& c, int i, int most, int* res) {
	*res = 0;
	if (c.prm.size() <= i) return true;
	bool ok = false;
	const int n = c.prm[i].toInt(&ok);
	if (ok && (c.prm.size() == i + 1) && (n >= 1) && (n <= most)) {
		*res = n;
		return true;
	}
	c.fail(QString("%0: the number of frames is 1 to %1").arg(c.prm.mid(i).join(' ')).arg(most));
	return false;
}

// press KEYS [N], joy ROWS [N], joyb ROWS [N]; joy none
void xCommands::press(const xCmdCall& c) {
	int frames;
	if (!read_frames(c, 2, PRESS_MAX, &frames)) return;
	const bool key = (c.name == "press");
	const bool none = !key && (c.prm[1] == "none");
	if (none && frames) {
		c.fail(QString("%0 none takes no number of frames").arg(c.name));
		return;
	}
	QString why;
	emu_lock();
	if (none) press_release(c.name);
	else why = press_add(c.comp, key ? c.prm[1] : c.name + ":" + c.prm[1], frames);
	emu_unlock();
	if (!why.isEmpty()) c.fail(why);
}

void xCommands::release(const xCmdCall& c) {
	QStringList why;
	emu_lock();
	for (const QString& key : c.prm.mid(1)) why << press_release(key);
	emu_unlock();
	for (const QString& text : why)
		if (!text.isEmpty()) c.fail(text);
}

// run N. A script's next line does not wait for it
void xCommands::run(const xCmdCall& c) {
	int frames;
	if (!read_frames(c, 1, RUN_MAX, &frames)) return;
	const QString why = ((c.from == CMD_SCRIPT) || (c.from == CMD_LINE)) ? QString("run works only in the Console and on the control port")
		: c.win->runStart(frames, c.put);
	if (!why.isEmpty()) c.fail(why);
}

// what keeps the machine from running on, whoever asks: not a menu or a dialog, which closes
static QString run_held() {
	if (np_sync_on()) return QString("A netplay session is on");
	if (pause_has(PR_NETLOST)) return QString("The netplay game is over");
	if (pause_has(PR_DEBUG)) return QString("The Debugger has stopped the machine");
	if (pause_has(PR_DEZOG)) return QString("DeZog has stopped the machine");
	if (pause_has(PR_VIEW)) return QString("A picture is shown over the machine");
	if (pause_has(PR_OPTS)) return QString("The Options window is open");
	if (pause_has(PR_FOCUS)) return QString("The machine is paused while another program is in front");
	return QString();
}

QString MainWin::runStart(int frames, const xCmdPut& put) {
	if (frameRun.on) return QString("Another run is not over yet");
	const QString why = run_held();
	if (!why.isEmpty()) return why;
	frameRun.on = true;
	frameRun.frames = frames;
	frameRun.put = put;
	emu_lock();
	if (conf.emu.pause) press_start(conf.zx);	// down from its first frame on
	run_start(frames);
	const int fast = conf.emu.fast;		// a pause ends Fast Mode, a run's does not
	pause(false, PR_PAUSE);
	conf.emu.fast = fast;
	emu_unlock();
	frameRun.watch.start();
	return QString();
}

// the user's pause, which leaves Fast Mode on
void MainWin::runPause() {
	const int fast = conf.emu.fast;
	pause(true, PR_PAUSE);
	conf.emu.fast = fast;
}

void MainWin::runEnded() {
	if (!frameRun.on || (run_left() >= 0)) return;
	if (pause_has(PR_PAUSE)) runPause();		// the thread has: the window's own part of it
	runOver(QString());
}

void MainWin::runWatch() {
	QString why = run_held();
	if (why.isEmpty() && pause_has(PR_PAUSE)) why = QString("The machine was paused");
	if (why.isEmpty()) return;
	emu_lock();
	const int left = run_left();		// -1: over meanwhile, its signal is on the way
	if (left >= 0) run_stop();
	emu_unlock();
	if (left < 0) return;
	if (!np_sync_on() && !pause_has(PR_DEZOG)) runPause();		// DeZog's Continue lifts its own pause only
	runOver(QString("%0. The run ended after %1 of %2 frames").arg(why).arg(frameRun.frames - left).arg(frameRun.frames));
}

void MainWin::runOver(const QString& why) {
	frameRun.on = false;
	frameRun.watch.stop();
	const xCmdPut put = frameRun.put;
	const QPointer<QTcpSocket> sock = frameRun.sock;
	frameRun.put = nullptr;
	frameRun.sock = nullptr;
	if (!why.isEmpty() && put) put(why, OSDL_ERROR);
	if (!sock) return;
	if (sock->isOpen()) sock->write("> ");
	portRead(sock, true);
}

// A name out of a script may be anyone's, as one in a Debugger session: no shortcut, no device, and
// one on another computer only if the user says so. What the user types is not looked at
bool xCommands::allowed(const xCmdCall& c, QString* path) {
	if (c.from != CMD_SCRIPT) return true;
	// as it will be opened: up to a NUL, and the system's code page may change some letters
	*path = QString::fromLocal8Bit(path->toLocal8Bit().constData());
	if (szx_shortcut(*path)) c.fail(QString("%0: a script cannot open shortcuts").arg(*path));
	else if (arc_not_file(*path)) c.fail(QString("%0: not a file").arg(*path));
	else if (!szx_net_allowed(*path, c.win->cmdScript, &c.win->cmdAsked, script_net_ask)) c.fail(QString("%0: not opened").arg(*path));
	else return true;
	return false;
}

void xCommands::open(const xCmdCall& c) {
	QString path = cv_unquoted(c.rest);
	if (path.isEmpty()) {
		if (c.from != CMD_PORT) action(c, find_shortcut_id(XCUT_LOAD));
	} else if (c.from != CMD_PORT) {
		if (!allowed(c, &path)) return;
		// (or one in an archive: game.zip/game.tap)
		if (!QFileInfo::exists(path) && !arc_exists(path)) {
			c.fail(QString("%0: no such file").arg(path));
			return;
		}
		c.win->openMedia(path, FG_ALL, 0, conf.autorun);
		if (c.from != CMD_CONSOLE) c.win->mountWait();
	} else if (!c.guest()) {
		std::string mac;
		QString why;
		if (!media_next_unasked(c.comp, path, &mac, &why)) {
			c.fail(why);
			return;
		}
		if (!mac.empty()) c.win->setMachine(mac);
		machine_write(false, [&]() {
			szx_set_trusted(true);		// a program's file: no box to wait on
			load_file(c.comp, path.toLocal8Bit().data(), FG_ALL, 0);
			szx_set_trusted(false);
		});
	}
}

void xCommands::machine(const xCmdCall& c) {
	const QString want = cv_unquoted(c.rest);
	if (want.isEmpty()) {
		for (const xMachine& mac : xm_list())
			c.put(QString("%0 %1  %2").arg((mac.id == conf.macId) ? "*" : " ", QString::fromLocal8Bit(mac.id.c_str()),
				QString::fromStdString(mac.name)), (mac.id == conf.macId) ? OSDL_ANSWER : OSDL_HINT);
		return;
	}
	for (const xMachine& mac : xm_list()) {
		if (want.compare(QString::fromLocal8Bit(mac.id.c_str()), Qt::CaseInsensitive)
			&& want.compare(QString::fromStdString(mac.name), Qt::CaseInsensitive)) continue;
		const std::string id = mac.id;		// the list may be read anew
		c.win->chooseMachine(id);
		return;
	}
	c.fail(QString("%0: no such machine").arg(want));
}

void xCommands::turbo(const xCmdCall& c) {
	if (c.rest.isEmpty()) {
		action(c, find_shortcut_id(XCUT_TURBO));
		return;
	}
	QStringList steps;
	const double want = c.rest.toDouble();
	for (int i = 0; i < c.comp->turboCount; i++) {
		if (std::abs(c.comp->turboTab[i] - want) < 0.001) {
			c.win->setTurbo(i);
			return;
		}
		steps << QString::number(c.comp->turboTab[i]);
	}
	c.fail((steps.size() < 2) ? QString("this machine has no Turbo") : "turbo: " + steps.join(" | "));
}

void xCommands::overclock(const xCmdCall& c) {
	QStringList steps;
	int pos = -1;
	for (int i = 0; i <= xspeed_max(); i++) {
		steps << QString::number(1 << i);
		if (steps.last() == c.rest) pos = i;
	}
	if (c.rest.isEmpty()) {
		c.say(QString("overclock = %0").arg(1 << xspeed_get()));
		c.hint(steps.join(" | "));
	} else if (pos < 0) {
		c.fail("overclock: " + steps.join(" | "));
	} else if (c.comp->rzx.play) {
		c.fail("Overclock cannot change while an RZX plays");
	} else if (!c.guest()) {
		np_change(-1, [pos]() {xspeed_set(pos);});
		c.say(QString("overclock = %0").arg(c.rest));
	}
}

// ---------------------------------------------------------------- the settings

static QString shown(const xConVar& v) {
	const QString val = cv_value(v);
	return val.isEmpty() ? QString("\"\"") : val;
}

void xCommands::setting(const xCmdCall& c, const xConVar& v, const QString& typed) {
	if (typed.isEmpty()) {
		c.say(QString("%0 = %1").arg(v.name, shown(v)));
		const QString all = cv_allowed(v);
		if (!all.isEmpty()) c.hint(all);
		return;
	}
	QString val;
	if (!cv_read(v, typed, &val)) {
		c.fail(QString("%0: %1").arg(v.name, cv_allowed(v)));
	} else if ((v.flags & CVF_LOCAL) && (c.from != CMD_CONSOLE)) {
		c.fail(QString("%0: set it in the Console or in Options").arg(v.name));
	} else if ((c.from != CMD_CONSOLE) && pause_has(PR_OPTS)) {
		c.fail("Close the Options window first");
	} else if (!(v.flags & CVF_GUEST) || !c.guest()) {
		QString why;
		if (v.flags & CVF_GUEST) {
			np_change(NPV_MEDIA, [&]() {why = cv_set(v, val);});
			x_input_bump();
		} else if (v.flags & CVF_LOCK) {
			emu_lock();
			why = cv_set(v, val);
			emu_unlock();
		} else {
			why = cv_set(v, val);
		}
		if (!why.isEmpty()) {
			c.fail(QString("%0: %1").arg(v.name, why));
			return;
		}
		c.win->varApply(v, val == "yes");
		c.win->cmdDirty = c.win->cmdSet = true;
		c.say(QString("%0 = %1").arg(v.name, shown(v)));
		const QString more = v.note ? v.note() : QString();
		if (!more.isEmpty()) c.hint(more);
	}
}

void xCommands::toggle(const xCmdCall& c) {
	const xConVar* v = cv_find(c.prm[1]);
	if (v && ((v->type == CVT_YN) || v->yes)) setting(c, *v, (cv_value(*v) == "no") ? "yes" : "no");
	else if (!c.prm[1].compare("pause", Qt::CaseInsensitive)) c.win->pause(!pause_has(PR_PAUSE), PR_PAUSE);
	else c.fail(QString("%0: not a yes/no setting").arg(c.prm[1]));
}

// An image put in is read on a thread of its own: a script's next line comes after it
void MainWin::mountWait() {
	QElapsedTimer since;
	since.start();
	while (!mountPath.isEmpty() && !pause_has(PR_EXIT) && (since.elapsed() < MOUNT_WAIT_MS))
		QCoreApplication::processEvents(QEventLoop::ExcludeUserInputEvents | QEventLoop::ExcludeSocketNotifiers
			| QEventLoop::WaitForMoreEvents);
}

// what Options' Apply and the menus do after the same change
void MainWin::varApply(const xConVar& v, bool on) {
	switch (v.apply) {
		case CVA_WINDOW: optResize(); break;
		case CVA_ZOOM:
			vid_set_zoom(conf.vid.scale);
			zoomWindow();
			optResize();
			break;
		case CVA_BORDERLESS: if (on != bool(conf.win.borderless)) blSet(on); break;
		case CVA_MENUBAR: if (on != bool(conf.win.menubar)) mbSet(on); break;
		case CVA_ONTOP: applyOnTop(); break;
		case CVA_POINTER: ptrSync(); break;
		case CVA_TOOLBAR:
			tbBuild();
			break;
		case CVA_ICONS:
			tbBuild();
			updateWindow();
			break;
		case CVA_CRISP: stxtMaskOn(); break;
		case CVA_PICTURE: redrawHeld(); break;
		case CVA_PALETTE:
			loadPalette();
			redrawHeld();
			break;
		case CVA_FILL: fillPreview(); break;
		case CVA_LOOK: lookPicked(); break;
		case CVA_KEYWIN: emit s_keywin_conf(); break;
		case CVA_PADWIN: if (padWin) padWin->sync(); break;
		case CVA_LIBRARY: if (libWin) libWin->sync(); break;
		case CVA_IOSD: iosd_apply(); break;
		case CVA_TAPE: emit s_tape_upd(conf.zx->tape); break;
		case CVA_GUESTPAUSE:
			if (np_sync_status().state == NPS_HOST) netSetGuestPause(conf.netplay.guestPause);
			break;
		case CVA_PORTS:
			// (the port's own client set nothing here: these are not its to set)
			portApply();
			dezog_apply();
			break;
		case CVA_ALL: emit s_vars_applied(); break;
	}
	syncActions();
	update();
}

// ------------------------------------------------------------- the hotkeys' own

bool xCommands::action(const xCmdCall& c, const xShortcut* cut) {
	if (!cut) return false;
	const int id = cut->id;
	if (id == XCUT_REWIND) {
		const QString key = shortcut_key(id);
		c.fail(key.isEmpty() ? QString("Rewind works while its key is held") : QString("Rewind works while %0 is held").arg(key));
		return true;
	}
	if ((c.from != CMD_CONSOLE) && ((id == XCUT_NP_OPEN) || (id == XCUT_NP_UNASKED))) {
		// who comes in is for this computer's user, as with CVF_LOCAL
		c.fail(QString("%0: use it in the Console or in the Netplay menu").arg(c.name));
		return true;
	}
	if (c.from == CMD_PORT) c.say("ok");		// before a window it opens, which may not come back until it is closed
	if (id == XCUT_FAST) {
		c.win->fast_toggle();
	} else if ((id == XCUT_FFWD) || (id == XCUT_SLOWMO)) {
		xspeed_toggle((id == XCUT_FFWD) ? XTM_FFWD : XTM_SLOW);
	} else {
		c.win->xkey_press(id, true);
		c.win->xcut_release(id);
	}
	return true;
}

// the port's run-action: by its name in the config, key.options, or here
bool MainWin::runAction(const QString& name, const xCmdPut& put) {
	const xCmdCall c{this, conf.zx, name, QStringList(name), QString(), CMD_PORT, put};
	return xCommands::action(c, act_find(name));
}

// --------------------------------------------------------------------- scripts

void xCommands::exec(const xCmdCall& c) {
	// past a limit every script ends, and it is said once
	auto stop = [&c](const QString& why) {
		c.fail(why);
		c.win->cmdLines = EXEC_LINES + 1;
	};
	if (c.win->cmdDepth > EXEC_DEPTH) return stop("Scripts are nested too deep");
	QString path = cv_unquoted(c.rest);
	if (!allowed(c, &path)) return;
	QFile file(path);
	if (!file.open(QIODevice::ReadOnly) || (file.size() > EXEC_SIZE)) {
		c.fail(QString("%0: cannot be read").arg(path));
	} else {
		c.win->cmdBytes += file.size();
		if (c.win->cmdBytes > EXEC_MB * 0x100000) return stop(QString("Scripts can take %0 MB at most").arg(EXEC_MB));
		QStringList lines = QString::fromUtf8(file.readAll()).split('\n');
		file.close();
		if (lines.last().isEmpty()) lines.removeLast();		// after the last line's end
		c.win->cmdLines += lines.size();
		if (c.win->cmdLines > EXEC_LINES) return stop(QString("Scripts can run %0 lines at most").arg(EXEC_LINES));
		const QString outer = c.win->cmdScript;
		c.win->cmdScript = path;
		foreach(const QString& line, lines) {
			if (c.win->cmdStop || pause_has(PR_EXIT)) break;		// quit, or the window closed meanwhile
			const QString s = line.trimmed();
			if (!s.isEmpty() && !s.startsWith(';')) c.win->command(s, CMD_SCRIPT, c.put);
			if (c.win->cmdLines > EXEC_LINES) break;
		}
		c.win->cmdScript = outer;
	}
}

// ------------------------------------------------------------------------ help

static QString usage(const xCommand& cmd) {
	return QString("%0 %1").arg(cmd.name, cmd.args).trimmed();
}

void xCommands::help(const xCmdCall& c) {
	const QString want = c.rest.toLower();
	if (want.isEmpty()) {
		QStringList cmds, groups;
		for (const xCommand& cmd : all())
			if (!(cmd.flags & CMF_HIDDEN)) cmds << cmd.name;
		for (const xConVar& v : cv_all()) {
			const QString grp = v.name.section('.', 0, 0);
			if (!groups.contains(grp)) groups << grp;
		}
		c.hint("Commands:");
		c.say(cmds.join("  "));
		c.hint("Settings, by their first word:");
		c.say(groups.join("  "));
		c.hint("Every hotkey's action has a name too: help window, help shot, help netplay");
		c.hint("NAME shows a setting, NAME VALUE sets it. help TEXT finds, Tab completes.");
		return;
	}
	int found = 0;
	auto hit = [&](const QString& name, const QString& words) {
		return name.contains(want) || words.toLower().contains(want);
	};
	for (const xCommand& cmd : all()) {
		if ((cmd.flags & CMF_HIDDEN) || !hit(cmd.name, cmd.help)) continue;
		c.say(QString("%0 - %1").arg(usage(cmd), cmd.help));
		found++;
	}
	for (const xShortcut* cut : act_all()) {
		const QString name = act_name(cut);
		if (find(name) || !hit(name, cut->text)) continue;
		c.say(QString("%0 - %1").arg(name, cut->text));
		found++;
	}
	for (const xConVar& v : cv_all()) {
		if (!hit(v.name, v.help)) continue;
		c.say(QString("%0 = %1 - %2").arg(v.name, shown(v), v.help));
		found++;
	}
	if (!found) c.fail(QString("Nothing found for %0").arg(c.rest));
}

void xCommands::info(const xCmdCall& c) {
	foreach(const QString& s, log_about()) c.say(s);
	const QString commit = QString::fromStdString(xb_commit());
	const QString pack = QString::fromStdString(xb_package());
	c.say(QString("commit: %0").arg(commit.isEmpty() ? QString("unknown") : commit));
	c.say(QString("built: %0, package %1, %2-bit").arg(QString::fromStdString(xb_day()), pack.isEmpty() ? QString("none") : pack)
		.arg(int(sizeof(void*) * 8)));
	c.say(QString("netplay: %0").arg(QString::fromStdString(xb_own_tag(12))));
	c.say(QString("opengl: %0").arg(c.win->glWords.isEmpty() ? QString("none") : c.win->glWords));
	c.say(QString("sound: %0, %1 Hz, %2 ms").arg(QString::fromStdString(sndGetName())).arg(conf.snd.rate).arg(conf.snd.latency));
	c.say(QString("program: %0").arg(QDir::toNativeSeparators(QCoreApplication::applicationFilePath())));
	const char* log = xlog_path();
	c.say(QString("log: %0").arg((xlog_is_open() && log) ? QString::fromUtf8(log) : QString("off")));
	c.say(QString("control port: %0, DeZog: %1").arg(c.win->srv.isListening() ? QString::number(c.win->srv.serverPort()) : QString("off"),
		conf.dezog.on ? QString::number(conf.dezog.port) : QString("off")));
}

// every name for a program to read, tabs between: kind, name, type, value, allowed, key, flags, old name, help
void xCommands::names(const xCmdCall& c) {
	static const char* const types[] = {"yesno", "int", "real", "word", "list", "text"};
	for (const xCommand& cmd : all())
		if (!(cmd.flags & CMF_HIDDEN)) c.say((QStringList() << "command" << cmd.name << cmd.args << "" << "" << "" << "" << cmd.old << cmd.help).join('\t'));
	for (const xShortcut* cut : act_all())
		c.say((QStringList() << "action" << act_name(cut) << "" << "" << "" << cut->name << "" << "" << cut->text).join('\t'));
	for (const xConVar& v : cv_all()) {
		QStringList flags;
		if (v.flags & CVF_GUEST) flags << "guest";
		if (v.flags & CVF_LOCAL) flags << "local";
		c.say((QStringList() << "setting" << v.name << types[v.type] << cv_value(v) << cv_allowed(v) << v.key
			<< flags.join(',') << "" << v.help).join('\t'));
	}
}

// ------------------------------------------------------------------- the table

const std::vector<xCommand>& xCommands::all() {
	static const std::vector<xCommand> tab = {
		{"help", "", "[TEXT]", "List commands and settings, or find those about TEXT", 0, 0, help},
		{"info", "", "", "Show the version, the start options and the system", 0, 0, info},
		{"open", "load", "[FILE]", "Open a file, or show the Open window", 0, CMF_TEXT, open},
		{"machine", "", "[NAME]", "Switch to a machine, or list them", 0, 0, machine},
		{"reset", "", "", "Reset the machine", 0, 0, [](const xCmdCall& c) {c.win->resetMachine(RES_DEFAULT);}},
		{"turbo", "", "[N]", "Switch the machine's turbo to the next step, or to N", 0, 0, turbo},
		{"overclock", "", "[N]", "Run the CPU N times faster", 0, 0, overclock},
		{"pause", "", "", "Pause the machine", 0, 0, [](const xCmdCall& c) {c.win->pause(true, PR_PAUSE);}},
		{"cont", "unpause", "", "Resume after a pause", 0, 0, [](const xCmdCall& c) {c.win->pause(false, PR_PAUSE);}},
		{"run", "", "N", "Run N frames and pause", 1, 0, run},
		{"step", "", "", "Run one instruction", 0, CMF_WRITE | CMF_RUNS, [](const xCmdCall& c) {emit c.win->s_step();}},
		{"toggle", "", "NAME", "Switch a yes/no setting, or the pause", 1, 0, toggle},
		{"cpu", "", "", "Show the CPU's name", 0, 0, [](const xCmdCall& c) {c.say(c.comp->cpu->core->name);}},
		{"cpuregs", "", "", "Show all registers", 0, 0, cpuregs},
		{"getreg", "", "REG", "Show a register", 1, CMF_OLD, [](const xCmdCall& c) {
			bool bad = false;
			const int val = cpu_get_reg(c.comp->cpu, c.prm[1].toUpper().toLocal8Bit().data(), &bad);
			if (bad) c.fail("Wrong register name");
			else c.say(QString::number(val, 16).toUpper());
		}},
		{"setreg", "", "REG N", "Set a register", 2, CMF_OLD | CMF_WRITE | CMF_COMMA, [](const xCmdCall& c) {
			int val;
			if (!c.read(2, &val)) return;
			if (!cpu_set_reg(c.comp->cpu, c.prm[1].toUpper().toLocal8Bit().data(), val)) c.fail("Wrong register name");
		}},
		{"eval", "", "EXPRESSION", "Calculate an expression, as in a breakpoint's condition", 1, CMF_OLD, eval},
		{"poke", "memwr", "ADR N", "Write a byte", 2, CMF_OLD | CMF_WRITE | CMF_COMMA, [](const xCmdCall& c) {
			int adr, val;
			if (c.read(1, &adr) && c.read(2, &val)) c.comp->hw->mwr(c.comp, adr, val & 0xff);
		}},
		{"pokew", "memwrw", "ADR N", "Write a word", 2, CMF_OLD | CMF_WRITE | CMF_COMMA, [](const xCmdCall& c) {
			int adr, val;
			if (!c.read(1, &adr) || !c.read(2, &val)) return;
			c.comp->hw->mwr(c.comp, adr, val & 0xff);
			c.comp->hw->mwr(c.comp, adr + 1, (val >> 8) & 0xff);
		}},
		{"memfill", "", "ADR COUNT N", "Fill memory with a byte", 3, CMF_OLD | CMF_WRITE | CMF_COMMA, [](const xCmdCall& c) {
			int adr, cnt, val;
			if (!c.read(1, &adr) || !c.read(2, &cnt) || !c.read(3, &val)) return;
			while (cnt-- > 0) c.comp->hw->mwr(c.comp, adr++, val);
		}},
		{"memcopy", "", "FROM COUNT TO", "Copy memory", 3, CMF_OLD | CMF_WRITE | CMF_COMMA, memcopy},
		{"dump", "", "ADR [ROWS]", "Show memory, 16 bytes per row", 1, CMF_OLD | CMF_COMMA, dump},
		{"disasm", "", "ADR [ROWS]", "Show memory as instructions", 1, CMF_OLD | CMF_COMMA, disasm},
		{"asm", "", "ADR INSTRUCTION", "Write an instruction to memory", 2, CMF_OLD | CMF_WRITE, assemble},
		{"press", "", "KEYS [N]", "Hold keys for N frames, or until release", 1, CMF_COMMA, press},
		{"release", "", "KEYS...", "Let go of keys that commands hold (all for everything)", 1, CMF_COMMA, release},
		{"joy", "", "BUTTONS [N]", "Hold joystick buttons, such as up+fire, for N frames, or until the next joy", 1, CMF_COMMA, press},
		{"joyb", "", "BUTTONS [N]", "Hold the second joystick's buttons for N frames, or until the next joyb", 1, CMF_COMMA, press},
		{"exec", "", "FILE", "Run the commands in a text file", 1, CMF_TEXT, exec},
		{"clear", "", "", "Empty the Console", 0, 0, [](const xCmdCall& c) {c.win->osdLog.clear();}},
		{"exit", "", "", "Close the Console", 0, 0, [](const xCmdCall& c) {if (c.win->consoleDown()) c.win->conToggle();}},
		{"quit", "", "", "Quit Xpeccy+", 0, 0, [](const xCmdCall& c) {
			c.win->cmdStop = true;		// the rest of a script is not for a closing window
			QTimer::singleShot(0, c.win->frame, &QWidget::close);
		}},
		{"debug", "dbg", "", "", 0, CMF_HIDDEN, [](const xCmdCall& c) {c.win->doDebug();}},
		{"closedbg", "", "", "", 0, CMF_HIDDEN, [](const xCmdCall& c) {emit c.win->s_debug_off();}},
		{"list-names", "", "", "", 0, CMF_HIDDEN, names},
	};
	return tab;
}

// Words parted by spaces or a comma. A comma with nothing before it or nothing after is a
// word's own: the Robik has such a key. text: trimmed
static QStringList comma_words(const QString& text) {
	QStringList res;
	QString word;
	bool open = false;		// something stands before
	for (int i = 0; i < text.size(); i++) {
		const bool part = (text[i] == ',') && open && (i + 1 < text.size());
		if (!part && (text[i] != ' ')) {
			word += text[i];
			open = true;
			continue;
		}
		if (!word.isEmpty()) res << word;
		word.clear();
		if (part) open = false;
	}
	if (!word.isEmpty()) res << word;
	return res;
}

const xCommand* xCommands::find(const QString& name) {
	for (const xCommand& cmd : all()) {
		if (!name.compare(cmd.name, Qt::CaseInsensitive)) return &cmd;
		if (*cmd.old && !name.compare(cmd.old, Qt::CaseInsensitive)) return &cmd;
	}
	return nullptr;
}

// One line of the Console, the port or a script; false: no such name
bool MainWin::command(const QString& line, int from, const xCmdPut& put) {
	const QString text = line.trimmed();
	QStringList prm = text.split(' ', X_SkipEmptyParts);
	if (prm.isEmpty()) return true;
	xCmdCall c{this, conf.zx, prm[0], prm, text.mid(prm[0].size()).trimmed(), from, put};
	struct xDepth {
		int& n;
		xDepth(int& d) : n(d) {n++;}
		~xDepth() {n--;}
	} depth(cmdDepth);

	if (cmdDepth == 1) {
		cmdAsked.clear();
		cmdLines = 0;
		cmdBytes = 0;
		cmdSet = false;
		if (from != CMD_LINE) cmdStop = false;
	}
	bool known = true;
	const xCommand* cmd = xCommands::find(c.name);
	const xConVar* var = cmd ? nullptr : cv_find(c.name);
	if (cmd) {
		c.name = cmd->name;
		if (cmd->flags & CMF_COMMA) c.prm = prm = QStringList(prm[0]) + comma_words(c.rest);
		if ((cmd->flags & CMF_WRITE) && c.guest()) {
			// said
		} else if (prm.size() <= cmd->least) {
			if ((from != CMD_PORT) || !(cmd->flags & CMF_OLD)) c.fail(usage(*cmd));
			else if (cmd->flags & CMF_WRITE) rzx_rec_touch();
		} else if (cmd->flags & CMF_WRITE) {
			machine_write(!(cmd->flags & CMF_RUNS), [&]() {cmd->run(c);});
		} else {
			cmd->run(c);
		}
	} else if (var) {
		// "name = value" as it is shown is taken too
		xCommands::setting(c, *var, (c.rest.startsWith('=') ? c.rest.mid(1) : c.rest).trimmed());
	} else {
		known = xCommands::action(c, act_find(c.name));
		if (!known && ((from == CMD_SCRIPT) || (from == CMD_LINE))) c.unknown();
	}
	if (cmdSet && (cmdDepth == 1)) {
		if (from == CMD_PORT) cmdSave.start(PORT_SAVE_MS);
		else if (!varSave()) c.fail("The settings could not be written");
	}
	return known;
}

// the settings changed by name written; not while the window asks if it may close: once more later
bool MainWin::varSave() {
	if (pause_has(PR_EXIT)) {
		cmdSave.start(PORT_SAVE_MS);
		return true;
	}
	cmdSave.stop();
	cmdDirty = false;
	return saveConfig();
}

// ----------------------------------------------------------------- the Console

struct xConName {
	QString name;
	const xConVar* var;
};

static QList<xConName> con_names(const QString& start) {
	QList<xConName> res;
	QStringList names;
	for (const xCommand& cmd : xCommands::all())
		if (!(cmd.flags & CMF_HIDDEN)) names << cmd.name;
	for (const xShortcut* cut : act_all()) {
		const QString name = act_name(cut);
		if (!names.contains(name)) names << name;
	}
	for (const QString& n : names)
		if (n.startsWith(start, Qt::CaseInsensitive)) res << xConName{n, nullptr};
	for (const xConVar& v : cv_all())
		if (v.name.startsWith(start, Qt::CaseInsensitive)) res << xConName{v.name, &v};
	std::sort(res.begin(), res.end(), [](const xConName& a, const xConName& b) {return a.name < b.name;});
	return res;
}

static void con_list(OsdLog& log, const QList<xConName>& found) {
	QStringList bare;
	for (const xConName& n : found) {
		if (found.size() > LIST_VALUES) bare << n.name;
		else log.say(n.var ? QString("%0 = %1").arg(n.name, shown(*n.var)) : n.name, OSDL_ANSWER);
	}
	if (!bare.isEmpty()) log.say(bare.join("  "), OSDL_ANSWER);
}

// a line of the user's said again in green, then what it answers
bool MainWin::conSaid(const QString& line, int from) {
	osdLog.say("> " + line, OSDL_ECHO);
	return command(line, from, [this](const QString& text, int kind) {osdLog.say(text, kind);});
}

// Enter
void MainWin::conRun(const QString& line) {
	if (conSaid(line, CMD_CONSOLE)) return;
	const QString first = line.trimmed().section(' ', 0, 0);
	// a name begun shows what begins so
	const QList<xConName> found = con_names(first);
	if (!found.isEmpty() && (first == line.trimmed())) con_list(osdLog, found);
	else osdLog.say(QString("%0: no such command or setting").arg(first), OSDL_ERROR);
}

// The Console begins as the log does: what `info` says, then the lines of the start
void MainWin::conStart() {
	QStringList about;
	command("info", CMD_CONSOLE, [&about](const QString& text, int) {about << text;});
	osdLog.begin(about);
	QTimer::singleShot(START_MS, this, log_started);
}

// The line of the command line's --exec
void MainWin::execLine(const QString& line) {
	if (cmdStop || pause_has(PR_EXIT) || conSaid(line, CMD_LINE)) return;
	xlog(XLG_APP, XLL_INFO, "--exec: not known: %s", line.toUtf8().constData());
}

// Tab: the word at the line's end made longer while all that begin so agree, else those listed
void MainWin::conComplete() {
	const QString line = osdLog.input();
	const int space = line.lastIndexOf(' ');
	const QString head = line.left(space + 1);
	const QString word = line.mid(space + 1);
	const QString name = head.trimmed().section(' ', 0, 0);
	QStringList all;
	QList<xConName> found;
	if (name.isEmpty()) {
		if (word.isEmpty()) return;
		found = con_names(word);
	} else if (!name.compare("toggle", Qt::CaseInsensitive)) {
		for (const xConName& n : con_names(word))
			if ((n.var && ((n.var->type == CVT_YN) || n.var->yes)) || (n.name == "pause")) found << n;
	} else if (!name.compare("help", Qt::CaseInsensitive)) {
		found = con_names(word);
	} else if (!name.compare("machine", Qt::CaseInsensitive)) {
		for (const xMachine& mac : xm_list()) all << QString::fromLocal8Bit(mac.id.c_str());
	} else if (!xCommands::find(name)) {
		const xConVar* var = cv_find(name);
		if (var) all = cv_choices(*var);
	}
	for (const QString& s : all)		// a value may have spaces: all after the name is matched
		if (s.startsWith(line.mid(name.size()).trimmed(), Qt::CaseInsensitive)) found << xConName{s, nullptr};
	if (found.isEmpty()) return;
	QString same = found[0].name;
	for (const xConName& n : found) {
		int i = 0;
		while ((i < same.size()) && (i < n.name.size()) && (same[i].toLower() == n.name[i].toLower())) i++;
		same.truncate(i);
	}
	const QString before = all.isEmpty() ? head : name + ' ';
	const QString was = line.mid(before.size());
	if (found.size() == 1) {
		osdLog.setInput(before + same + (all.isEmpty() ? " " : ""));
	} else if (same.size() > was.size()) {
		osdLog.setInput(before + same);
	} else {
		osdLog.say("> " + line, OSDL_ECHO);
		con_list(osdLog, found);
	}
}

// the rest of the line is typed as it is: a file, a name, any text
bool con_free_text(const QString& line) {
	const QString s = line.trimmed();
	const QString name = s.section(' ', 0, 0);
	if ((name == s) && !line.endsWith(' ')) return false;
	const xCommand* cmd = xCommands::find(name);
	if (cmd) return cmd->flags & CMF_TEXT;
	const xConVar* var = cv_find(name);
	return var && ((var->type == CVT_TEXT) || (var->type == CVT_LIST));
}
