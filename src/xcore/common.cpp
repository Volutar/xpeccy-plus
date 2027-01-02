#include <string>
#include <vector>
#include <sstream>
#include <stdlib.h>
#include <math.h>
#include <QString>
#include <QDir>
#include <QFile>
#include <QMutex>
#include <QDateTime>

#include "xcore.h"
#include "sound.h"
#include "pacing.h"
#include "autostart.h"
#include "press.h"
#include "fastload.h"
#include "cheats.h"
#include "vidrec.h"
#include "npsync.h"
#include "framelate.h"
#include "../filer.h"

#ifdef _WIN32
#include <windows.h>
#endif

static const char* hexhalf = "0123456789ABCDEF";
// static char hexbuf[5] = {'0','0','0','0',0x00};

// unsigned, or a negative number never shifts down to zero and this spins
// until the string eats the memory
QString formbufword(int num) {
	QString res;
	unsigned int val = (unsigned int)num;
	while (val) {
		res.prepend(hexhalf[val & 0x0f]);
		val >>= 4;
	}
	return res;
}

QString gethexint(int num) {
	QString res = formbufword(num);
	return res.rightJustified(8, '0');
}

QString gethex6(int num) {
	QString res = formbufword(num & 0xffffff);
	return res.rightJustified(6, '0');
}

// Resets the user asked for, counted for whoever wants to know one happened.
// Kept out of the machine: rewind and run-ahead put that back, and the count
// would go back with it.
std::atomic<int> xUserResets(0);

// Every write to the machine's keyboard from the gui goes under the emulation's
// lock: the emulation thread runs the ps/2 repeat and reads the scancode log
// meanwhile, and run-ahead puts the whole keyboard back as it was. In a netplay
// session none of it reaches the machine from here: it goes into this side's slot,
// which the emulation thread applies at the frame end (npsync.h).
void x_key_grab(Computer* comp, keyEntry* ent, int press, int grab) {
	if (np_active()) {
		np_in_key(ent, press, grab);
		return;
	}
	cbHwKey cb = press ? comp->hw->keyp : comp->hw->keyr;
	if (!cb) return;
	x_input_bump();
	emu_lock();
	comp->keyb->grab = grab ? 1 : 0;
	cb(comp, ent);
	emu_unlock();
}

void x_key(Computer* comp, keyEntry* ent, int press) {
	x_key_grab(comp, ent, press, comp->keyb->grab);
}

bool key_same(const keyEntry* a, const keyEntry* b) {
	if (a->key != b->key) return false;
	if (a->key && (a->key != ENDKEY)) return true;
	return !memcmp(a->zxKey, b->zxKey, sizeof(a->zxKey));
}

// What the hands hold down. All the keys let go of at once (the Console opened), the finger's
// own release comes later: it is none to the machine, where a command may hold the same key
typedef struct {
	keyEntry ent;
	int grab;			// as it was pressed
} handKey;

static std::vector<handKey> handKeys;
static QMutex handMx;

void x_key_hand(Computer* comp, keyEntry* ent, int press, int grab) {
	emu_lock();			// the list and the machine at once, for x_hands_keep()
	bool known = true;
	{
		QMutexLocker lk(&handMx);
		if (press) {
			handKeys.push_back({*ent, grab});
		} else {
			size_t i = 0;
			while ((i < handKeys.size()) && !key_same(&handKeys[i].ent, ent)) i++;
			known = (i < handKeys.size());
			if (known) handKeys.erase(handKeys.begin() + i);
		}
	}
	if (known) x_key_grab(comp, ent, press, grab);
	emu_unlock();
}

std::atomic<unsigned> xKeysGone(0);

// one by one: a PC keyboard keeps its Shift flags and the codes of its keys, which
// kbdReleaseAll() knows nothing of
static void hands_up(Computer* comp, std::vector<handKey>& keys) {
	if (!comp || !hw_reads_pc_kbd(comp->hw)) return;
	for (handKey& k : keys) x_key_grab(comp, &k.ent, 0, comp->keyb->grab);
}

void x_keys_gone() {
	if (np_active()) return;	// the slot holds them still
	emu_lock();
	xKeysGone.fetch_add(1);
	std::vector<handKey> keys;
	{
		QMutexLocker lk(&handMx);
		keys.swap(handKeys);
	}
	hands_up(conf.zx, keys);
	emu_unlock();
}

void x_kbd_release_all(Keyboard* kbd) {
	emu_lock();
	xKeysGone.fetch_add(1);
	std::vector<handKey> keys;
	{
		QMutexLocker lk(&handMx);
		keys.swap(handKeys);
	}
	if (np_active()) {
		np_in_release_all();
	} else {
		hands_up(conf.zx, keys);
		kbdReleaseAll(kbd);
	}
	press_again(conf.zx);		// with no frame between: the machine sees them held on
	emu_unlock();
}

