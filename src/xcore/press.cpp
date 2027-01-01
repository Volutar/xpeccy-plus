#include "press.h"

#include <string.h>
#include <algorithm>
#include <vector>

#include "xcore.h"
#include "autostart.h"
#include "gamepad.h"
#include "npsync.h"

xPress press_parse(const std::string& key) {
	xPress p;
	if (key == "nmi") {
		p.kind = PRS_NMI;
	} else if (key == "power") {
		p.kind = PRS_POWER;
	} else if (key == "reset") {
		p.kind = PRS_RESET;
	} else if (key == "turbo") {
		p.kind = PRS_TURBO;
	} else if (!key.compare(0, 3, "pc:")) {
		p.kind = PRS_PC;
		p.id = getKeyIdByName(key.substr(3).c_str());
	} else if (!key.compare(0, 4, "joy:") || !key.compare(0, 5, "joyb:")) {
		p.kind = (key[3] == 'b') ? PRS_JOYB : PRS_JOY;
		const std::string rows = key.substr(key.find(':') + 1);
		size_t pos = 0, q;
		do {
			q = rows.find('+', pos);
			const std::string row = rows.substr(pos, q - pos);
			const int bit = pad_role_bit(row.c_str());
			if (!bit && p.bad.empty()) p.bad = !row.empty() ? row : !rows.empty() ? rows : key;
			p.mask |= bit;
			pos = q + 1;
		} while (q != std::string::npos);
	} else {
		p.keys = key;
		for (char& c : p.keys)
			if (c == '_') c = ' ';
	}
	return p;
}

void press_set(Computer* comp, xPress& p, int down) {
	switch (p.kind) {
		case PRS_JOY:
		case PRS_JOYB:
			x_joy_script(comp, (p.kind == PRS_JOYB) ? comp->joyb : comp->joy, p.mask, down);
			break;
		case PRS_NMI:
			x_nmi_script(comp, down);
			break;
		case PRS_POWER:		// the machine's buttons are the host's in a session
			if (down && !np_sync_guest()) xm_power_cycle();	// the Hard Reset: this thread is the emulation's
			break;
		case PRS_RESET:
			if (down && !np_sync_guest()) x_user_reset(comp, RES_DEFAULT);	// as the Reset button
			break;
		case PRS_TURBO:
			if (down && (comp->turboCount > 1) && !np_sync_guest())
				xm_turbo_step(comp, (xm_turbo_index(comp) + 1) % comp->turboCount);
			break;
		case PRS_PC: {
			const int grab = comp->keyb->grab;
			if (down && !p.ent.name) {
				p.ent = getKeyEntry(p.id);
				p.grab = grab;
			}
			x_key_grab(comp, &p.ent, down, p.grab);
			if (!np_active()) comp->keyb->grab = grab;	// the window's own, as it is now
			break;
		}
		default:
			autostart_key(comp, p.keys.c_str(), down);
			break;
	}
}

// ------------------------------------------------------------ the commands' presses

struct heldPress {
	xPress p;
	int left;		// frame ends to go, 0: till it is let go of
	bool down;
	bool up;		// let go of: up at the next frame end
};

static std::vector<heldPress> prsList;
static bool prsStep = false;		// press_frame() is walking the list: a key of the Next's may reset the machine
static bool prsDrop = false;		// ...which drops them all, once the walk is over

static QString press_joy_why(Computer* comp, const xPress& p, const npSlotRule* rule) {
	const int w = (p.kind == PRS_JOYB) ? 1 : 0;
	const QString name = QString("Joystick %0").arg(w + 1);
	if (!rule->joy[w]) return QString("You have no %0 in this session").arg(name.toLower());
	const Joystick* joy = (rule->joy[w] == NPJ_J2) ? comp->joyb : comp->joy;
	int lines = 0;
	if (comp->hw->id == HW_ZXNEXT) lines = XJ_ALL;
	else if (comp->hw->id == HW_ALF) lines = 0x1f;
	else if (joy->type != XJ_NONE) lines = joy_lines(joy);
	if (!lines && !w && (comp->joyb->type == XJ_FULLER)) return QString("Use joyb for the Fuller joystick");
	if (!lines) return QString("%0 is off in Options").arg(name);
	if (!p.bad.empty())
		return QString("%0 is not a direction or a button (up, down, left, right, fire, fire2...)").arg(QString::fromStdString(p.bad));
	const char* none = pad_role_word(p.mask & ~lines);
	return none ? QString("%0 has no %1").arg(name, none) : QString();
}

