#include "fileassoc.h"

const QList<xFaType>& fa_types() {
	// the x-spectrum-* names shared-mime-info 2.5 has, and ours made alike. packaging/
	// xpeccy-plus-mime.xml and xpeccy-plus.desktop list the same, without the shared ones
	static const QList<xFaType> tab = {
		{"szx", "SZX snapshot", FAG_SNAP, "application/x-spectrum-szx", false},
		{"z80", "Z80 snapshot", FAG_SNAP, "application/x-spectrum-z80", false},
		{"sna", "SNA snapshot", FAG_SNAP, "application/x-spectrum-sna", false},
		{"spg", "SPG snapshot", FAG_SNAP, "application/x-spectrum-spg", false},
		{"nex", "NEX program", FAG_SNAP, "application/x-spectrum-nex", false},
		{"snx", "SNX snapshot", FAG_SNAP, "application/x-spectrum-snx", false},
		{"tap", "TAP tape", FAG_TAPE, "application/x-spectrum-tap", false},
		{"tzx", "TZX tape", FAG_TAPE, "application/x-spectrum-tzx", false},
		{"pzx", "PZX tape", FAG_TAPE, "application/x-spectrum-pzx", false},
		{"trd", "TRD disk", FAG_DISK, "application/x-spectrum-trd", false},
		{"scl", "SCL disk", FAG_DISK, "application/x-spectrum-scl", false},
		{"fdi", "FDI disk", FAG_DISK, "application/x-spectrum-fdi", false},
		{"udi", "UDI disk", FAG_DISK, "application/x-spectrum-udi", false},
		{"td0", "TD0 disk", FAG_DISK, "application/x-spectrum-td0", false},
		{"dsk", "DSK disk", FAG_DISK, "application/x-spectrum-dsk", false},
		{"hfe", "HFE disk", FAG_DISK, "application/x-hfe-floppy-image", true},
		{"rzx", "RZX recording", FAG_OTHER, "application/x-spectrum-rzx", false},
		{"pok", "POK cheats", FAG_OTHER, "application/x-spectrum-pok", false},
		{"wav", "WAV sound", FAG_SHARED, "audio/x-wav;audio/vnd.wave", true},
		{"rom", "ROM cartridge", FAG_SHARED, "application/x-spectrum-rom", false},
		{"bin", "BIN cartridge", FAG_SHARED, "application/x-spectrum-bin", false},
		{"ima", "IMA disk", FAG_SHARED, "application/x-spectrum-ima", false},
		{"img", "IMG disk", FAG_SHARED, "application/vnd.efi.img;application/x-raw-disk-image", true},
	};
	return tab;
}

xFaState fa_state(const xFaType& type) {
	return fa_states({type}).first();
}

#if !defined(_WIN32) && !defined(__linux__)

bool fa_able() {return false;}
QList<xFaState> fa_states(const QList<xFaType>& types) {
	QList<xFaState> res;
	for (int i = 0; i < types.size(); i++) res.append(xFaState());
	return res;
}
QString fa_apply(const QList<xFaType>&, const QList<xFaType>&) {return QString();}
QString fa_gone(const QStringList&) {return QString();}
QString fa_repair(const QString&) {return QString();}
void fa_settings() {}

#endif