void x_kbd_raw(Keyboard* kbd, keyEntry* ent, int press) {
	if (np_active()) {
		np_in_key_raw(ent, press);
		return;
	}
	emu_lock();
	if (press) kbd_press(kbd, ent);
	else kbd_release(kbd, ent);
	emu_unlock();
}

void x_nxrow(Keyboard* kbd, int row, int col, int press) {
	if (np_active()) {
		np_in_nxrow(row, col, press);
		return;
	}
	emu_lock();
	if (press) kbd->nxKeys[row & 7] |= (1 << col);
	else kbd->nxKeys[row & 7] &= ~(1 << col);
	emu_unlock();
}

// what the hands and a script hold on each joystick: a contact goes up when neither does
static int joyHeld[2][2];

static void x_joy_by(int who, Computer* comp, Joystick* joy, int mask, int press) {
	// Only the Next reads these four. Held on another machine, they would make an older build's checksum differ
	if (press && (comp->hw->id != HW_ZXNEXT)) mask &= ~XJ_NEXT;
	const int w = (joy == comp->joyb) ? 1 : 0;
	emu_lock();
	if (press) {
		joyHeld[who][w] |= mask;
	} else {
		joyHeld[who][w] &= ~mask;
		mask &= ~joyHeld[!who][w];
	}
	if (np_active()) np_in_joy(w, mask, press);
	else if (press) joyPress(joy, mask);
	else joyRelease(joy, mask);
	emu_unlock();
}

void x_joy(Computer* comp, Joystick* joy, int mask, int press) {
	x_joy_by(0, comp, joy, mask, press);
}

void x_joy_script(Computer* comp, Joystick* joy, int mask, int press) {
	x_joy_by(1, comp, joy, mask, press);
}

int x_joy_script_only(Computer* comp, Joystick* joy) {
	const int w = (joy == comp->joyb) ? 1 : 0;
	return joyHeld[1][w] & ~joyHeld[0][w];
}

void x_hands_keep() {
	std::vector<handKey> keys;
	{
		QMutexLocker lk(&handMx);
		keys = handKeys;
	}
	np_in_keep(1);
	for (const handKey& k : keys) np_in_key(&k.ent, 1, k.grab);
	for (int w = 0; w < 2; w++)
		if (joyHeld[0][w]) np_in_joy(w, joyHeld[0][w], 1);
	np_in_keep(0);
}

// the buttons and the wheel by netplay; the directions are the window's own, it
// moves the counters by them (x_mouse_move)
static int x_mouse_bit(int wut) {
	switch (wut) {
		case XM_LMB: return 1;
		case XM_RMB: return 2;
		case XM_MMB: return 4;
	}
	return 0;
}

void x_mouse_press(Computer* comp, int wut, int val) {
	int bit = np_active() ? x_mouse_bit(wut) : 0;
	if (bit) {
		np_in_mouse_btn(bit, 1);
	} else if (np_active() && ((wut == XM_WHEELUP) || (wut == XM_WHEELDN))) {
		np_in_mouse_wheel((wut == XM_WHEELDN) ? 1 : -1);
	} else {
		mousePress(comp->mouse, wut, val);
	}
}

void x_mouse_release(Computer* comp, int wut) {
	if (np_active() && x_mouse_bit(wut)) np_in_mouse_btn(x_mouse_bit(wut), 0);
	else mouseRelease(comp->mouse, wut);
}

// The host's moves (window, pads, auto move) scaled by its own sensitivity, the
// fraction left carried to the next; the machine reads its counters as they are
static double sensRemX = 0.0;
static double sensRemY = 0.0;
static QMutex sensMx;		// the window's moves and a pad's (the emulation thread's)

void x_mouse_move(Computer* comp, int dx, int dy) {
	if (!dx && !dy) return;
	{
		QMutexLocker lk(&sensMx);
		double fx = dx * comp->mouse->sensitivity + sensRemX;
		double fy = dy * comp->mouse->sensitivity + sensRemY;
		dx = (int)fx;
		dy = (int)fy;
		sensRemX = fx - dx;
		sensRemY = fy - dy;
	}
	if (!dx && !dy) return;
	if (np_active()) {
		np_in_mouse_move(dx, dy);
		return;
	}
	x_input_bump();
	comp->mouse->xpos += dx;
	comp->mouse->ypos += dy;
}

void x_mouse_release_all(Computer* comp) {
	if (np_active()) {
		for (int b = 1; b <= 4; b <<= 1) np_in_mouse_btn(b, 0);
		comp->mouse->autox = 0;		// the window's own
		comp->mouse->autoy = 0;
		return;
	}
	mouseReleaseAll(comp->mouse);
}

