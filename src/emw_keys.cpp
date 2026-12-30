#include "emulwin.h"
#include "xcore/npsync.h"
#include "keys_mac.h"
#include "filer.h"
#include "xcore/xcore.h"
#include "xcore/arcpath.h"
#include "xcore/watches.h"
#include "xcore/vscalers.h"
#include "xcore/sound.h"
#include "xcore/rewind.h"
#include "xcore/rzxrecord.h"

#include <QClipboard>
#include <QMenu>
#include <QFileDialog>
#include <QGuiApplication>
#include <climits>
#include <cstring>

void MainWin::kPress(QKeyEvent* ev) {
	keyPressEvent(ev);
}

void MainWin::kRelease(QKeyEvent* ev) {
	keyReleaseEvent(ev);
}

void MainWin::keyTap(int id, bool down) {
	if (down) xkey_press(id); else xkey_release(id);
}

#ifdef __WIN32
static QMap<qint32, int> key_press_map;
#endif
#ifdef __APPLE__
static QHash<quint32, int> mac_key_down;	// a key's id by its native code: its release may be named otherwise
#endif

// Typing PC symbols: a symbol key with Shift or nothing types its US symbol (keyTyped), unless the keymap rebinds it
static void key_typed(QKeyEvent* ev, keyEntry* kent) {
	if (!conf.kbdTyping || !ev || (kent->key <= 0) || (kent->key >= 0x10000)) return;
	Qt::KeyboardModifiers mod = xNativeMods(ev->modifiers()) & ~Qt::KeypadModifier;	// a Mac's arrows
	if (mod & ~Qt::ShiftModifier) return;
	if (keyRemapped(kent->key)) return;
	bool held = (mod & Qt::ShiftModifier);
	unsigned char ch[KEYSEQ_MAXLEN];
	if (!keyTyped(kent->key, held, ch)) return;
	if (!held && !memcmp(ch, kent->zxKey, KEYSEQ_MAXLEN)) return;
	memcpy(kent->chKey, ch, KEYSEQ_MAXLEN);
	kent->chHeld = held ? 1 : 0;
}

// TODO: realtime autorepeat on xt keyboard (no runtime emulation)
// debug: no reaction
// keygrab, no autorep: get keyid, xkey_press
// keygrab, autorepeat: get keyid, xt_release, xt_press
// no grab, no autorep: get shortcut/keyid, xkey_press
// no grab, autorepeat: a shortcut only if it is a step (xcut_repeats), else the key's own repeat

// the speed mode a shortcut switches, XTM_NONE for any other
static int xcut_tmode(int keyid) {
	return (keyid == XCUT_FFWD) ? XTM_FFWD : ((keyid == XCUT_SLOWMO) ? XTM_SLOW : XTM_NONE);
}

// A held key repeats a shortcut only when the shortcut is a step: every other
// one switches, opens or fires something, and a repeat undoes it or fires it again.
static bool xcut_repeats(int keyid) {
	return (keyid == XCUT_SPEED_UP) || (keyid == XCUT_SPEED_DOWN)
		|| (keyid == XCUT_TIME_FASTER) || (keyid == XCUT_TIME_SLOWER);
}

void MainWin::releaseChord(QKeyEvent* ev, bool down) {
	int key = ev->key();
	if ((key != Qt::Key_Control) && (key != XREL_KEY2)) {
		if (down) relArmed = false;		// another key between: Ctrl+Alt+Del is not it
		return;
	}
	if (down) {
		if ((QGuiApplication::queryKeyboardModifiers() & XREL_MODS) == XREL_MODS) relArmed = true;
		return;
	}
	if (!relArmed) return;
	relArmed = false;
	if (grabMice) mouseGrabOff();
	if (pckAct->isChecked()) pckAct->setChecked(false);
}

int ev_to_keyid(QKeyEvent* ev, bool kgrab, bool* fallback = nullptr) {
	int keyid = hotkey_for(hotkey_key(ev), ev->modifiers(), kgrab, fallback);
	if (keyid < 0) {
#if defined(__linux) || defined(__BSD)
			keyid = ev->nativeScanCode();
#elif defined(__WIN32)
			keyid = ev->nativeScanCode();
#if STICKY_KEY
			if (keyid == 0) {
				keyid = ev->nativeVirtualKey();
			} else if ((ev->key() == Qt::Key_Shift) || (ev->key() == Qt::Key_Control) || (ev->key() == Qt::Key_Alt)) {
				keyid = 0;
			}
#endif
			if (key_press_map[keyid] == 0) {	// catch false press events
				key_press_map[keyid] = 1;
			} else {
				keyid = 0;
			}
#elif defined(__APPLE__)
			if (ev->nativeScanCode() == MACMOD_EVENT) {
				keyid = ev->nativeVirtualKey();		// a Shift, Ctrl or Option with its side (mac_mods_changed)
			} else if (mac_mod_key(ev)) {
				keyid = 0;
			} else {
				keyid = macKeyId(ev->nativeVirtualKey());	// the digits and symbols by their place
				if (!keyid) keyid = qKey2id(ev->key(), ev->modifiers());
				if ((keyid > 0) && !ev->isAutoRepeat() && ev->nativeVirtualKey())
					mac_key_down.insert(ev->nativeVirtualKey(), keyid);
			}
#else
			keyid = qKey2id(ev->key(), ev->modifiers());
#endif
	}
	return keyid;
}