static QString press_keys_why(Computer* comp, const QString& key, const xPress& p) {
	if (key == "enter") return QString("Enter is E");
	if (key == "space") return QString("Space is _");
	for (const QChar ch : key) {
		const int c = (ch == '_') ? ' ' : ch.toLatin1();
		const int of = kbd_zx_key(c);
		if ((of == 1) || ((of == 2) && (comp->hw->id == HW_ROBIK))) continue;
		if ((c >= 'A') && (c <= 'Z'))
			return QString("%0: keys are small letters; E is Enter, C Caps Shift, S Symbol Shift").arg(ch);
		return QString("%0: no such key").arg(ch);
	}
	if (p.keys.size() >= KEYSEQ_MAXLEN) return QString("Too many keys at once");
	return QString();
}

static QString press_pc_why(Computer* comp, const QString& key, const xPress& p) {
	const keyEntry ent = getKeyEntry(p.id);
	if (p.id == ENDKEY) return QString("%0: no such key").arg(key);
	if (hw_reads_pc_kbd(comp->hw) || (comp->hw->id == HW_ZXNEXT)) return QString();
	if (ent.zxKey[0] || (comp->keyb->grab && ent.extKey[0])) return QString();
	return QString("%0: this machine has no such key").arg(key);
}

static QString press_why(Computer* comp, const QString& key, const xPress& p) {
	if (comp->rzx.play) return QString("An RZX recording is playing, and presses the keys itself");
	const npSlotRule* rule = np_hands_rule();
	if (!rule) return QString("You only watch this session");
	switch (p.kind) {
		case PRS_JOY:
		case PRS_JOYB:
			return press_joy_why(comp, p, rule);
		case PRS_NMI:
			return rule->nmi ? QString() : QString("You have no NMI button in this session");
		case PRS_PC:
		case PRS_KEYS:
			if (!rule->keys) return QString("You have no keyboard in this session");
			if (comp->hw->id == HW_ALF) return QString("This machine has no keyboard");
			return (p.kind == PRS_PC) ? press_pc_why(comp, key, p) : press_keys_why(comp, key, p);
	}
	return QString("%0: not a key").arg(key);
}

// Keys written together are pressed in one step, and each let go of by itself
static std::vector<xPress> press_apart(const xPress& p) {
	if (p.kind != PRS_KEYS) return {p};
	std::vector<xPress> res;
	for (size_t i = 0; i < p.keys.size(); i++) {
		if (p.keys.find(p.keys[i]) != i) continue;
		res.push_back(p);
		res.back().keys = p.keys[i];
	}
	return res;
}

static void press_mark(size_t i) {
	if (prsList[i].down) prsList[i].up = true;
	else prsList.erase(prsList.begin() + i);
}

// Let go of p, of a joystick whatever it holds. false: held nowhere
static bool press_let(const xPress& p) {
	bool met = false;
	for (size_t i = prsList.size(); i-- > 0;) {
		const heldPress& h = prsList[i];
		if (h.up || (h.p.kind != p.kind) || (h.p.id != p.id) || (h.p.keys != p.keys)) continue;
		press_mark(i);
		met = true;
	}
	return met;
}

QString press_add(Computer* comp, const QString& key, int frames) {
	const xPress p = press_parse(key.toStdString());
	const QString why = press_why(comp, key, p);
	if (!why.isEmpty()) return why;
	const bool joy = (p.kind == PRS_JOY) || (p.kind == PRS_JOYB);
	std::vector<xPress> add = press_apart(p);
	if (!frames && !joy) {			// held so already: nothing more to hold
		add.erase(std::remove_if(add.begin(), add.end(), [](const xPress& a) {
			return std::any_of(prsList.begin(), prsList.end(), [&](const heldPress& h) {
				return !h.left && !h.up && (h.p.kind == a.kind) && (h.p.id == a.id) && (h.p.keys == a.keys);
			});
		}), add.end());
	}
	int count = (int)add.size();
	for (const heldPress& h : prsList) count += !h.up && !(joy && (h.p.kind == p.kind));
	if (count > PRESS_COUNT) return QString("Too many keys and buttons are held already");
	if (joy) press_let(p);			// what it held before
	for (const xPress& a : add) prsList.push_back({a, frames, false, false});
	return QString();
}