// the button by the hands and by a script, as a joystick's contact above
static bool nmiHeld[2];

// the Next raises it on the CPU at once
static void x_nmi_by(int who, Computer* comp, int press) {
	emu_lock();
	nmiHeld[who] = press;
	if (press || !nmiHeld[!who]) {
		if (np_active()) np_in_nmi(press);
		else comp_irq(press ? IRQ_NMI : IRQ_NMI_UP, comp);
	}
	emu_unlock();
}

void x_nmi(Computer* comp, int press) {
	x_nmi_by(0, comp, press);
}

void x_nmi_script(Computer* comp, int press) {
	x_nmi_by(1, comp, press);
}

void x_user_reset(Computer* comp, int res) {
	xUserResets.fetch_add(1);
	x_state_replaced();
	compUserReset(comp, res);
}

static void x_state_forget();

// A reset key of the Next's own keyboard (F1, F4, F9 with a digit) is the user resetting
// too: the machine has reset itself, what the app kept for it goes as above. In a netplay
// session it is no session event: the machine did it, from its keys, on every side
static void x_board_reset(Computer*) {
	xUserResets.fetch_add(1);
	x_state_forget();
}

static struct boardHooks {
	boardHooks() {next_board_reset = x_board_reset;}
} boardHooksSet;

std::function<void(bool replaced)> x_view_end;

// What was kept for the machine as it stood goes when it is reset, switched or
// loaded over: the fast-loading wind back would bring the old state back,
// autostart would go on typing into whatever came instead, and the cheats that
// were on are gone with the memory they were in. autostart_arm()
// resets through x_user_reset() too, before it arms, so it does not cancel itself.
void x_state_replaced() {
	np_event(NPV_STATE);
	x_state_forget();
}

static void x_state_forget() {
	x_input_bump();
	flate_restart();	// the time it took is no late frame
	snd_drop();		// the old machine's sound
	autostart_cancel();
	// a guest's are in its slot and go on: the host's every poke or tape brings a STATE
	if (!np_sync_guest()) press_drop(conf.zx);
	if (x_view_end) x_view_end(true);
	fastload_forget();
	cheats_forget();
	// a breakpoint hit not acted on yet (a stop the redraw ran into) was the
	// old machine's
	if (conf.zx) comp_brk_clear(conf.zx);
	labels_rom_scan(conf.zx);		// another machine's ROM
}

// Another tape or disk, the machine as it was: its sound goes on and the pokes stay
// in the memory they are in. Run-ahead's frames were made with the old medium, and
// autostart would go on typing at the old one's loader.
void x_media_replaced() {
	np_event(NPV_MEDIA);
	x_input_bump();
	flate_restart();
	autostart_cancel();
	fastload_forget();
}

QString gethexword(int num) {
	QString res = formbufword(num & 0xffff);
	return res.rightJustified(4, '0');
}

QString gethexbyte(int num) {
	QString res = formbufword(num & 0xff);
	return res.rightJustified(2, '0');
}

// The debugger's numbers. An address keeps five characters in every form
// (#8000, $8000, 8000h, 32768), so a column holds either: a decimal one is
// padded with spaces, never zeros. A value is not padded in decimal.

int dbg_hexfmt() {
	return (conf.dbg.numfmt == CPU_NUM_DEC) ? conf.dbg.hexfmt : conf.dbg.numfmt;
}

void dbg_set_numfmt(int fmt) {
	conf.dbg.numfmt = fmt;
	if (fmt != CPU_NUM_DEC) conf.dbg.hexfmt = fmt;
}

void dbg_sign(int fmt, QString* pre, QString* post) {
	pre->clear();
	post->clear();
	switch (fmt) {
		case CPU_NUM_DEC: break;
		case CPU_NUM_H: *post = "h"; break;
		case CPU_NUM_DOLLAR: *pre = "$"; break;
		default: *pre = "#"; break;
	}
}

QString dbg_num_in(int val, int hexDigits, int fmt, int decDigits) {
	if (fmt == CPU_NUM_DEC)
		return QString::number(val).rightJustified(decDigits, ' ');
	QString pre, post;
	dbg_sign(fmt, &pre, &post);
	return pre + formbufword(val).rightJustified(hexDigits, '0') + post;
}

QString dbg_num(int val, int hexDigits, int decDigits) {
	return dbg_num_in(val, hexDigits, conf.dbg.numfmt, decDigits);
}

QString dbg_hex(int val, int digits) {
	return dbg_num_in(val, digits, dbg_hexfmt());
}