// the physical key, the same in its press and its release whatever the modifiers
static int view_key(QKeyEvent* ev) {
#ifdef __APPLE__
	return ev->nativeVirtualKey();
#else
	return ev->nativeScanCode() ? ev->nativeScanCode() : ev->nativeVirtualKey();
#endif
}

// a key held only with others, or one that only switches a light: not a key to resume by
static bool key_lone(QKeyEvent* ev) {
	switch (ev->key()) {
		case Qt::Key_Shift: case Qt::Key_Control: case Qt::Key_Meta: case Qt::Key_Alt:
		case Qt::Key_AltGr: case Qt::Key_Super_L: case Qt::Key_Super_R:
		case Qt::Key_Hyper_L: case Qt::Key_Hyper_R: case Qt::Key_Mode_switch:
		case Qt::Key_CapsLock: case Qt::Key_NumLock: case Qt::Key_ScrollLock:
			return true;
		default:
			return false;
	}
}

// a key that types, moves the cursor or is one of the F-keys, alone or with Shift: meant for
// this window, unlike the system's (the volume, Print Screen, a window moved by Win and an arrow)
static bool key_plain(QKeyEvent* ev) {
	const int k = ev->key();
	if (ev->modifiers() & ~(Qt::ShiftModifier | Qt::KeypadModifier)) return false;
	return !ev->text().isEmpty() || (k == Qt::Key_Insert)
		|| ((k >= Qt::Key_Home) && (k <= Qt::Key_PageDown)) || ((k >= Qt::Key_F1) && (k <= Qt::Key_F35));
}

#ifdef __APPLE__
// for a tester's log: the key as Qt gave it, or as we did (a modifier with its side)
static void mac_key_log(QKeyEvent* ev, bool down) {
	if (ev->isAutoRepeat() || !xlog_on(XLG_INPUT, XLL_DEBUG)) return;
	xlog_put(XLG_INPUT, XLL_DEBUG, "key %s: qt %08x, code %02x, mods %08x%s", down ? "down" : "up",
		(unsigned)ev->key(), (unsigned)ev->nativeVirtualKey(), (unsigned)int(ev->modifiers()),
		(ev->nativeScanCode() == MACMOD_EVENT) ? " (ours)" : "");
}
#endif

#if USE_HOST_KEYBOARD

// The console called down or away. Down, it has the keyboard: the machine lets go of its keys
void MainWin::conToggle() {
	osdLog.toggle();
	if (!osdLog.isDown()) return;
	x_kbd_release_all(conf.zx->keyb);
	xcut_drop();
}

// a US keyboard's symbol on a key with Shift
static QChar us_shifted(int key) {
	static const char plain[] = "`1234567890-=[]\\;',./";
	static const char shift[] = "~!@#$%^&*()_+{}|:\"<>?";
	const char* at = strchr(plain, key);
	return QLatin1Char(at ? shift[at - plain] : char(key));
}

// the modifiers a symbol of the layout itself is typed with, besides Shift
static bool types_alt(Qt::KeyboardModifiers mod) {
	mod &= ~Qt::ShiftModifier;
#if defined(__APPLE__)
	return mod == Qt::AltModifier;			// Option
#elif defined(_WIN32)
	return mod == (Qt::ControlModifier | Qt::AltModifier);	// AltGr
#else
	return mod == Qt::GroupSwitchModifier;		// AltGr
#endif
}

// A key that types into the console's line or edits it: true if it was one. cut: it is a hotkey too
bool MainWin::conEdit(QKeyEvent* ev, bool cut) {
	const Qt::KeyboardModifiers mod = ev->modifiers() & ~Qt::KeypadModifier;
	const bool first = !ev->isAutoRepeat();
	if (ev->matches(QKeySequence::Paste)) {
		QString text = QApplication::clipboard()->text().trimmed().section('\n', 0, 0);
		text.replace('\t', ' ');
		text.remove('\r');
		osdLog.type(text);
		return true;
	}
	if ((mod == Qt::ControlModifier) && ((ev->key() == Qt::Key_Home) || (ev->key() == Qt::Key_End))) {
		osdLog.scrollEnd(ev->key() == Qt::Key_Home);
		return true;
	}
	const int key = mod ? 0 : ev->key();
	switch (key) {
		case Qt::Key_Up: osdLog.recall(-1); return true;
		case Qt::Key_Down: osdLog.recall(1); return true;
		case Qt::Key_PageUp: osdLog.scrollPage(1); return true;
		case Qt::Key_PageDown: osdLog.scrollPage(-1); return true;
		case Qt::Key_Left: osdLog.moveCursor(-1); return true;
		case Qt::Key_Right: osdLog.moveCursor(1); return true;
		case Qt::Key_Home: osdLog.moveCursor(INT_MIN); return true;
		case Qt::Key_End: osdLog.moveCursor(INT_MAX); return true;
		case Qt::Key_Backspace: osdLog.erase(false); return true;
		case Qt::Key_Delete: osdLog.erase(true); return true;
		case Qt::Key_Tab:
			if (first) conComplete();
			return true;
		case Qt::Key_Return:
		case Qt::Key_Enter:
			if (first) {
				const QString line = osdLog.enter();
				if (!line.isEmpty()) conRun(line);
			}
			return true;
	}
	const bool alt = types_alt(mod);
	if (alt ? cut : (mod & ~Qt::ShiftModifier)) return false;
	QString text = ev->text();
	if (text.isEmpty() || !text[0].isPrint()) return false;
	// commands and names are Latin: another alphabet's letter is the Latin one of its key
	if ((text[0].unicode() > 0x7f) && !con_free_text(osdLog.input())) {
		const int lat = hotkey_key(ev);
		if (alt || (lat < 0x20) || (lat > 0x7e)) return true;
		text = (mod & Qt::ShiftModifier) ? QString(us_shifted(lat)) : QString(QChar(lat)).toLower();
	}
	osdLog.type(text);
	return true;
}