QString press_release(const QString& key) {
	if (key == "all") {
		for (size_t i = prsList.size(); i-- > 0;) press_mark(i);
		return QString();
	}
	xPress p = press_parse(key.toStdString());
	if ((key == "joy") || (key == "joyb")) {
		p = xPress();
		p.kind = (key == "joy") ? PRS_JOY : PRS_JOYB;
	} else if ((p.kind == PRS_JOY) || (p.kind == PRS_JOYB)) {
		return QString("Use %0 none to let go of the joystick").arg((p.kind == PRS_JOY) ? "joy" : "joyb");
	}
	QString none;
	for (const xPress& a : press_apart(p))
		if (!press_let(a)) none += (p.kind != PRS_KEYS) ? key : (a.keys == " ") ? "_" : a.keys.c_str();
	return none.isEmpty() ? none : QString("%0 is not held by a command").arg(none);
}

// A contact that two of them hold goes down with the first and up with the last; the matrix
// counts its keys by itself. n: the others are the list's first n, all of it or, while the
// whole list is pressed again, those already done
static void press_put(Computer* comp, xPress& p, int down, size_t n) {
	const int mask = p.mask;
	for (size_t i = 0; (i < n) && (p.kind != PRS_KEYS); i++) {
		const heldPress& h = prsList[i];
		if (!h.down || (h.p.kind != p.kind) || (h.p.id != p.id)) continue;
		if ((p.kind == PRS_PC) || (p.kind == PRS_NMI)) {
			p.ent = h.p.ent;	// the last of them lets go of what the first pressed
			p.grab = h.p.grab;
			return;
		}
		if (!down) p.mask &= ~h.p.mask;
	}
	press_set(comp, p, down);
	p.mask = mask;
}

void press_drop(Computer* comp) {
	emu_lock();
	if (prsStep) {
		prsDrop = true;
		emu_unlock();
		return;
	}
	while (!prsList.empty()) {
		heldPress h = prsList.back();
		prsList.pop_back();
		if (h.down && comp) press_put(comp, h.p, 0, prsList.size());
	}
	emu_unlock();
}

// end: a frame has ended, which the counts go by
static void press_step(Computer* comp, bool end) {
	if (prsList.empty()) return;
	prsStep = true;
	for (size_t i = 0; i < prsList.size();) {
		heldPress& h = prsList[i];
		if (!h.down) {
			press_put(comp, h.p, 1, prsList.size());
			h.down = true;
		} else if (h.up || (end && h.left && (--h.left <= 0))) {
			xPress p = h.p;
			prsList.erase(prsList.begin() + i);
			press_put(comp, p, 0, prsList.size());
			continue;
		}
		i++;
	}
	prsStep = false;
	if (prsDrop) press_drop(comp);
	prsDrop = false;
}

void press_frame(Computer* comp) {
	press_step(comp, true);
}

void press_start(Computer* comp) {
	press_step(comp, false);
}

// A function key of the Next's stays up: to its board one pressed again is another press,
// of a reset too
void press_again(Computer* comp) {
	emu_lock();
	for (size_t i = 0; i < prsList.size(); i++) {
		heldPress& h = prsList[i];
		if (!h.down || ((h.p.kind != PRS_KEYS) && (h.p.kind != PRS_PC))) continue;
		if ((h.p.kind == PRS_PC) && (comp->hw->id == HW_ZXNEXT) && (h.p.id >= XKEY_F1) && (h.p.id <= XKEY_F10)) continue;
		press_put(comp, h.p, 1, i);
	}
	emu_unlock();
}

void press_keep(Computer* comp) {
	np_in_keep(1);
	for (size_t i = 0; i < prsList.size(); i++)
		if (prsList[i].down) press_put(comp, prsList[i].p, 1, i);
	np_in_keep(0);
}

bool press_typing() {
	for (const heldPress& h : prsList)
		if ((h.p.kind == PRS_KEYS) || (h.p.kind == PRS_PC)) return true;
	return false;
}