QString dbg_adr(int adr) {
	return dbg_num(adr & 0xffff, 4, 5);
}

QString dbg_word(int val) {
	return dbg_num(val & 0xffff, 4);
}

QString dbg_byte(int val) {
	return dbg_num(val & 0xff, 2);
}

QString dbg_abs(int adr) {
	return (adr > 0xffff) ? dbg_num(adr, 6) : dbg_adr(adr);
}

QString dbg_abs_t(int adr) {
	return (adr > 0xffff) ? dbg_num(adr, 6) : dbg_word(adr);
}

// a port: four hex digits for a full one, two for one decoded by its low byte
QString dbg_port(int port, int mask) {
	return dbg_num(port & 0xffff, (mask > 0xff) ? 4 : 2);
}

bool is_hex_char(QChar chr) {
	int c = chr.toLower().unicode();
	return ((c >= '0') && (c <= '9')) || ((c >= 'a') && (c <= 'f'));
}

// what a typed text is once its hex sign is taken off: "#START" -> "START",
// "DRAWh" -> "DRAW"
QString dbg_num_unsign(QString str) {
	str = str.trimmed();
	if (str.startsWith('#') || str.startsWith('$')) return str.mid(1);
	if (str.startsWith("0x", Qt::CaseInsensitive)) return str.mid(2);
	if ((str.size() > 1) && str.endsWith('h', Qt::CaseInsensitive)) str.chop(1);
	return str;
}

// One rule for a number typed into the debugger: a hex sign - #, $ or 0x in
// front, h behind - makes it hex, none decimal; a leading zero is not octal
int dbg_num_parse(QString str, bool* ok) {
	str = str.trimmed();
	QString dig = dbg_num_unsign(str);
	bool hex = (dig != str);
	bool good = !dig.isEmpty();
	for (QChar chr : dig) {
		if (hex ? !is_hex_char(chr) : ((chr < QChar('0')) || (chr > QChar('9')))) good = false;
	}
	int val = good ? dig.toInt(&good, hex ? 16 : 10) : 0;
	if (ok) *ok = good;
	return good ? val : 0;
}

// A typed address: a label, a number by the one rule, or a label behind a
// sign the typing put there. lab gets the label, type -1 for a number; name
// the label's name as found
bool dbg_read_adr(const QString& txt, int* val, xAdr* lab, QString* name) {
	xAdr xa = find_label(txt.trimmed());
	QString nm = txt.trimmed();
	bool ok = false;
	if (xa.type < 0) {
		*val = dbg_num_parse(txt, &ok);
		if (!ok) {
			nm = dbg_num_unsign(txt);
			xa = find_label(nm);
		}
	}
	if (lab) *lab = xa;
	if (xa.type < 0) return ok;
	*val = label_home(xa).adr;
	if (name) *name = nm;
	return true;
}

const char* numFmtNames[] = {"hash", "dollar", "suffix", "decimal", NULL};	// CPU_NUM_* order

const char* dbg_numfmt_name(int fmt) {
	return ((fmt >= CPU_NUM_HASH) && (fmt <= CPU_NUM_DEC)) ? numFmtNames[fmt] : numFmtNames[0];
}

int dbg_numfmt_parse(const std::string& name) {
	for (int i = CPU_NUM_HASH; i <= CPU_NUM_DEC; i++) {
		if (name == numFmtNames[i]) return i;
	}
	return -1;
}

// A watched port written with four digits is the address on the bus as it is;
// two digits mean a byte port, compared by its low byte alone. It is the number
// of digits that says which, so the width travels in the mask and the two
// round-trip through the profile file

QString getPortString(int port, int mask) {
	return (mask > 0xff) ? gethexword(port) : gethexbyte(port);
}

bool parsePort(const QString& str, int* port, int* mask) {
	QString txt = str.trimmed();
	bool ok = false;
	int prt = txt.toInt(&ok, 16);
	if (!ok || (prt <= 0) || (txt.size() > 4)) return false;
	*port = prt;
	*mask = (txt.size() > 2) ? 0xffff : 0xff;
	return true;
}

QString gethexshift(char shft) {
	QString str = (shft < 0) ? "-" : "+";
	if (shft < 0)
		shft = 256 - shft;
	str.append(gethexbyte(shft & 0x7f));
	return str;
}

QString getdecshift(char shft) {
	QString str = (shft < 0) ? "-" : "+";
	if (shft < 0)
		shft = 256 - shft;
	str.append(QString::number(shft & 0x7f));
	return str;
}

QString getbinbyte(uchar num) {
	return QString::number(num+0x100,2).right(8).toUpper();
}

std::string int2str(int num) {
	std::stringstream str;
	str<<num;
	return str.str();
}