// A key while the console is down: true if it goes no further. The hotkeys still
// work, but for those on the keys the line takes
bool MainWin::conKey(QKeyEvent* ev) {
	if (!osdLog.isDown()) return ev->isAutoRepeat() && conKeys.contains(view_key(ev));	// the key that closed it, still held
	bool fellback = false;
	const int cut = hotkey_for(hotkey_key(ev), ev->modifiers(), false, &fellback);
	const bool first = !ev->isAutoRepeat();
	const bool esc = (ev->key() == Qt::Key_Escape) && !(ev->modifiers() & ~Qt::KeypadModifier);
	if (first) conKeys.insert(view_key(ev));		// before a command that may open a window
	if (esc || ((cut == XCUT_CONSOLE) && !fellback)) {
		if (first) conToggle();
	} else if (!conEdit(ev, (cut >= 0) && !fellback) && (cut >= 0) && !fellback && (!pckAct->isChecked() || (cut == XCUT_GRABKBD))) {
		conKeys.remove(view_key(ev));
		return false;
	}
	return true;
}

void MainWin::keyPressEvent(QKeyEvent* ev) {
	int keyid;
	keyEntry kent;
	Computer* comp = conf.zx;
#ifdef __APPLE__
	mac_key_log(ev, true);
	// a Shift held while the machine took no keys goes in ahead of this key
	if (!ev->isAutoRepeat() && (ev->nativeScanCode() != MACMOD_EVENT) && !mac_mod_key(ev))
		mac_mods_sync(true);
#endif
	releaseChord(ev, true);
	if (!ev->isAutoRepeat()) {	// its release was lost
		scrView.keys.remove(view_key(ev));
		conKeys.remove(view_key(ev));
		zxKeys.remove(view_key(ev));
		xcut_release(cutKeys.take(view_key(ev)));
	}
	if (conKey(ev)) return;
	if (ev->isAutoRepeat() && scrView.keys.contains(view_key(ev))) return;	// held since the view took it
	// Esc closes a picture shown whatever it is bound to, and a slide show still loading
	if (viewUp() && !ev->isAutoRepeat() && (ev->key() == Qt::Key_Escape) && !ev->modifiers()) {
		viewClose();
		scrView.keys.insert(view_key(ev));
		return;
	}
	if (scrView.on && !ev->isAutoRepeat() && !key_lone(ev)
			&& (hotkey_for(hotkey_key(ev), ev->modifiers(), pckAct->isChecked(), nullptr) < 0)) {
		if (!slidesKey(ev) && key_plain(ev)) viewHint();
		scrView.keys.insert(view_key(ev));
		return;
	}
	if (padKey(ev, true)) return;
//	qDebug() << ev->key();
	if (comp->flgDBG) {
		ev->ignore();
	} else if (pckAct->isChecked()) {
		keyid = ev_to_keyid(ev, true);
		kent = getKeyEntry(keyid);
		if (!ev->isAutoRepeat()) {
			if ((keyid > 0) && (keyid < 0x10000)) zxKeys.insert(view_key(ev));
			xkey_press(keyid, false, ev);
			// the key is in the machine's matrix already: it sees it once it runs
			if ((keyid > 0) && (keyid != XCUT_GRABKBD) && !key_lone(ev)) inputResume();
		}
	} else {
//		qDebug() << ev->key();
		bool fellback = false;
		keyid = ev_to_keyid(ev, false, &fellback);
		kent = getKeyEntry(keyid);
		if (ev->isAutoRepeat()) {
			if ((keyid >= 0x10000) && xcut_repeats(keyid)) {	// a shortcut that repeats
				xkey_press(keyid);
			}
		} else {
			// a hotkey's own Shift or Ctrl is not the machine's Caps or Symbol Shift:
			// they are let go there before the hotkey acts, a reset or an NMI included.
			// Not on a fallback match: that modifier was pressed for the machine
			if ((keyid >= 0x10000) && !fellback && (ev->modifiers() & (Qt::ShiftModifier | Qt::ControlModifier))) {
				static const int mods[] = {XKEY_LSHIFT, XKEY_RSHIFT, XKEY_LCTRL, XKEY_RCTRL};
				for (int m : mods) xkey_release(m);
			}
			const bool zx = (keyid > 0) && (keyid < 0x10000);
			if (zx) zxKeys.insert(view_key(ev));
			if (keyid >= 0x10000) cutKeys.insert(view_key(ev), keyid);
			xkey_press(keyid, false, ev);
			if (zx && !key_lone(ev)) inputResume();	// hotkeys act paused
		}
	}
}

