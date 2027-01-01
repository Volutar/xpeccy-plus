#include "press.h"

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
		std::string rows = key.substr(key.find(':') + 1) + "+";
		size_t pos = 0, q;
		while ((q = rows.find('+', pos)) != std::string::npos) {
			p.mask |= pad_role_bit(rows.substr(pos, q - pos).c_str());
			pos = q + 1;
		}
	} else {
		p.keys = key;
		for (char& c : p.keys)
			if (c == '_') c = ' ';
	}
	return p;
}

void press_set(Computer* comp, const xPress& p, int down) {
	switch (p.kind) {
		case PRS_JOY:
		case PRS_JOYB: {
			Joystick* joy = (p.kind == PRS_JOYB) ? comp->joyb : comp->joy;
			if (np_active()) x_joy(comp, joy, p.mask, down);
			else if (down) joyPress(joy, p.mask);
			else joyRelease(joy, p.mask);
			break;
		}
		case PRS_NMI:
			if (np_active()) np_in_nmi(down);
			else comp_irq(down ? IRQ_NMI : IRQ_NMI_UP, comp);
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
			keyEntry ent = getKeyEntry(p.id);
			x_key(comp, &ent, down);
			break;
		}
		default:
			autostart_key(comp, p.keys.c_str(), down);
			break;
	}
}