std::string float2str(float num) {
	std::stringstream str;
	str<<num;
	return str.str();
}

int toPower(int src) {
	int dst = 1;
	while (dst < src)
		dst <<= 1;
	return dst;
}

int toLimits(int src, int min, int max) {
	if (src < min) return min;
	if (src > max) return max;
	return src;
}

int getRanged(const char* str, int min, int max) {
	int res = atoi(str);
	return toLimits(res, min, max);
}

double absd(double v) {
	return (v < 0) ? -v : v;
}

std::string getTimeString(int tsec) {
	int tmin = tsec / 60;
	tsec -= tmin * 60;
	std::string res(int2str(tmin));
	res += ":";
	if (tsec < 10) res += "0";
	res += int2str(tsec);
	return res;
}

void setFlagBit(bool cond, int* val, int mask) {
	if (cond) {
		*val |= mask;
	} else {
		*val &= ~mask;
	}
}

// The folder is kept as UTF-8. One that is gone - or a driveless one an older
// build wrote, run from another drive - is not a reason to lose the shot.
QString shot_dir() {
	QString dir = QString::fromStdString(conf.scrShot.dir);
	if (!dir.isEmpty() && QDir(dir).exists()) return dir;
	// once per folder: a screenshot breakpoint may hit every frame, and it
	// comes from the emulation thread
	static QMutex mx;
	static bool told = false;
	static std::string toldDir;
	QMutexLocker lock(&mx);
	if (!told || (toldDir != conf.scrShot.dir)) {
		told = true;
		toldDir = conf.scrShot.dir;
		xlog(XLG_APP, XLL_WARN, "no screenshot folder '%s', saving to home", conf.scrShot.dir.c_str());
	}
	return QDir::homePath();
}

// A new file in the screenshot folder, named by the template as a video is.
// %n is the first number free for that name; a name with no %n that is taken
// gets " 2", " 3"..., so a shot never writes over another.
QString shot_path(const QString& ext) {
	QDir dir(shot_dir());
	QString tpl = QString::fromStdString(conf.scrShot.name).trimmed();
	if (tpl.isEmpty()) tpl = SHOT_NAME_DEF;
	QString image = media_image_name();
	QDateTime when = QDateTime::currentDateTime();
	QString dot = "." + ext;
	if (!tpl.contains("%n")) {
		QString name = vrec_file_name(tpl, image, when);
		QString path = dir.filePath(name + dot);
		for (int i = 2; QFile::exists(path); i++)
			path = dir.filePath(QString("%0 %1%2").arg(name).arg(i).arg(dot));
		return path;
	}
	// counted on from the last number the name had: a breakpoint that shoots
	// every frame is not a walk from 001 over all the files each time
	static QMutex mx;
	static QString lastKey;
	static int lastNum = 0;
	QMutexLocker lock(&mx);
	QString key = dir.filePath(vrec_file_name(tpl, image, when, 1)) + dot;
	int n = (key == lastKey) ? lastNum + 1 : 1;
	QString path;
	while (QFile::exists(path = dir.filePath(vrec_file_name(tpl, image, when, n) + dot)))
		n++;
	lastKey = key;
	lastNum = n;
	return path;
}

// a number typed by the user, by the debugger's one rule
int str_num(QString str, bool* ok) {
	return dbg_num_parse(str, ok);
}

bool str2bool(std::string v) {
	return !(v=="n" || v=="N" || v=="0" || v=="no" || v=="NO" || v=="false" || v=="FALSE" || v=="off" || v=="OFF");
}

std::vector<std::string> splitstr(std::string str,const char* spl) {
	size_t pos;
	std::vector<std::string> res;
	pos = str.find_first_of(spl);
	while (pos != std::string::npos) {
		res.push_back(str.substr(0,pos));
		str = str.substr(pos+1);
		pos = str.find_first_of(spl);
	}
	res.push_back(str);
	return res;

}

// "name:12:34" -> the name, and at most `most` numbers from its end. Only fields
// that are all digits count, so the colon of a drive letter, or one inside a
// file name, stays in the name. An empty field counts as 0, as it always did.

std::string split_tail_nums(const std::string& val, int most, std::vector<int>& nums) {
	std::string name = val;
	nums.clear();
	while ((int)nums.size() < most) {
		size_t pos = name.rfind(':');
		if (pos == std::string::npos) break;
		std::string fld = name.substr(pos + 1);
		if (fld.find_first_not_of("0123456789") != std::string::npos) break;
		nums.insert(nums.begin(), atoi(fld.c_str()));
		name.erase(pos);
	}
	return name;
}