#else

void MainWin::keyPressEvent(QKeyEvent *ev) {
	if (ev->isAutoRepeat()) return;
//	qDebug() << "keyPressEvent" << ev->text() << ev->nativeScanCode() << ev->count();
	if (comp->debug) {
		ev->ignore();
	} else {
		int keyid = ev_to_keyid(ev, pckAct->isChecked());
//		printf("press: %i\n", keyid);
		xkey_press(keyid);
	}
}

#endif

// The Spectrum keys a host key presses, for the virtual keyboard's lights: a typed
// symbol's own. The Next takes the ps/2 code through a keymap of its own
// (zxnext_inp.c): of that, only the shifts are told - its extended keys light by themselves
static QByteArray host_zx(Computer* comp, keyEntry* kent) {
	if ((comp->hw->id != HW_ZXNEXT) || !comp->next) {
		const unsigned char* zx = kent->chKey[0] ? kent->chKey : kent->zxKey;
		return QByteArray((const char*)zx, strnlen((const char*)zx, KEYSEQ_MAXLEN));
	}
	QByteArray zx;
	int ext = 0;
	for (int seq = kent->atCode; seq; seq >>= 8) {
		int b = seq & 0xff;
		if (b == 0xe0) {
			ext = 1;
			continue;
		}
		int d = comp->next->inp.keymap[((ext << 8) | b) & 0x1ff];
		ext = 0;
		if ((d & 0xc0) == 0xc0) continue;
		if ((d & 0x40) && !zx.contains('C')) zx.append('C');
		if ((d & 0x80) && !zx.contains('S')) zx.append('S');
	}
	return zx;
}

// the grab under the same lock as the key: the profi's press reads it
void MainWin::machineKey(Computer* comp, keyEntry* kent, bool down) {
	bool grab = pckAct->isChecked();
	x_key_grab(comp, kent, down, grab);
	// the virtual keyboard lights a combination's own key from it; a grabbed Profi
	// presses its own xt layout instead
	bool profi = grab && comp->keyb->core && (comp->keyb->core->id == KBD_PROFI);
	bool right = (kent->key == XKEY_RSHIFT) || (kent->key == XKEY_RCTRL) || (kent->key == XKEY_RALT);
	if (!profi)
		emit s_keywin_host(host_zx(comp, kent), down, right);
}

// what can be done over a screen viewed: the look of the picture, shots of it, the volume, windows
bool MainWin::viewKeeps(int xkey) {
	switch (xkey) {
		case XCUT_SCRSHOT: case XCUT_COMBOSHOT: case XCUT_SCRCOPY:
		case XCUT_SIZEX1: case XCUT_SIZEX2: case XCUT_SIZEX3:
		case XCUT_SIZEX4: case XCUT_SIZEX5: case XCUT_SIZEX6:
		case XCUT_FULLSCR: case XCUT_BORDERLESS: case XCUT_RATIO: case XCUT_INTSCALE: case XCUT_SMALLTEXT: case XCUT_MENUBAR:
		case XCUT_NOFLICK: case XCUT_RELOAD_SHD: case XCUT_OSD: case XCUT_OPTIONS:
		case XCUT_MUTE: case XCUT_VOL_UP: case XCUT_VOL_DOWN:
		case XCUT_HOTKEYS: case XCUT_RECENT: case XCUT_KEYBOARD: case XCUT_TAPWIN:
		case XCUT_PADWIN: case XCUT_SCRWIN: case XCUT_SNDWIN: case XCUT_HEATWIN: case XCUT_CONSOLE:
		case XCUT_LIBRARY:
			return true;
		case XCUT_PAUSE:		// the show's own then
			return slidesOn();
	}
	// Netplay's, as its menu items: none of them is the machine's
	return (xkey >= XCUT_NP_OBSERVE_ALL) && (xkey <= XCUT_NP_UNASKED);
}

// cmd: a hotkey asked for from a menu, which a grabbed keyboard does not take;
// ev: the key's own event, for what it typed (key_typed)
void MainWin::xkey_press(int xkey, bool cmd, QKeyEvent* ev) {
	if (scrView.on && (xkey >= 0x10000) && !viewKeeps(xkey)) viewEnd();
	keyEntry kent = getKeyEntry(xkey);
	key_typed(ev, &kent);
	int x;
	int err;
	QString path;
	Computer* comp = conf.zx;
	if (pckAct->isChecked() && !cmd && (xkey != XCUT_GRABKBD)) {
		machineKey(comp, &kent, true);
		if (kent.joyMask) {
			if (kent.joyMask & XJ_JOYB) {
				x_joy(comp, comp->joyb, kent.joyMask & XJ_ALL, 1);
			} else {
				x_joy(comp, comp->joy, kent.joyMask & XJ_ALL, 1);
			}
		}
	} else {
		switch (xkey) {
			case XCUT_FULLSCR:
				vid_set_fullscreen(!conf.vid.fullScreen);
				setMessage(conf.vid.fullScreen ? " fullscreen on " : " fullscreen off ");
				updateWindow();		// puts the window back in place on the way out
				saveConfig();
				break;
			case XCUT_BORDERLESS:
				blSet(!conf.win.borderless);
				break;
			case XCUT_SIZEX1: case XCUT_SIZEX2: case XCUT_SIZEX3:
			case XCUT_SIZEX4: case XCUT_SIZEX5: case XCUT_SIZEX6:
				x = xkey - XCUT_SIZEX1 + 1;
				if ((x == conf.vid.scale) && !winFit) break;		// the size it already is
				vid_set_zoom(x);
				zoomWindow();
				updateWindow();
				saveConfig();
				setMessage(QString(" size x%0 ").arg(x), 3.0, OSDT_SIZE);
				break;
			case XCUT_COMBOSHOT:
				scrCounter = conf.scrShot.count;
				scrInterval = 0;
				scrFrame = conf.zx->vid->fcnt;		// counted from here
				break;
			case XCUT_RES_DOS:
				resetTo(RES_DOS);
				break;
			case XCUT_RES_48:
				resetTo(RES_48);
				break;
			case XCUT_RES_128:
				resetTo(RES_128);
				break;
			case XCUT_RES_SERVICE:
				resetTo(RES_SHADOW);
				break;
			case XCUT_RES_HARD:
				hardReset();
				break;
			case XCUT_DIVMMC:
				divToggle();
				break;
			case XCUT_KEYBOARD:
				emit s_keywin_shide();
				break;
			case XCUT_SCRWIN:
				emit s_scr_show();
				break;
			case XCUT_SNDWIN:
				emit s_snd_show();
				break;
			case XCUT_CONSOLE:
				conToggle();
				break;
			case XCUT_HEATWIN:
				emit s_heat_show();
				break;
			case XCUT_VOL_UP:
			case XCUT_VOL_DOWN:
				conf.snd.vol.master = toLimits(conf.snd.vol.master + ((xkey == XCUT_VOL_UP) ? 5 : -5), 0, 100);
				volumeChanged();
				break;
			case XCUT_DOTADDR:
				// where it was clicked, or by a key where the pointer is
				calcCoords(gestureClick ? gestureAt : mapFromGlobal(winCursorPos()), true);
				break;
			case XCUT_MUTE:
				conf.snd.mute ^= 1;
				setMessage(conf.snd.mute ? " sound off " : " sound on ");
				syncActions();
				saveConfig();
				break;
			case XCUT_REWIND:
				rewind_want(1);
				break;
			case XCUT_FAST:
				if (conf.emu.pause) break;
				fast_key(true);
				break;
			case XCUT_TURBO:
				// the board's own turbo, walked through the steps it declares.
				// A machine that sets it from a port will set it again itself
				// an unknown step reads as -1 and so starts the list over
				setTurbo((xm_turbo_index(comp) + 1) % std::max(comp->turboCount, 1));
				break;
			case XCUT_FFWD:
			case XCUT_SLOWMO:
				xspeed_key(xcut_tmode(xkey), 1);
				break;
			case XCUT_TIME_FASTER:
			case XCUT_TIME_SLOWER:
				// the corner's sign says where it went; the factor is a setting
				if (xtime_step((xkey == XCUT_TIME_FASTER) ? 1 : -1)) {
					saveConfig();
				} else {
					setMessage(" limit reached ");
				}
				break;
			case XCUT_SPEED_UP:
			case XCUT_SPEED_DOWN:
				if (comp->rzx.play) {
					setMessage(" not in RZX ");
				} else if (!np_sync_refuse()) {
					int pos = xspeed_get() + ((xkey == XCUT_SPEED_UP) ? 1 : -1);
					if ((pos < 0) || (pos > xspeed_max())) {
						setMessage(" limit reached ");
					} else {
						np_change(-1, [pos]() {xspeed_set(pos);});
						setMessage(QString(" %0 ").arg(xspeed_name(pos, true)), 3.0, OSDT_CLOCK);
					}
				}
				break;
			case XCUT_NOFLICK:
				emu_lock();		// the emulation thread mixes frames by it
				noflic = (noflic < 15) ? 25 : (noflic < 35) ? 50 : 0;
				emu_unlock();
				saveConfig();
				setMessage(QString(" noflick %0% ").arg(noflic * 2), 3.0, OSDT_NOFLICK);
				break;
//			case XCUT_TVLINES:
//				scanlines = !scanlines;
//				setMessage(scanlines ? " scanlines on " : " scanlines off ");
//				saveConfig();
				break;
			case XCUT_RELOAD_SHD:
				loadShader(true);
				break;
			case XCUT_RELOAD:
				setMessage(reloadMedia() ? " reloaded " : " nothing to reload ");
				break;
			case XCUT_SIDE_NEXT:
			case XCUT_SIDE_PREV:
				sideStep((xkey == XCUT_SIDE_NEXT) ? 1 : -1);
				break;
			case XCUT_QUICKSAVE:
				quickSave();
				break;
			case XCUT_QUICKLOAD:
				quickLoad();
				break;
			case XCUT_QUICKUNDO:
				quickUndo();
				break;
			case XCUT_RECENT:
				popupRecent();
				break;
			case XCUT_RESUME:
				resumeLast();
				break;
			case XCUT_SAVEHIST:
				saveHistory();
				break;
			case XCUT_CARD_EJECT:
				cardEjectKey();
				break;
			case XCUT_CARD_REFRESH:
				folderRefreshAll();
				break;
			case XCUT_DISK_DOOR:		// the drive the machine has selected
				diskDoor(conf.zx->dif->fdc->flp->id);
				break;
			case XCUT_NP_OBSERVE_ALL:
			case XCUT_NP_HOST:
			case XCUT_NP_JOIN:
			case XCUT_NP_PLAYERS:
			case XCUT_NP_DRAW:
			case XCUT_NP_LEAVE:
			case XCUT_NP_OPEN:
			case XCUT_NP_UNASKED:
				netCommand(xkey);
				break;
			case XCUT_TAPE_START:
				tapStateChanged(TW_REWIND, 0);
				setMessage(" tape to start ");
				break;
			case XCUT_FAVORITE:
				// adds only: taking one out stays in the menu, where it can be seen
				path = media_current();
				if (path.isEmpty()) {
					setMessage(" nothing to add ");
				} else if (findBookmark(path) >= 0) {
					setMessage(" already in Favorites ");
				} else {
					addFavorite(path);
				}
				break;
			case XCUT_MENUBAR:
				mbSet(!conf.win.menubar);
				break;
			case XCUT_RATIO:
				vid_set_ratio(!conf.vid.keepRatio);
				updateWindow();
				setMessage(conf.vid.keepRatio ? " keep aspect ratio " : " stretch to fill ");
				saveConfig();
				break;
			case XCUT_INTSCALE:
				// a stretched picture has no scale to keep whole, as the menu has it
				if (!conf.vid.keepRatio) {
					setMessage(" keep aspect ratio is off ");
					break;
				}
				vid_set_int_scale(!conf.vid.intScale);
				updateWindow();
				setMessage(conf.vid.intScale ? " integer scale " : " fit to window ");
				saveConfig();
				break;
			case XCUT_WATCHOSD:
				conf.watchOsd = !conf.watchOsd;
				setMessage(!conf.watchOsd ? " watches off " : watches_shown() ? " watches on " : " watches on, none shown in the Watcher ");
				saveConfig();
				break;
			case XCUT_OSD:
				conf.osdShow = !conf.osdShow;
				setMessage(conf.osdShow ? " indicators and OSD on " : " indicators and OSD off ");	// off: the Console alone has it
				saveConfig();
				break;
			case XCUT_SMALLTEXT:
				smallTextSet((conf.vid.smallText + 1) % STXT_MODES);
				setMessage((conf.vid.smallText == STXT_OFF) ? " crisp text off " :
					(conf.vid.smallText == STXT_AUTO) ? " crisp text: auto " : " crisp text: always ");
				break;
			case XCUT_MOUSE:
				if (grabMice) {
					mouseGrabOff();
				} else if (!np_sync_mouse_mine()) {
					setMessage(" Netplay: another player has the mouse ");
				} else {
					mouseGrabOn();
				}
				break;
			case XCUT_BASICTYPE:
				emu_lock();		// the emulation thread reads it
				conf.kbdBasic = !conf.kbdBasic;
				emu_unlock();
				saveConfig();
				setMessage(conf.kbdBasic ? " BASIC by letters " : " BASIC by keywords ");
				break;
			case XCUT_GRABKBD:
				pckAct->setChecked(!pckAct->isChecked());	// its message comes with the switch
				break;
			case XCUT_PAUSE:
				if (slidesShown()) slidesHold(!slidesHeld());
				else pause(!((conf.emu.pause | conf.emu.pauseReq) & PR_PAUSE), PR_PAUSE);
				break;
			case XCUT_DEBUG:
				doDebug();		// a guest's machine is the host's: not here
				break;
			case XCUT_OPTIONS:
				pause(true, PR_OPTS);
				emit s_options();
				break;
			case XCUT_HOTKEYS:
				pause(true, PR_OPTS);
				emit s_hotkeys();
				break;
			case XCUT_SAVE: {
				int live = !conf.emu.pause && !comp->flgDBG;
				pause(true,PR_FILE);
				save_file(comp, NULL, FG_ALL, -1, live);
				pause(false,PR_FILE);
				break;
			}
			case XCUT_LOAD:
				openMedia(QString(), FG_ALL, -1, conf.autorun);
				break;
			case XCUT_TAPLAY:
				if (tape_running(comp->tape)) {
					tapStateChanged(TW_STATE,TWS_STOP);
				} else {
					tapStateChanged(TW_STATE,TWS_PLAY);
				}
				break;
			case XCUT_TAPREC:
				if (comp->tape->on) {
					tapStateChanged(TW_STATE,TWS_STOP);
				} else {
					tapStateChanged(TW_STATE,TWS_REC);
				}
				break;
			case XCUT_VIDREC:
				videoRec();
				break;
			case XCUT_RZXREC:
				rzxRec();
				break;
			case XCUT_RZXCONT:
				rzxContinue();
				break;
			case XCUT_RZXMARK:
				rzxr_bookmark();
				break;
			case XCUT_RZXBACK:
				emu_lock();
				if (!rzxr_rollback(comp)) setMessage(" nothing to roll back to ");
				emu_unlock();
				break;
			case XCUT_RZXFINAL:
				if (rzxr_on()) rzxRec(true);
				break;
			case XCUT_RZXFINFILE:
				rzxFinalizeFile();
				break;
			case XCUT_SCRCOPY:
				shotClip = true;	// the next paint takes it, as it takes a shot
				break;
			case XCUT_SCRSHOT:
				if (scrCounter == 0) {
					scrCounter = 1;
					scrInterval = 0;
					scrFrame = conf.zx->vid->fcnt;
				} else {
					scrCounter = 0;
				}
				break;
			case XCUT_RZXWIN:
				emit s_rzx_show();
				break;
			case XCUT_FASTSAVE:
				pause(true,PR_FILE);
				saveChangedMedia(conf.zx, false);		// as its name says, the disks only
				pause(false,PR_FILE);
				break;
			case XCUT_NMI:
				if (comp->rzx.play) break;
				x_nmi(comp, 1);		// every core is a Z80 now, the Next's Z80N included
				break;
			case XCUT_TAPWIN:
				emit s_tape_show();
				break;
			case XCUT_PADWIN:
				padWinShow();
				break;
			case XCUT_CHEATS:
				cheatWinShow();
				break;
			case XCUT_LIBRARY:
				libWinShow();
				break;
			case XCUT_SLIDES:
				slideWinShow();
				break;
			case XCUT_RESET:
				resetMachine(RES_DEFAULT);
				break;
			case XCUT_WAV_OUT:
				pause(true, PR_FILE);
				if (conf.snd.wavout) {
					if (snd_wav_close() == ERR_OK) setMessage(" stop WAV output ", "sound saved: " + arc_shown(wavOutPath));
					else file_errors(ERR_CANT_WRITE);
				} else {
					path = QFileDialog::getSaveFileName(this, "Sound output to WAV", "", "Wave files (*.wav)",nullptr,QFileDialog::DontUseNativeDialog);
					if (!path.isEmpty()) {
						if (!path.endsWith(".wav", Qt::CaseInsensitive))
							path.append(".wav");
						err = snd_wav_open(path.toLocal8Bit().data());
						if (err == ERR_OK) {
							wavOutPath = path;
							setMessage(" start WAV output ", "start WAV output: " + arc_shown(path));
						} else {
							file_errors(err);
						}
					}
				}
				pause(false, PR_FILE);
				break;
			default:
				// printf("%s %c %c\n", kent.name, kent.zxKey.key1, kent.zxKey.key2);
				machineKey(comp, &kent, true);
				if (kent.joyMask & XJ_ALL) {
					if (kent.joyMask & XJ_JOYB) {
						x_joy(comp, comp->joyb, kent.joyMask & XJ_ALL, 1);
					} else {
						x_joy(comp, comp->joy, kent.joyMask & XJ_ALL, 1);
					}
				}
				break;
		}
	}
	emit s_keywin_upd(comp->keyb);
}