// The code page Windows itself uses for 8-bit text. Under the UTF-8 manifest GetACP() is
// 65001, but the system's own one is still what older builds and media wrote.
#ifdef _WIN32
unsigned int sys_codepage() {
	static unsigned int cp = 0;
	if (!cp) {
		DWORD num = 0;
		cp = GetLocaleInfoW(LOCALE_SYSTEM_DEFAULT, LOCALE_IDEFAULTANSICODEPAGE | LOCALE_RETURN_NUMBER,
			(LPWSTR)&num, sizeof(num) / sizeof(WCHAR)) ? num : CP_ACP;
	}
	return cp;
}
#endif

QString sys_8bit(const QByteArray& raw) {
#ifdef _WIN32
	if (raw.isEmpty()) return QString();
	int len = MultiByteToWideChar(sys_codepage(), 0, raw.constData(), raw.size(), NULL, 0);
	std::wstring wide(len, 0);
	MultiByteToWideChar(sys_codepage(), 0, raw.constData(), raw.size(), &wide[0], len);
	return QString::fromStdWString(wide);
#else
	return QString::fromLocal8Bit(raw);
#endif
}

QString text_8bit(const QByteArray& raw) {
	QString txt = QString::fromUtf8(raw);
	return (txt.toUtf8() == raw) ? txt : sys_8bit(raw);
}

std::string local_8bit(const std::string& raw) {
#ifdef _WIN32
	if (GetACP() != sys_codepage())		// UTF-8 by the manifest: the two may differ
		return text_8bit(QByteArray::fromStdString(raw)).toLocal8Bit().constData();
#endif
	return raw;
}

void ltrim(std::string& str) {
	size_t pos;
	pos = str.find_first_not_of(' ');
	str.erase(0,pos);
}

void rtrim(std::string& str) {
	size_t pos;
	pos = str.find_last_not_of(' ');
	if (pos == std::string::npos) return;
	str.erase(pos+1,std::string::npos);
}

void trim(std::string& str) {
	ltrim(str);
	rtrim(str);
}

std::pair<std::string,std::string> splitline(std::string line, char delim) {
	size_t pos;
	std::pair<std::string,std::string> res;
	do {pos = line.find("\r"); if (pos!=std::string::npos) line.erase(pos);} while (pos!=std::string::npos);
	do {pos = line.find("\n"); if (pos!=std::string::npos) line.erase(pos);} while (pos!=std::string::npos);
	res.first = "";
	res.second = "";
	pos = line.find(delim);
	if (pos!=std::string::npos) {
		res.first = std::string(line,0,pos);
		res.second = std::string(line,pos+1);
	} else {
		res.first = line;
		res.second = "";
	}
	trim(res.first);
	trim(res.second);
	return res;
}

// A file that ships inside the binary with one of the user's own beside it.
// `kind` is the folder the two share - palettes, shaders, styles, keymaps,
// machines. The list a user picks from is both, and for everything read through
// xres_path() the config directory wins outright on a name collision; machines
// read the two halves apart (xres_dir/xres_root) so that the user's file can
// patch the built-in one instead of hiding it.

#define	XRES_ROOT	":/res/"

QString xres_dir(const char* kind) {
	return QString::fromLocal8Bit(conf.path.confDir.c_str()) + SLASH + kind;
}

// The overclock scale: the cpu gets a multiplier and the frame rate does not move.
// Slow motion and fast forward are a setting of their own and stay as they are.

double xspeed_mult(int pos) {
	return (double)(1 << toLimits(pos, 0, XSPD_MAX));
}

void xspeed_set(int pos) {
	pos = toLimits(pos, 0, xspeed_max());
	if (!conf.zx) return;
	emu_lock();		// the change and its event with no frame end between
	compSetTurbo(conf.zx, xspeed_mult(pos));
	ts_bus_anew(conf.zx);
	np_event(NPV_SPEED);
	emu_unlock();
}

static void xtime_set(int mode, double speed) {
	conf.emu.tmode = mode;
	conf.emu.speed = speed;
	sndUpdateSpeed();
}

// Slow motion and fast forward are emulated time run slower or faster than the
// host's. The overclock is kept through them.
void xspeed_toggle(int mode) {
	if (np_active() && (conf.emu.tmode != mode)) return;	// a session runs every side at one pace
	if (conf.emu.tmode == mode)
		xtime_set(XTM_NONE, 1.0);
	else
		xtime_set(mode, (mode == XTM_SLOW) ? 1.0 / conf.emu.slowDiv : (double)conf.emu.ffMul);
}

const int xtime_slow_steps[] = {2, 4, 8, 0};
const int xtime_ffwd_steps[] = {2, 4, 8, 16, 0};