void MainWin::keyReleaseEvent(QKeyEvent *ev) {
	if (ev->isAutoRepeat()) return;
#ifdef __APPLE__
	mac_key_log(ev, false);
#endif
	if (scrView.keys.remove(view_key(ev))) return;	// a view took it
	if (conKeys.remove(view_key(ev))) {	// the console's
		releaseChord(ev, false);
		return;
	}
	releaseChord(ev, false);
	// the hotkey this key pressed: its modifiers may be up already, and spell another or none
	if (const int cut = cutKeys.take(view_key(ev))) {
		xcut_release(cut);
		return;
	}
	// any other key up lets the NMI button go too: its own may not be told (Cmd on macOS)
	const int nmi = cutKeys.key(XCUT_NMI, -1);
	if (nmi >= 0) {
		cutKeys.remove(nmi);
		nmi_let_go();
	}
	if (padKey(ev, false)) return;
	Computer* comp = conf.zx;
//	if (relskip) {
//		relskip = 0;
//	} else {
//		qDebug() << "keyReleaseEvent" << ev->text() << ev->nativeScanCode();
		int keyid;
		if (comp->flgDBG) {
			ev->ignore();
		} else {
			// a modifier pressed since may spell a hotkey now: the machine still gets its key's release
			keyid = zxKeys.remove(view_key(ev)) ? -1 : hotkeyOf(ev);
			if (keyid >= 0) {
				xcut_release(keyid);
			} else {	// not hotkeys
#if defined(__linux) || defined(__BSD)
				keyid = ev->nativeScanCode();
#elif defined(__WIN32)
				keyid = ev->nativeScanCode();
#if STICKY_KEY
				if (keyid == 0) {
					keyid = ev->nativeVirtualKey();
				} else if ((ev->key() == Qt::Key_Shift) || (ev->key() == Qt::Key_Control) || (ev->key() == Qt::Key_Alt)) {
					keyid = 0;
				}
#endif
				if (key_press_map[keyid] == 0) {
					keyid = 0;
				} else {
					key_press_map[keyid] = 0;
				}
#elif defined(__APPLE__)
				if (ev->nativeScanCode() == MACMOD_EVENT) {
					keyid = ev->nativeVirtualKey();
				} else if (mac_mod_key(ev)) {
					keyid = 0;
				} else {
					keyid = mac_key_down.take(ev->nativeVirtualKey());
					if (!keyid) keyid = qKey2id(ev->key());
				}
#else
				keyid = qKey2id(ev->key());
#endif
				xkey_release(keyid);
			}
		}
//	}
}

// Fast mode's key, as its setting says it works
void MainWin::fast_key(bool down) {
	static xHoldKey key;
	if (!xhold_switches(&key, conf.emu.fastHold, conf.emu.fast, down)) return;
	fast_toggle();
}

void MainWin::fast_toggle() {
	if (!conf.emu.fast && np_sync_refuse()) return;	// a guest's machine is the host's: the host's Fast holds the session
	conf.emu.fast ^= 1;
	updateHead();
}

// The hotkeys that act while held: each has its case in xcut_release()
static const int heldCuts[] = {XCUT_REWIND, XCUT_FAST, XCUT_SLOWMO, XCUT_FFWD, XCUT_NMI};

// let go of those no pad holds; a keyboard player's keys go up first, or padHolds() counts them
void MainWin::xcut_drop() {
	mapDropKeys();
	for (int cut : heldCuts)
		if (!padHolds(cut)) xcut_release(cut);
}

bool MainWin::cutHeld(QKeyEvent* ev) {
	return cutKeys.contains(view_key(ev));
}

// a hotkey let go: only the ones that are held answer it
void MainWin::xcut_release(int keyid) {
	if (keyid == XCUT_FAST) {
		fast_key(false);
	} else if (keyid == XCUT_REWIND) {
		rewind_want(0);
	} else if (xcut_tmode(keyid)) {
		xspeed_key(xcut_tmode(keyid), 0);
	} else if (keyid == XCUT_NMI) {
		nmi_let_go();
	}
}