int xtime_index(const int* list, int f) {
	for (int i = 0; list[i]; i++) {
		if (list[i] == f) return i;
	}
	return -1;
}

int xtime_fit(const int* list, int f) {
	int best = list[0];
	for (int i = 0; list[i]; i++) {
		if (abs(list[i] - f) < abs(best - f)) best = list[i];
	}
	return best;
}

// The Faster/Slower keys: one place along 1/8 .. x1 .. x16 from where emulated time
// stands. The factors set for slow motion and fast forward stay as the user set them.
int xtime_step(int dir) {
	std::vector<double> scale;
	for (int i = 0; xtime_slow_steps[i]; i++)
		scale.insert(scale.begin(), 1.0 / xtime_slow_steps[i]);
	scale.push_back(1.0);
	for (int i = 0; xtime_ffwd_steps[i]; i++)
		scale.push_back(xtime_ffwd_steps[i]);
	double now = conf.emu.speed;
	double f = 0.0;
	if (dir > 0) {
		for (double s : scale) {
			if (s > now + 1e-6) { f = s; break; }
		}
	} else {
		for (double s : scale) {
			if (s < now - 1e-6) f = s;
		}
	}
	if (f == 0.0) return 0;
	xtime_set((f > 1.0) ? XTM_FFWD : (f < 1.0) ? XTM_SLOW : XTM_NONE, f);
	return 1;
}

// A tap shorter than this switches a hybrid key's mode; a longer press only holds it.
#define XHOLD_TAP_NS	300000000LL

bool xhold_switches(xHoldKey* key, int hold, bool on, bool down) {
	if (down) {
		const bool was = key->held;
		key->held = true;
		if ((hold == XHOLD_TOGGLE) || !on) {
			key->downAt = paceClockNs();
			return true;
		}
		if ((hold != XHOLD_HYBRID) || was) return false;	// was: another button holds it on still
		key->held = false;		// a tap switched it on, this press off
		return true;
	}
	if (!key->held) return false;
	key->held = false;
	if (!on) return false;
	return (hold == XHOLD_HOLD) || ((hold == XHOLD_HYBRID) && (paceClockNs() - key->downAt >= XHOLD_TAP_NS));
}

void xspeed_key(int mode, int down) {
	static xHoldKey keys[2];
	int hold = (mode == XTM_SLOW) ? conf.emu.slowHold : conf.emu.ffHold;
	if (xhold_switches(&keys[mode == XTM_SLOW], hold, conf.emu.tmode == mode, down))
		xspeed_toggle(mode);
}

// Another tape, disk or machine is another game: it starts at normal speed.
void xspeed_modes_off() {
	if (conf.emu.tmode) xtime_set(XTM_NONE, 1.0);
}

int xspeed_get(void) {
	double m = conf.zx ? conf.zx->frqMul : 1.0;
	for (int i = 0; i <= XSPD_MAX; i++) {
		if (fabs(m - xspeed_mult(i)) < 1e-6) return i;
	}
	return XSPD_NORMAL;
}

// What the slider is doing, for the options label and for the message on the
// screen. The screen font has no multiplication sign, so that one asks for ascii.
QString xspeed_name(int pos, bool ascii) {
	pos = toLimits(pos, 0, XSPD_MAX);
	if (pos == XSPD_NORMAL)
		return QString("No overclock");
	return QString("Overclock %0%1")
		.arg(ascii ? QString("x") : QString::fromUtf8("×"))
		.arg(1 << pos);
}

// How far the slider goes on this machine. The board's own turbo counts towards
// the ceiling, so a board already at x4 is not offered the last step: that one
// is where the host stops keeping up and the machine ends up slower in real time
// than it is at its base clock. Nothing below that is refused - this is a speed
// setting, not a claim about what the hardware could do.
int xspeed_max(void) {
	double hw = (conf.zx && (conf.zx->hwMul > 0.0)) ? conf.zx->hwMul : 1.0;
	int pos = XSPD_MAX;
	while ((pos > XSPD_NORMAL) && (xspeed_mult(pos) * hw > XSPD_CLOCK_MAX + 1e-6))
		pos--;
	return pos;
}

// the clock the cpu is really on: the board's own turbo counts here too
double xspeed_clock(void) {
	if (!conf.zx) return 0.0;
	return conf.zx->cpuFrq * conf.zx->frqMul * conf.zx->hwMul;
}

// Is the tape under way? Playing, or standing still with the automatics free to
// take it - flash loading reads block after block without ever turning the motor
// on, so ->on alone left the Stop button greyed out over a tape that was very
// much running. Stop latches tape->userStop and every automatic honours it.
// The tape options are kept in conf and read from there by the trap; these two
// are the copies the tape itself carries. Both windows that can change an option
// go through here.
void tape_apply_options(Tape* tap) {
	if (!tap) return;
	tap->autorew = conf.tape.rewind;
	tap->detectOn = conf.tape.autostart;
	tap->flash = tape_flash();
}