// the NMI button up: the machine holds it as long as the key, a few frames at least
void MainWin::nmi_let_go() {
	x_nmi(conf.zx, 0);
}

void MainWin::xkey_release(int keyid) {
	Computer* comp = conf.zx;
	keyEntry kent = getKeyEntry(keyid);
	// a symbol key that went down typed (the option on or not now): the lights are told what it pressed
	if (keyid && keyTyped(keyid, false, nullptr)) {
		emu_lock();
		for (int i = 0; i < KBD_TY_KEYS; i++) {
			if (comp->keyb->tyKey[i].key != keyid) continue;
			memcpy(kent.chKey, comp->keyb->tyKey[i].zx, KEYSEQ_MAXLEN);
			break;
		}
		emu_unlock();
	}
	machineKey(comp, &kent, false);
	if (kent.joyMask) {
		if (kent.joyMask & XJ_JOYB) {
			x_joy(comp, comp->joyb, kent.joyMask & XJ_ALL, 0);
		} else {
			x_joy(comp, comp->joy, kent.joyMask & XJ_ALL, 0);
		}
	}
	emit s_keywin_upd(comp->keyb);
}

// The screen's dot under a point of the window: the Debugger follows it; say: its
// address and its attribute's on the picture
void MainWin::calcCoords(QPoint at, bool say) {
	Computer* comp = conf.zx;
	if ((drawW < 1) || (drawH < 1)) return;
	int x = ((at.x() - drawX) * comp->vid->vsze.x / drawW) + comp->vid->lcut.x - comp->vid->bord.x;
	int y = ((at.y() - drawY) * comp->vid->vsze.y / drawH) + comp->vid->lcut.y - comp->vid->bord.y;
	if ((x >= 0) && (x < comp->vid->scrn.x) && (y >= 0) && (y < comp->vid->scrn.y)) {	// inside screen
		int adr, atr;
		vid_scr_adr(vid_scr_base(comp->vid->vidPage), x, y, &adr, &atr);
		if (say)
			setMessage(QString(" %0.%1 | %2 ").arg(gethexword(adr)).arg(vid_scr_bit(x)).arg(gethexword(atr)), 3.0, OSDT_DOT);
		emit s_scradr(x, y, adr, atr);
	}
}