// The boot file of a TR-DOS disk that has none, and the one built in. In a netplay session every
// side has the host's
void boot_apply_options() {
	static const QByteArray own = []() {
		QFile file(":/res/boot.hob");
		return file.open(QFile::ReadOnly) ? file.readAll() : QByteArray();
	}();
	QByteArray path = QString::fromUtf8(conf.bootFile.c_str()).toLocal8Bit();
	if (path.isEmpty()) path = conf.path.boot.c_str();
	emu_lock();
	tdb_set_builtin(reinterpret_cast<const unsigned char*>(own.constData()), own.size());
	tdb_session = []() -> int {return np_active() || np_sync_on();};	// held too, which clears np_active()
	tdb_set_path(path.constData());
	tdb_kind = conf.boot;
	np_sync_boot();
	emu_unlock();
}

int tape_running(Tape* tap) {
	if (!tap || (tap->blkCount < 1)) return 0;
	if (tap->on) return 1;
	return !tap->userStop && (conf.tape.autostart || tape_flash());
}

// "3.5469 MHz", or anything a person types into that box. Out of range or
// unreadable keeps what the machine already had rather than inventing a clock.
double xcpu_frq_parse(const QString& txt, double def) {
	bool ok = false;
	double v = QString(txt).remove("MHz", Qt::CaseInsensitive).trimmed().toDouble(&ok);
	if (!ok || (v < 0.1) || (v > 28.0)) return def;
	return v;
}

QString xres_root(const char* kind) {
	return QString(XRES_ROOT) + kind;
}

QString xres_path(const char* kind, const QString& name) {
	if (name.isEmpty()) return name;
	QString own = xres_dir(kind) + SLASH + name;
	if (QFile::exists(own)) return own;
	return xres_root(kind) + "/" + name;
}

QStringList xres_list(const char* kind, const QStringList& filt) {
	QStringList res = QDir(xres_dir(kind)).entryList(filt, QDir::Files, QDir::Name);
	foreach(QString nam, QDir(xres_root(kind)).entryList(filt, QDir::Files, QDir::Name)) {
		if (!res.contains(nam)) res << nam;
	}
	res.sort(Qt::CaseInsensitive);
	return res;
}

// a CPU register's value by its name
static int adr_of_reg(CPU* cpu, bool* flag, QString nam) {
	xRegBunch bch = cpuGetRegs(cpu);
	int i = 0;
	int res;
	nam = nam.toUpper();
	while ((bch.regs[i].id != REG_EOT) && (QString(bch.regs[i].name).toUpper() != nam))
		i++;
	if (bch.regs[i].id == REG_EOT) {
		*flag = false;
		res = 0;
	} else {
		*flag = true;
		res = bch.regs[i].value;
	}
	return res;
}

// typed: the debugger's one rule (dbg_read_adr); else bare hex, as the control
// port has always taken it (emw_network.cpp)
int str_to_adr(Computer* comp, QString str, bool typed) {
	bool flag = true;
	int adr = -1;
	QStringList lst;
	int off;
	int seg;
	if (str.startsWith(".")) {			// .REG : name of CPU register
		adr = adr_of_reg(comp->cpu, &flag, str.mid(1));
	} else if (str.contains(":")) {			// seg:adr (for real mode)
		lst = str.split(":",X_SkipEmptyParts);
		if (lst.size() == 2) {
			off = lst[1].toInt(&flag,16);
			if (!flag) {
				off = adr_of_reg(comp->cpu, &flag, lst[1]);
			}
			if (flag) {
				seg = lst[0].toInt(&flag,16);
				if (flag) {
					adr = (seg << 4) + off;
				} else {
					seg = adr_of_reg(comp->cpu, &flag, lst[0]);
					if (flag) {
						adr = (seg << 4) + off;
					}
				}
			}
		}
	} else if (typed) {
		flag = dbg_read_adr(str, &adr);
	} else if (str.startsWith("#")) {			// #nnnn : hex adr
		str.replace(0, 1, "0x");
		adr = str.toInt(&flag, 16);
	} else if (str.startsWith("0x")) {			// 0xnnnn : hex adr
		adr = str.toInt(&flag, 16);
	} else {
		xAdr xadr = label_home(find_label(str));	// NAME : label name
		if (xadr.type >= 0) {
			adr = xadr.adr;
			flag = true;
		} else {						// other : plain hex
			adr = str.toInt(&flag, 16);
		}
	}
	if (!flag) adr = -1;
	return adr;
}
