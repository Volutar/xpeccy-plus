#pragma once

#include <atomic>
#include <functional>
#include <string>
#include <vector>
#include <map>

#if defined(__linux) || defined(__BSD)
#include <linux/limits.h>
#endif

#include <SDL_joystick.h>

#include <QKeySequence>
class QKeyEvent;
#include <QString>
#include <QStringList>
#include <QPoint>
#include <QColor>
#include <QFont>
#include <QSize>
#include <QMap>

#include "../libxpeccy/spectrum.h"
#include "../libxpeccy/xlog.h"
#include "../libxpeccy/filetypes/filetypes.h"
#include "../libxpeccy/trdosboot.h"
#include "../libxpeccy/input/inview.h"
#include "gamepad.h"
#include "xexpr.h"
#include "dbgtext.h"

#if QT_VERSION >= QT_VERSION_CHECK(6,0,0)
	#define yDelta angleDelta().y()
	#define xEventX position().x()
	#define xEventY position().y()
	#define xGlobalX globalPosition().x()
	#define xGlobalY globalPosition().y()
#else
	#define yDelta angleDelta().y()
	#define xEventX x()
	#define xEventY y()
	#define xGlobalX globalX()
	#define xGlobalY globalY()
#endif

#define	X_SkipEmptyParts Qt::SkipEmptyParts
#define X_KeepEmptyParts Qt::KeepEmptyParts
#include <QScreen>
#define SCREENSIZE screen()->size()

// The screen a widget is on, in widget context. QCursor::pos and setPos go by
// the primary screen when not given one, which is the wrong scale factor on a
// second monitor
#define WIDGET_SCREEN screen()

#if QT_VERSION >= QT_VERSION_CHECK(6,0,0)
	#include <QtCore5Compat>
	#include <QSurfaceFormat>
	#define X_BackgroundRole Qt::BackgroundRole
	#define X_MidButton Qt::MiddleButton
	typedef QSurfaceFormat QGLFormat;
	typedef QOpenGLContext QGLContext;
#else
	#include <QRegExp>
	#define X_BackgroundRole Qt::BackgroundColorRole
	#define X_MidButton Qt::MidButton
#endif

// common

std::string getTimeString(int);
std::string int2str(int);
std::string float2str(float);
int getRanged(const char*, int, int);
void setFlagBit(bool, int*, int);
bool str2bool(std::string);
std::vector<std::string> splitstr(std::string,const char*);
std::string split_tail_nums(const std::string&, int, std::vector<int>&);
// 8-bit text from a file: UTF-8 when it is valid UTF-8, else the system's code page (what an
// older build wrote). sys_8bit is always the system's code page - text from inside media,
// shown as it always was. Both differ from fromLocal8Bit once the process runs in UTF-8.
QString text_8bit(const QByteArray&);
QString sys_8bit(const QByteArray&);
// a line an older build wrote, in the code page the program runs in now
std::string local_8bit(const std::string&);
#ifdef _WIN32
unsigned int sys_codepage();	// the system's own, whatever the process runs in
#endif
std::pair<std::string,std::string> splitline(std::string, char = '=');
void copyFile(const char*, const char*);

// a file that ships inside the binary, replaceable by one of the user's own
QString xres_dir(const char*);
QString xres_root(const char*);
#define SHOT_SCALE_MAX	4
#define SHOT_NAME_DEF	"xpeccy-plus_%d_%t_%image_%n"
QString shot_dir();		// where screenshots go: the folder set, or home if it is not there
QString shot_path(const QString& ext);	// a new file there, named by the template
QString xres_path(const char*, const QString&);
QStringList xres_list(const char*, const QStringList&);

int toPower(int);
int toLimits(int, int, int);

// the overclock scale: x1 x2 x4 x8
#define XSPD_NORMAL	0
#define XSPD_MAX	3
// ...and the ceiling on base x turbo x overclock, whoever asks for it
#define XSPD_CLOCK_MAX	16
// slow motion and fast forward: switched on and off by a key each, at the
// factor the options set, and gone as soon as the speed is set any other way
enum {
	XTM_NONE = 0,
	XTM_SLOW,
	XTM_FFWD
};
void xspeed_toggle(int);
void xspeed_key(int mode, int down);	// its key, as Toggle or Hold says
// The emulated-time scale the Faster/Slower keys walk, and the factors the options
// offer: slow motion's divisors and fast forward's multipliers, in order, 0 at the end
extern const int xtime_slow_steps[];
extern const int xtime_ffwd_steps[];
// ...and the ones the corner has a sign for, a longer scale's included
constexpr int xtime_slow_signs[] = {2, 4, 8, 0};
constexpr int xtime_ffwd_signs[] = {2, 4, 6, 8, 10, 12, 16, 0};
#define XTIME_SIGNS(list)	((int)(sizeof(list) / sizeof(list[0])) - 1)
int xtime_index(const int* list, int f);	// its place in a list, -1 if not there
int xtime_fit(const int* list, int f);		// the nearest factor in a list
int xtime_step(int dir);			// one step faster (+1) or slower (-1); 0 at an end

// a key that switches a mode, as XHOLD_* says: true when this press or release switches it
typedef struct {
	long long downAt;	// when the press that switched it on came
	bool held;		// its release may switch: not after a press that switched it off,
				// nor with no press at all - focus lost, the toolbar's button
} xHoldKey;
bool xhold_switches(xHoldKey*, int hold, bool on, bool down);
void xspeed_modes_off();		// back to normal speed if either is on
double xspeed_mult(int);
void xspeed_set(int);
int xspeed_get(void);
int xspeed_max(void);
QString xspeed_name(int, bool ascii = false);
double xspeed_clock(void);
double xcpu_frq_parse(const QString&, double);
int tape_running(Tape*);
void tape_apply_options(Tape*);
void boot_apply_options();		// conf.boot and conf.bootFile to the core
double absd(double);

QString getbinbyte(unsigned char);
QString gethexshift(char);
QString getdecshift(char);
QString formbufword(int);	// hex, no padding - what the gethex* below are built on
QString gethexbyte(int);
QString gethexword(int);
extern std::atomic<int> xUserResets;
void x_user_reset(Computer*, int);
void x_state_replaced();		// under emu_lock
// a screen viewed ends: the machine replaced (true: its frame from before is not this one's),
// or DeZog takes it
extern std::function<void(bool replaced)> x_view_end;
void x_media_replaced();		// under emu_lock
int unreal_num(QString, bool*);		// #/$/0x hex, 0 octal, else decimal
int str_num(QString, bool*);		// by dbg_num_parse: #/$/0x or h behind hex, else decimal
QString getPortString(int, int);
bool parsePort(const QString&, int*, int*);
QString gethex6(int);
QString gethexint(int);

// numbers as the debugger shows them, in conf.dbg.numfmt (CPU_NUM_*)
int dbg_hexfmt();		// the hex form picked, decimal shown or not
void dbg_set_numfmt(int);	// the form shown; a hex one is remembered as the hex form too
void dbg_sign(int fmt, QString* pre, QString* post);	// the hex sign of a form: # $ or h
QString dbg_num_in(int val, int hexDigits, int fmt, int decDigits = 0);
QString dbg_num(int val, int hexDigits, int decDigits = 0);	// decDigits 0: not padded
QString dbg_adr(int);		// a 16-bit address: five characters in every form, for a column
QString dbg_word(int);		// a word, an address in a line of text or a field
QString dbg_byte(int);
QString dbg_abs(int);		// an address past 16 bits too: six hex digits then
QString dbg_abs_t(int);
bool is_hex_char(QChar);
// an address as the listing and the control port take it: .REG, seg:ofs; typed
// by the one rule and labels, else bare hex as the control port has it
int str_to_adr(Computer* comp, QString str, bool typed = false);
QString dbg_port(int port, int mask);	// a port: 7FFD or FE by its mask, in the form picked
QString dbg_hex(int val, int digits);	// hex in the form picked, decimal or not
int dbg_num_parse(QString, bool* ok);	// #/$/0x or h behind: hex; else decimal, no octal
QString dbg_num_unsign(QString);	// the text with its hex sign taken off
bool dbg_read_adr(const QString&, int* val, xAdr* lab = NULL, QString* name = NULL);	// label, number or #label
const char* dbg_numfmt_name(int);	// the form as it is written in the config file
extern const char* numFmtNames[];	// ...all of them, up to a NULL
int dbg_numfmt_parse(const std::string&);	// -1 for nothing known

// text in the zx spectrum's own character set, for showing only
QString zx_text(const unsigned char*, int);

typedef struct {
	int err;
	int value;
	const char* ptr;
} xResult;

xResult xEval(const char*, int = 0);	// 0: CPU addresses, MEM_RAM/MEM_ROM: physical memory

typedef struct {
	unsigned b:1;
	int i;
	double d;
	const char* s;
} xArg;

// what fast mode shows
enum {
	FPIC_RASTER = 0,	// a frame drawn by the raster as it runs
	FPIC_WHOLE		// the memory at a frame end, drawn at once
};

// pause reasons
#define	PR_FILE		(1<<1)
#define	PR_OPTS		(1<<2)
#define	PR_DEBUG	(1<<3)
#define	PR_QUIT		(1<<4)
#define	PR_PAUSE	(1<<5)
#define	PR_EXTRA	(1<<6)
#define PR_RZX		(1<<7)
#define	PR_EXIT		(1<<8)
#define	PR_FOCUS	(1<<9)		// another application has the focus
#define	PR_MENU		(1<<10)		// a menu of the main window is open
#define	PR_SAVES	(1<<11)		// Save History is open: a menu of saves, held as menus are
#define	PR_TAPE		(1<<12)		// the machine waits for the gui to put in the next tape of a set
#define	PR_DEZOG	(1<<13)		// stopped for DeZog, which runs it on (xcore/dezog.cpp)
#define	PR_VIEW		(1<<14)		// a screen file shown over the machine (MainWin::viewOpen)
#define	PR_NETLOST	(1<<15)		// netplay: a link was lost; the window says why (emw_netlost.cpp)

#define BASICTYPE_TIP	"Type PRINT as P, R, I, N, T in 48 BASIC. Words\nbecome keywords at Enter. The ROM is not changed."

// conf.kbdGhost, Options > Input > Keyboard: Disabled, Off in Netplay, By machine
enum {KBG_OFF = 0, KBG_SOLO, KBG_MACHINE};

// conf.netplay.lostWait, a guest's link lost: the game goes on; waits for a player (with a slot); for anyone
enum {NPLW_GO = 0, NPLW_PLAYERS, NPLW_ANY};
#define NPLW_SECONDS {30, 60, 300, 0}		// conf.netplay.lostWaitS's choices, the first the default

// labels

typedef struct {
	QString name;
	QMap<QString, xAdr> list;
} xLabelSet;

xLabelSet* newLabelSet(QString);
int delLabelSet(QString);
xLabelSet* setLabelSet(QString);

void add_label(xAdr, QString, xLabelSet* = nullptr);
void del_label(QString);
enum {
	LAB_ROW = 0,		// a name for a row: the user's, a ROM label's, short where it can be
	LAB_SYSVAR = 1,		// ...or a system variable's, for an operand or a tip
	LAB_FULL = 2		// a built-in name with its namespace: BASIC48.LD_BYTES
};
QString find_label(xAdr, bool* rom = nullptr, int how = LAB_ROW);	// rom: a built-in name
xAdr find_label(QString);
xAdr find_label_cell(QString);	// the label's cell, without working out where the CPU sees it now
xAdr label_cpu(xAdr);		// ...and that, for a cell find_label_cell() gave
unsigned labels_gen();		// changes whenever the labels in effect do
void labels_touch();		// ...and makes it change
// the labels of known ROMs, below the user's: found again when the ROM changes
void labels_rom_prefetch();		// the list files read on a thread meanwhile
void labels_rom_scan(Computer*);	// under emu_lock
void labels_rom_check(Computer*);	// ...if a snapshot put a ROM in since
QList<int> labels_rom_cells(const QString&);	// a ROM label's cells, a bank each
bool labels_rom_only(const QString&);	// a built-in name (ROM label, system variable), not one of the user's
xAdr label_home(xAdr);			// a label in ROM paged out: where its ROM runs, for typing
QString xconf_install_dir();		// config of the installed program
QString library_dir();			// the online library's list, beside the program
QString library_cache();			// files downloaded from it
QString library_keep(const QString& path);	// where to offer to save: path, or the last folder if path is in that cache
QStringList labels_rom_names();		// every ROM label's full name: the list
QStringList labels_builtin_names();	// ...with the system variables and the short names: completion
xAdr labels_rom_cell(const QString&);	// a built-in name's cell, a ROM one paged in if any
QStringList labels_ambiguous(const QString&);	// the full names a bare name could mean, if more than one
bool labels_shared(const QString&);	// a bare name of several systems: it follows the paging
QStringList labels_candidates(const QString&);	// every full name a bare one could stand for
unsigned long long labels_paging_key();	// what the 16K windows hold now: a shared name's cache key
unsigned char labels_rom_view(int abs);	// the data mark a ROM list gives a ROM cell
bool labels_rom_plain(xAdr, int);	// a word in the instruction there: a number, not a ROM name
int labels_sys_size(xAdr);		// a system variable's size at that cell, 0 if none
void labels_full(bool);			// built-in names with their namespace while on
int labels_ns_len(const QString&);	// the namespace's length in BASIC48.LD_BYTES, 0 if none
QList<xAdr> labels_place_cells(const dtPlace&);	// a text format place's cells in the machine in use
dtPlace labels_cell_place(int type, int abs);	// ...and a cell as the format writes it
// "global.local": how much of it is the global, 0 if not local; the global a cell is under
int label_local_prefix(const QString&);
QString label_block(xAdr);
void clear_labels();
void clear_all_labels();

int loadLabels(const char*);
int saveLabels(const char*);
// the labels file the user named is the set in effect
bool labels_named_on();
// an image opened: <image>.labels beside it is in effect until the next one
void labels_image(const QString&);
// a session of the Debugger (.xdbg): labels, marks, comments, breakpoints; the machine
// and the images in it as Options say
int session_save(const QString&, bool machine, bool images);
struct xSession;		// watches.h
xSession session_read(const QString&);
int session_load(const QString&, const xSession&);	// in place of what there was

// comments

void add_comment(xAdr, QString);
void del_comment(xAdr);
QString find_comment(xAdr);
void clear_comments();

// brk points

#define DELBREAKS 0		// delete breakpoint on FRW=000

enum {
	BRK_ACT_DBG = 1,
	BRK_ACT_SCR,
	BRK_ACT_COUNT,
};

// a point can open a measured stretch or close the last one opened
enum {
	BRK_SPAN_NONE = 0,
	BRK_SPAN_OPEN,
	BRK_SPAN_CLOSE
};

typedef struct {
	unsigned off:1;
	unsigned fetch:1;
	unsigned read:1;
	unsigned write:1;
	unsigned temp:1;
	unsigned last:1;	// BRK_COND: condition was true on previous check
	unsigned fired:1;	// BRK_COND: it fired on this instruction
	unsigned onchg:1;	// BRK_COND: fire when it becomes true, not while it is
	unsigned log:1;		// write a line to the breakpoint log on every hit
	unsigned span:2;	// BRK_SPAN_*
	unsigned ext:1;		// DeZog's (brk_ext)
	int id;			// for good: the list is sorted and grown under it
	int type;
	int adr;	// start adr (mem), port(io)
	int eadr;	// end adr
	int mask;	// io: if (port & mask == adr & mask)
	int hits;	// times the breakpoint was triggered (condition not asked yet)
	int count;	// times it actually fired (condition passed)
	int action;	// what to do
	std::string cond;	// condition text, empty = unconditional
	xExpr script;		// compiled condition
	std::string logx;	// what a logged hit writes instead of the registers, comma-separated
	std::vector<xExpr> logexp;	// compiled
	unsigned dt;		// DT as the last hit saw it
	long long lastT;	// tickTotal at the hit before, -1 = none
	// the stretches an opening point started: how many, the shortest, the
	// longest, their sum, and how many an interrupt went into
	int spanN;
	unsigned spanMin;
	unsigned spanMax;
	long long spanSum;
	int spanInt;
} xBrkPoint;

xBrkPoint brkCreate(int type, int flag, int adr, int mask, int act = BRK_ACT_DBG);
int brk_new_id();
void brkSet(int, int, int, int);
void brkXor(int, int, int, int, int);
void brkAdd(xBrkPoint);
void brkDelete(xBrkPoint);
void brkInstallAll();
void brkInstall(xBrkPoint*, int del);		// one point more into the maps (del: deleted instead)
extern std::vector<xBrkPoint> brk_ext;		// DeZog's points, not in the list
void brk_clear_tmp(Computer*);
void brk_find_all(int t, int adr, int kind, std::vector<xBrkPoint*>& out);
// the list's points over a memory cell (MEM_*, abs) and a cpu address (-1: none), those
// off too; pointers into the list, good until it changes
void brk_list_at(Computer*, int memType, int abs, int cadr, std::vector<xBrkPoint*>& out);
bool brk_ext_at(Computer*, int memType, int abs, int cadr);	// is a point of DeZog's there
// a click on a listing's mark, for the list's points there (false: none): all off - on
// again; else the plain ones are deleted and the rest turned off
bool brk_click(Computer*, int memType, int abs, int cadr);
// a Fetch point of one byte, on: a point of that place left without a kind is used again
void brk_set_fetch(int type, int flag, int adr);
void brk_set_cond(xBrkPoint*, const char*);
int brk_cond_true(xBrkPoint*, Computer*);
int brk_check_cond(Computer*);
int brk_hit(xBrkPoint*, Computer*);
void brk_log_hit(xBrkPoint*, Computer*);
enum {BRK_GO = 0, BRK_GO_DBG, BRK_GO_CLOSE};
// the step's hits and, conds asked, the global conditions; BRK_GO_*
int brk_take_hits(Computer*, int* skip, bool conds = true);
// what stopped the machine in the last brk_take_hits that stopped it: every hit
// that asked for the debugger, in the order taken
enum {BRK_WHY_TEMP = 0, BRK_WHY_POINT, BRK_WHY_COND};
typedef struct {
	int why;	// BRK_WHY_*
	int id;		// the point's, 0 for a temp point
	int ext;	// the point is DeZog's
	int kind;	// MEM_BRK_FETCH / RD / WR; 0 for an IRQ, a port point's is RD / WR too
	int type;	// the point's BRK_* type
	int adr;	// cpu address or port of the access, -1: none
} xBrkStop;
extern std::vector<xBrkStop> brk_stops;
// one instruction from where the machine stands, past a stop: its fetch not looked
// at, its accesses are; BRK_GO_*. tm gets its T
int brk_step_off(Computer*, int* tm);
void brk_set_logx(xBrkPoint*, const char*);
void brk_reset_stats(xBrkPoint*);
QString brk_label(int type, int adr);	// the label at it, empty when none
QStringList brk_span_report();
// the breakpoint log, a file of its own: "-" is stdout, empty is beside the event log
void brk_trace_to(const QString&);
QString brk_trace_file();
void brk_trace_put(Computer*, const QString&);
void brk_trace_flush();
void brk_trace_done(bool out = false);	// out: the spans' totals to stdout too
extern int brk_cond_n;		// conditions not bound to an address, asked per instruction
int brk_load_list(const char*, int* bad = NULL, bool add = false);
// a brk record of the text format into the list; false: not taken (bad counts it)
bool brk_text_record(const dtRecord&, const char* fpath, int line, int* bad);
// a label, #/$/0x hex or plain hex; cell gets a label's cell, type -1 for a number
bool brk_list_adr(QString, int* adr, xAdr* cell);
// the cells a label runs at where its CPU address would not do (a name of several
// systems, a label not paged in now): --bp and a list's lines set breakpoints there
QList<xAdr> brk_label_cells(const QString&);
int brk_mem_type(int type);		// the memory a cell breakpoint type watches, MEM_*
// a cell as page:offset - the page in hex when it is of the memory the type names,
// else its area's token (ROM0, DIV3...), as comp_cell() has the machine's pages
QString cell_page_text(int memType, int abs, int* ofs);
QString cell_text(int memType, int abs, bool withType);
// "11:0123", withType "RAM:11:0123"; cell_view_text has the offset in the debugger's numbers
QString cell_view_text(int memType, int abs, bool withType = false);
bool cell_from_text(int memType, QString page, int ofs, int* abs, bool wrap = false);	// a page so written and an offset
int brk_save_list(const char*);
QString brk_text_line(const xBrkPoint&);	// a point as a brk record, empty if it cannot be said

// hold the emulation thread while the machine is rebuilt (defined in ethread.cpp)
void emu_lock();
bool emu_try_lock();		// false: another thread has it
void emu_unlock();
// emu_lock for a scope: the breakpoint lists are edited from the gui and from DeZog's
// thread, and walked by the emulation's
struct EmuLock {
	EmuLock() {emu_lock();}
	~EmuLock() {emu_unlock();}
};
// a key to the machine, and all its keys let go, under that lock; in a netplay
// session (npsync.h) these and the ones below go into this side's slot instead
void x_key(Computer*, keyEntry*, int press);
void x_key_grab(Computer*, keyEntry*, int press, int grab);	// with the host keyboard's grab, which a Profi reads
// the same key: by its host key, or by what it presses when it stands for none (a pad's
// Spectrum key, the virtual keyboard's: ENDKEY, the blank one)
bool key_same(const keyEntry*, const keyEntry*);
void x_key_hand(Computer*, keyEntry*, int press, int grab);	// the user's: one let go of with all the keys is let go of once
void x_kbd_release_all(Keyboard*);
void x_keys_gone();		// the machine's keys are cleared, by another machine or a session: with it still in
extern std::atomic<unsigned> xKeysGone;	// times all the keys were let go of: one held since before is up
void x_kbd_raw(Keyboard*, keyEntry*, int press);	// past the board, as the virtual keyboard presses
void x_nxrow(Keyboard*, int row, int col, int press);	// a Next extended key on the membrane
void x_joy(Computer*, Joystick*, int mask, int press);
void x_joy_script(Computer*, Joystick*, int mask, int press);	// a command's (press.cpp): a contact the hands hold stays
int x_joy_script_only(Computer*, Joystick*);	// the contacts a command holds and the hands do not
void x_hands_keep();		// a session goes on with what the hands hold down in the machine: into its slot
void x_mouse_press(Computer*, int wut, int val);	// as mousePress/mouseRelease (XM_*)
void x_mouse_release(Computer*, int wut);
void x_mouse_move(Computer*, int dx, int dy);		// counter steps, as Mouse.xpos/ypos take them
void x_mouse_release_all(Computer*);
void x_nmi(Computer*, int press);
void x_nmi_script(Computer*, int press);	// a command's: the button is up when neither holds it

// the last finished picture, for the gui to read while the emulation draws on;
// keepPrev: the frame before stays (frame_prev_lock), the held picture put back after
void frame_publish(bool keepPrev = false);
void frame_prev_drop();		// the held picture is not the machine's last frame any more
// paused: the next frame into bufimg, the machine put back; prep changes it first
int emu_draw_ahead(Computer*, void (*prep)(Computer*, void*) = nullptr, void* arg = nullptr);
void frame_taken();		// the gui has the frame signal: the next one may be sent
const unsigned char* frame_shown_lock();
void frame_shown_unlock();
const unsigned char* frame_prev_lock();	// paused: the frame before, for a look that mixes antiflicker; null: none, not locked
const unsigned char* frame_shown_mask();	// Crisp Text's layer mask of the locked picture (video.h), null: none
// Crisp Text's 8x8 cells where antiflicker mixed different shapes, their ink no letters; empty: none
const std::vector<uint8_t>& frame_shown_cells();	// of the locked picture
int frame_number(Computer*);			// bufimg's, for whoever tells frames apart by it
std::vector<uint8_t> frame_mix_cells();		// of bufimg
void frame_mix_back(int swaps);		// the picture of that bufSwaps is put back into bufimg
struct xFrameNums;
void frame_shown_nums(xFrameNums*);	// that picture's frame number and raster; between lock and unlock
int frame_shown_input(InState*);	// the input overlay's state for that picture, 0: off
int frame_shown_seq();		// that picture's bufSwaps: a new number, a new picture
int snow_now();			// the game snows; out after 2 s of none, held while not watched
void snow_watch_reset();		// a new image: watch from the start

// the running machine

// switch to a machine by id, keeping what the user changed on the one we leave
bool xm_set(std::string);
// the same, picked by the user: the machine MS_LAST starts
bool xm_choose(std::string);
bool xm_set_layout(std::string);
int xm_set_hardware(std::string);

// what the user changed on the machine that is running: into its own file, and
// back out of it again
void xm_save_over();
bool xm_pad_joy();		// switch on the first Kempston if a player has started driving it; true if it did
std::string xm_signature();	// what the running machine is, as text: equal means the same machine
std::string xm_rom_hints();	// where its ROMs came from, by file name: a guest's search starts there
#define XM_SIG_MAX	(64 << 10)	// a peer's signature or ROM hints, bytes at most
// netplay: the host's machine of that signature, its ROMs found by their bytes in the ROM
// folder (the machine runs on); why: what could not be had. Then xm_borrow_take runs it,
// kept nowhere, under the caller's emu_lock
bool xm_borrow_find(const std::string& sig, const std::string& hints, std::string* why);
void xm_borrow_take();
std::string xm_sig_differs(std::string host, std::string guest);	// in words, for the guest
bool xm_sig_same(std::string host, std::string guest);	// the guest's machine is the host's
bool xm_plain_name(const std::string& name);	// a file's name, no path or device: a peer's is checked
bool xm_borrowed();		// the running machine is a borrowed one, until the next switch
void xm_nv_hold();		// netplay: the running machine's NVRAM is a host's, not saved until the next switch
void xm_reset_over();		// drop it and take the machine as it ships

// a config written before schema 3 kept the same settings in [MACHINE.<id>]
// blocks; they are read into a staging map and written out as files once
void xm_over_add(const std::string&, const std::string&, const std::string&);
void xm_over_migrate();
void xm_drop_running();		// the config is being read from scratch

void xm_defer(const std::string&, const std::string&);
void xm_set_sep(Computer*);		// conf.snd.sep to the PSGs and the GS
const char* xm_beep_name(int);			// BEEP_* by its name in the files, and back
int xm_beep_named(const std::string&, int def);
const char* xm_lay_name(int);			// AY_* layouts likewise
int xm_lay_named(const std::string&, int def);
bool xm_migrate(const std::string&, const std::string&);
std::string xm_id_for_name(const std::string&);
void xm_finish_load();
void xm_sd_mount(const QString& path);	// a card into the slot; a folder read only where there is one
void xm_next_card(bool force = false);	// a ZX Spectrum Next with no System/Next card gets its own (force: whatever is in)
void xm_next_put_card(const QString& path);	// the card a snapshot names goes in, the machine not restarted
bool xm_next_own_in();		// the Next's own card (System/Next) is the one in the slot
// a program from elsewhere's card into the slot (sdc_mount_launch), the user's set aside; ok
// refuses the card made before it goes in, nothing changed; baseFirst: as sdc_mount_launch
bool xm_next_launch(const QString& what, const QString& base, const QString& sub, const QString& subName, const QString* only = NULL,
	int* entries = NULL, std::function<bool(vFat*)> ok = nullptr, bool baseFirst = true);
bool xm_next_launch_in();		// ...and it is the one in the slot
QString xm_next_launch_what();		// the program it is for, by its file name; empty when it is not in
void xm_next_launch_end();		// it taken out: the user's card back in
void xm_next_card_none();		// a netplay guest's Next with no card, as the host's: the user's back with the next machine
void xm_next_card_session(sdcMem* mem, unsigned int sectors);	// ...or the host's card in memory (taken)
int xm_next_user_lock();		// the lock switch of the user's card, whatever stands in for it
void xm_next_user_lock_set(int lock);
std::string xm_next_card_kept();	// the card the user put in, whatever stands in for it ("" none)
bool xm_next_wants_card();	// once: the Next has no card to start from, the window asks for one
void xm_save_nvram();
void xm_save_cmos();		// the clock's cells, also when it was just taken out
void xm_save_smuc();		// SMUC's NVRAM, the same
void xm_power_cycle(bool reread = true);	// off and on again: the caller holds emu_lock; reread: folders read again
void xm_set_ram(int size);		// the RAM the machine file gives (a snapshot's own lasts the session)
int xm_own_ram();			// ...and what that is now
void xm_set_reset(int res);		// the boot target the machine file gives (RES_*)...
int xm_own_reset();			// ...and what that is now, whatever a snapshot set for the session
int xm_power_count();		// power cycles so far: something to notice one by
// ULA snow as the user set it (machine file, Options), and a switch-off for the
// image in use that is never written anywhere: the snow notice's "for now"
// (in a netplay session, in this side's picture only)
void xm_snow_set(Computer*, int on);
int xm_snow_user();
void xm_snow_hold(Computer*, int off);
int xm_snow_held();
void xm_snow_keep(Computer*);		// the flag as it should be now: after a state loaded back, a netplay session's start and end
// the keyboard's ghosting as the machine's wiring and conf.kbdGhost say, session: in netplay
void xm_ghost_set(Computer*, int session);
// the user's pick of conf.kbdGhost (KBG_*): a host's guests take it with a STATE
void xm_ghost_pick(int);
// how the machine id's key matrix is wired, KBD_GW_*
int xm_ghost_wiring(const std::string& id);
// the machine's border minimum (border.min), and sizes under it allowed or not
void xm_border_any_set(Computer*, int on);
int xm_border_any();
int xm_border_min();
// The bundled esxDOS releases, newest first, each in conf.path.esxDir/<version>/
// with the divMMC's EEPROM image and the folders a card needs. A fresh EEPROM
// is seeded from the first.
extern const char* const div_esx_releases[];
std::string div_esx_dir(const std::string& ver);
std::string div_esx_rom(const std::string& ver);	// ESXMMC.BIN, or .ROM where the release names it so
// which release an EEPROM image is, and which one a card folder's system files
// are (SYS/ESXDOS.SYS, in any case), told by their bytes; empty for none of them
std::string div_esx_release_of(const unsigned char* img);
std::string div_esx_card_release(const std::string& folder);
bool div_esx_checks_sys(const std::string& ver);	// the release refuses another's system files
void xm_save_media(FILE*);
std::string getDiskString(Floppy*);

QStringList getWatchPorts(Computer*, int = 1);
void setWatchPorts(Computer*, QStringList);

//screenshot format
#define	SCR_BMP		1
#define	SCR_PNG		2
#define	SCR_JPG		3
#define	SCR_SCR		4
#define	SCR_HOB		5
#define	SCR_DISK	6

// the tape and disks in a snapshot saved by hand: asked on the first one
enum {
	SNAP_MEDIA_ASK = 0,
	SNAP_MEDIA_CARRY,
	SNAP_MEDIA_LINKS
};

#define	PAL_DEFAULT_NAME	"Xpeccy+"	// the built-in palette, as the lists name it

void conf_init(char* confdir = NULL);
std::string conf_dir(const char* confdir);	// the settings folder: confdir, or the usual one with NULL
bool conf_dir_single(const std::string& dir);	// conf.single in that folder's config, with nothing loaded
QList<QColor> loadColors(std::string);
int saveColors(std::string, QList<QColor>);
void loadPalette();
std::string palette_name(const std::string&);	// what a config's palette name means now
QString palette_title(const QString&);		// as the lists show it, no extension
QString palette_own_file(const QString&);	// the user's copy, shadowing a shipped one
void dbgPaletteDefaults();			// debugger colours: back to the built-in ones
const char* dbgPaletteDefault(const char*);
void loadStylePalette(const std::string&);	// debugger colours shipped with a style sheet
QColor stylePaletteColor(const std::string&, const QString&);	// one colour of that file, invalid if none
void loadConfig();
void conf_cli_machine(const char*);	// -m: the machine the start builds, not the config's
bool saveConfig();			// false: not written, the old file is as it was (conf_news)
// a file of the settings' own, whole or not at all; one not written is told by the window
bool conf_put(const QString& path, const QByteArray&, int flags = 0);
bool conf_put(const std::string& path, const void*, int len);
bool conf_done(const QString& path, bool ok);	// one written another way: ok, given back
void conf_retell();			// the user saves them now: a failure is told again
bool conf_news();			// true once for a file that could not be written, till it is again
bool start_asks();
bool reloadConfig();

// the whole configuration as one text file, and back to how it ships
bool xconf_export(const QString&);
bool xconf_import(const QString&);
bool xconf_reset();

extern std::map<std::string, int> shotFormat;

// the config's words for the choices of a key, up to a NULL: the settings by name take the same (convars.cpp)
extern const char* recSrcName[];
extern const char* iosdSrcName[];
extern const char* iosdPosName[];
extern const char* recFpsName[];
extern const char* recBoxName[];
extern const char* recAudioName[];
extern const char* recChromaName[];
extern const char* recCodecName[];
extern const char* stxt_name[];
extern const char* autorun_name[];
extern const char* library_name[];
extern const char* slides_order_name[];	// ZXPO_* order
extern const char* slides_music_name[];	// ZXMUS_* order
int slide_year(int year);			// 0, any, for one that is no year
#define SLIDE_OLDEST	1982	// a year before it means any
#define SLIDE_SECS_MIN	2
#define SLIDE_SECS_MAX	3600
extern const char* boot_name[];		// TDB_* order
extern const char* start_name[];
extern const char* upd_check_name[];
extern const char* upd_channel_name[];
extern const char* lost_wait_name[];
extern const char* ghost_name[];
extern const char* holdNames[];
extern const char* fastPicName[];
extern const char* saveMediaName[];
extern const char* snapMediaName[];
extern const char* guestPauseName[];
extern const char* sessionEndName[];
const char* snd_board_name(int);
int snd_board_named(const std::string&);

// keymap

// a key that switches a speed mode: a toggle, on while held, or both - a tap
// switches it and a longer press holds it only for as long as the key is down
enum {XHOLD_TOGGLE = 0, XHOLD_HOLD, XHOLD_HYBRID};

// the input overlay
enum {IOSD_SRC_AUTO = 0, IOSD_SRC_READS, IOSD_SRC_HOST};
enum {IOSD_POS_BOTTOM_LEFT = 0, IOSD_POS_BOTTOM, IOSD_POS_BOTTOM_RIGHT, IOSD_POS_TOP_LEFT, IOSD_POS_TOP, IOSD_POS_TOP_RIGHT};
#define IOSD_SIZE_MIN	20
#define IOSD_SIZE_MAX	90
#define IOSD_OPACITY_MIN	20

void iosd_apply();
int iosd_state(Computer*, InState*);

enum {
	XCUT_SIZEX1 = 0x10000,
	XCUT_SIZEX2,
	XCUT_SIZEX3,
	XCUT_SIZEX4,
	XCUT_SIZEX5,
	XCUT_SIZEX6,
	XCUT_FULLSCR,
	XCUT_RATIO,
	XCUT_MENUBAR,
	XCUT_SCRSHOT,
	XCUT_COMBOSHOT,
	XCUT_SCRCOPY,
	XCUT_RES_DOS,
	XCUT_RES_48,
	XCUT_RES_128,
	XCUT_RES_SERVICE,
	XCUT_RES_HARD,
	XCUT_KEYBOARD,
	XCUT_FAST,
	XCUT_NOFLICK,
	XCUT_MOUSE,
	XCUT_GRABKBD,
	XCUT_PAUSE,
	XCUT_DEBUG,
	XCUT_OPTIONS,
	XCUT_SAVE,
	XCUT_LOAD,
	XCUT_TAPLAY,
	XCUT_TAPREC,
	XCUT_TAPWIN,
	XCUT_RZXWIN,
	XCUT_SCRWIN,
	XCUT_SNDWIN,
	XCUT_HEATWIN,
	XCUT_PADWIN,
	XCUT_CHEATS,
	XCUT_LIBRARY,
	XCUT_SLIDES,
	XCUT_MUTE,
	XCUT_FASTSAVE,
	XCUT_NMI,
	XCUT_RESET,
	XCUT_TURBO,
	XCUT_SPEED_UP,
	XCUT_SPEED_DOWN,
//	XCUT_TVLINES,
	XCUT_WAV_OUT,
	XCUT_RELOAD_SHD,
	XCUT_RELOAD,
	XCUT_FAVORITE,
	XCUT_QUICKSAVE,
	XCUT_QUICKLOAD,
	XCUT_HOTKEYS,
	XCUT_QUICKUNDO,
	XCUT_RESUME,
	XCUT_SAVEHIST,
	XCUT_TAPE_START,
	XCUT_REWIND,
	XCUT_FFWD,
	XCUT_SLOWMO,
	XCUT_VIDREC,
	XCUT_RZXREC,
	XCUT_RZXCONT,
	XCUT_RZXMARK,
	XCUT_RZXBACK,
	XCUT_RZXFINAL,
	XCUT_RZXFINFILE,
	XCUT_DIVMMC,
	XCUT_TIME_FASTER,
	XCUT_TIME_SLOWER,
	XCUT_RECENT,
	XCUT_SIDE_NEXT,
	XCUT_SIDE_PREV,
	XCUT_CARD_EJECT,
	XCUT_CARD_REFRESH,
	XCUT_DISK_DOOR,
	XCUT_INTSCALE,
	XCUT_DOTADDR,
	XCUT_VOL_UP,
	XCUT_VOL_DOWN,
	XCUT_SMALLTEXT,
	XCUT_BORDERLESS,
	XCUT_CONSOLE,
	XCUT_WATCHOSD,
	XCUT_OSD,
	XCUT_BASICTYPE,
	XCUT_NP_OBSERVE_ALL,		// Netplay's, together from here to XCUT_NP_UNASKED
	XCUT_NP_HOST,
	XCUT_NP_JOIN,
	XCUT_NP_PLAYERS,
	XCUT_NP_DRAW,
	XCUT_NP_LEAVE,
	XCUT_NP_OPEN,
	XCUT_NP_UNASKED,

	XCUT_STEPIN,
	XCUT_STEPOVER,
	XCUT_STEPOUT,
	XCUT_FASTSTEP,
	XCUT_TMPBRK,
	XCUT_TRACE,
	XCUT_OPEN_DUMP,
	XCUT_SAVE_DUMP,
	XCUT_OPEN_XMAP,
	XCUT_SAVE_XMAP,
	XCUT_FINDER,
	XCUT_LABELS,
	XCUT_LABLIST,
	XCUT_DBG_RELOAD,
	XCUT_DBG_CLOSE,
	XCUT_DBG_NUMBERS,

	XCUT_TOPC,
	XCUT_SETPC,
	XCUT_SETBRK,
	XCUT_SETBRK_RD,
	XCUT_SETBRK_WR,
	XCUT_SETBRK_ADR,
	XCUT_MARK1, XCUT_MARK2, XCUT_MARK3, XCUT_MARK4, XCUT_MARK5,
	XCUT_GOMARK1, XCUT_GOMARK2, XCUT_GOMARK3, XCUT_GOMARK4, XCUT_GOMARK5,
	XCUT_JUMPTO,
	XCUT_RETFROM,
	XCUT_GOTOADR,

	XCUT_DUMP_GOTOADR,
	XCUT_DUMP_REG_PC,
	XCUT_DUMP_REG_SP,
	XCUT_DUMP_REG_BC,
	XCUT_DUMP_REG_DE,
	XCUT_DUMP_REG_HL,
	XCUT_DUMP_REG_IX,
	XCUT_DUMP_REG_IY,
};

enum {
	SCG_ALL = -1,
	SCG_MAIN = (1 << 0),
	SCG_DEBUGA = (1 << 1),
	SCG_DISASM = (1 << 2),
	SCG_DUMP = (1 << 3)
};

void loadKeys();
void setKey(const char*, const char*);
keyEntry getKeyEntry(int);
int getKeyIdByName(const char*);
const char* getKeyNameById(int);
int qKey2id(int, Qt::KeyboardModifiers = Qt::NoModifier);
int key2qid(int);
// the built-in layout's name, and the layouts there are besides it
#define KMAP_BUILTIN "ZX Spectrum 128K"
#define KMAP_48K "ZX Spectrum 48K.map"
QList<QPair<QString, QString>> keymap_list();
int macKeyId(unsigned);
std::string keymap_name(const std::string&);
#define KMAP_MACHINE "machine"		// the config's word for By machine
QString keymap_for_machine(const std::string&);
QString keymap_file();
QString keymap_title(const QString&);
bool keyRemapped(int);
int keyTyped(int, bool, unsigned char*);

typedef struct {
	int grp;
	int id;
	const char* name;
	const char* text;
	QKeySequence seq[2];	// live keys: the main one and an alternate
	int mouse;		// live mouse gesture on the picture, XMG_*: 0 none
} xShortcut;

// A hotkey's mouse gesture over the picture: XMG_* | the modifiers (as xNativeMods gives);
// a plain left or right click is none (the machine's, the menu's)
#define XMG_DBLCLICK	1
#define XMG_LCLICK	2
#define XMG_RCLICK	3
#define XMG_MCLICK	4	// works grabbed too; none: the machine's middle button
#define XMG_WHEELUP	5
#define XMG_WHEELDN	6
#define XMG_ACTS	0xff

// The keys come from a preset, or from Custom: a preset (its base) with the
// user's own changes over it. Custom is kept while a preset is in use.
enum {HKP_MODERN = 0, HKP_CLASSIC, HKP_CUSTOM, HKP_COUNT};

struct xHotkeySet {
	int preset = HKP_MODERN;
	int base = HKP_MODERN;			// what Custom is changed from
	std::map<int, std::pair<QKeySequence, QKeySequence>> over;	// Custom's own keys, by action id
	std::map<int, int> mouse;		// ...and its own mouse gestures (0: none)
	bool own() const {return !over.empty() || !mouse.empty();}
	void drop() {over.clear(); mouse.clear();}
};

void shortcut_init();
xShortcut* find_shortcut_id(int);
QString shortcut_key(int);		// as the menus write it; empty when it has none
xShortcut* find_shortcut_name(const char*);
xShortcut* shortcut_tab();
int shortcut_find(int, int, Qt::KeyboardModifiers);
int hotkey_for(int, Qt::KeyboardModifiers, bool, bool* = nullptr);
int hotkey_key(QKeyEvent*, int grp = SCG_MAIN);
int shortcut_event(int, QKeyEvent*);
Qt::KeyboardModifiers xNativeMods(Qt::KeyboardModifiers);
void hotkeys_default(int, int, QKeySequence*);
void hotkeys_resolve(const xHotkeySet&, int, QKeySequence*);
QList<int> hotkeys_holders(const xHotkeySet&, int, const QKeySequence&);
void hotkeys_put(xHotkeySet&, int, const QKeySequence*);
void hotkeys_assign(xHotkeySet&, int, int, const QKeySequence&);
int hotkeys_mouse_default(int);
int hotkeys_mouse(const xHotkeySet&, int);
QList<int> hotkeys_mouse_holders(const xHotkeySet&, int, int);
void hotkeys_mouse_assign(xHotkeySet&, int, int);
int shortcut_mouse(int, int);
QString mouse_gesture_text(int, bool = false);	// true: as the config keeps it
int mouse_gesture(int, Qt::KeyboardModifiers);	// XMG_* and what is held; 0: no gesture
int mouse_button_act(Qt::MouseButton);		// XMG_*CLICK, 0 for another button
int mouse_wheel_act(QPoint);			// XMG_WHEEL* by angleDelta, 0 for none
const xHotkeySet& hotkeys_get();
void hotkeys_set(const xHotkeySet&);
const char* hotkeys_preset_name(int);
int hotkeys_preset_id(const char*);
void hotkeys_load_begin();
void hotkeys_load_line(const std::string&, const std::string&);
void hotkeys_load_end();
bool hotkeys_migrated();

// bookmarks

typedef struct {
	std::string name;
	std::string path;
} xBookmark;

void addBookmark(std::string,std::string);
int findBookmark(const QString&);		// -1 when the file is not in the list
bool bkm_same(const QString&, const QString&);	// one file, however the paths were written
void mru_add(QStringList&, const QString&, int);	// to the top of a newest-first list of max
#define RECENT_MAX 10
void recent_add(const QString&);
void recent_remove(const QString&);
void recent_clear();
void recent_load(const QString&);	// the config's, in its order
QStringList recent_copy();		// for any thread
void setBookmark(int,std::string,std::string);
void delBookmark(int);
void swapBookmarks(int,int);

// romsets

typedef struct {
	std::string name;
	int foffset;
	int fsize;
	int roffset;
} xRomFile;

typedef struct {
	std::string name;
	std::string gsFile;		// general sound
	std::string fntFile;		// charset
	QList<xRomFile> roms;
} xRomset;

// the romset table an old config file carries; read once, never written
xRomset* findRomset(std::string);
bool addRomset(xRomset);

// where a rom file is: under the rom directory, unless it names its own path
std::string xm_rom_path(const std::string&);

// what the machine loads, and putting a changed set back as the user's own
void xm_set_roms(const xRomset&, bool poweron = false);
void xm_set_ngs_rom(const std::string&);	// the NeoGS flash image, into the card
// the machine's General Sound: none, the original card or the NeoGS
enum {MAC_GS_NONE = 0, MAC_GS_ORIGINAL, MAC_GS_NEOGS};
void xm_set_gs(Computer*, int);
int xm_gs_of(Computer*);
void xm_rom_set_file(xRomset&, int, const std::string&);
QVector<int> xm_rom_cover(const xRomset&, int);	// per bank: the slot covering it, -1
QList<int> xm_reset_targets();		// RES_* the running machine can reset to
QString xm_reset_name(int);		// what that ROM is, for a menu

// machines

// what answers on #1F
enum {
	MAC_JOY_NONE = 0,
	MAC_JOY_KEMPSTON,
	MAC_JOY_KEMPSTON8	// with the extra buttons on d5..d7
};

// psg.type past SND_*: one AY as the Fuller Box has it
enum {MAC_PSG_FULLER = 0x100};

// the second joystick
enum {
	MAC_JOY2_NONE = 0,
	MAC_JOY2_KEMPSTON,	// on #37
	MAC_JOY2_KEMPSTON8,	// with the extra buttons on d5..d7
	MAC_JOY2_FULLER		// on #7F; beside a first joystick or the only one
};
void xm_joy_set(Computer*, int joy, int joy2);	// what the board has no place for is left out
int xm_joy_of(Computer*);
int xm_joy2_of(Computer*);

// devices the board has on it, in a definition's builtin line
enum {
	MAC_BI_DISK = 1,
	MAC_BI_IDE = 2,
	MAC_BI_CLOCK = 4
};

// a clock the board can take (hw_takes_gluk)
enum {
	MAC_CLOCK_NONE = 0,
	MAC_CLOCK_GLUK		// Mr Gluk's: #EFF7 bit 7, #DFF7, #BFF7
};

// what hangs on a board's ZiFi (hw_takes_zifi); the Options list in this order
enum {
	MAC_ZIFI_NONE = 0,
	MAC_ZIFI_ESP		// the emulated ESP-01
};

// how the shadow RAM under the ROM is switched in; the Options list in this order
enum {
	MAC_SHADOW_NONE = 0,
	MAC_SHADOW_ROBIK	// any IN or OUT on port #0F flips it (the Robik)
};

// What a machine is: read-only, from the binary's own resources, with a file of
// the same id in machines/ of the config directory patching it - and a file
// with an id of its own being a machine of its own. See docs/machine-format.md.

// Sound picks, the Sound page's or a machine's own (SND_GLOBAL: none; its spec's value reads as *_MACHINE)
#define SND_GLOBAL	-2

typedef struct {
	int lay;		// LAY_MACHINE or AY_*
	int board;		// BOARD_MACHINE or BEEP_*
} xSndPicks;

// The devices' volumes in percent: past SND_VOL_NORM the sum can clip; Master stays 0..NORM
#define SND_VOL_NORM	100
#define SND_VOL_MAX	200
#define SND_VOL_DEF	80	// where a device starts
#define SND_VOL_DRIVE_DEF	100	// ...and the drives
enum {SND_CH_BEEP = 0, SND_CH_TAPE, SND_CH_AY, SND_CH_GS, SND_CH_SDRV, SND_CH_SAA, SND_CH_COUNT};

// A floppy drive heard as one of the drive sound's packs, open or in a case (drivesound_app.cpp)
enum {DS_KIND_525 = 0, DS_KIND_35, DS_KINDS};
typedef struct {
	int kind;		// DS_KIND_*
	int inCase;
} xDriveSnd;
#define DS_DRIVES_DEF	"5.25-case"	// a machine's when its file says nothing
// "5.25", "5.25-case", "3.5", "3.5-case" a drive from A, the last word for the drives after it
void ds_kinds_read(const std::string& text, xDriveSnd* drv);
std::string ds_kinds_text(const xDriveSnd* drv);	// ...the shortest that reads back the same
// one number for a drive's sound (a list's item, an event): the kind * 2 + in a case
inline int ds_code(const xDriveSnd& d) {return d.kind * 2 + (d.inCase ? 1 : 0);}
inline xDriveSnd ds_of_code(int c) {return {c >> 1, c & 1};}

typedef struct {
	std::string id;
	std::string name;
	std::string family;
	std::string parent;		// the machine it inherits, if any
	std::string hw;			// HardWare.name
	std::string cpu;		// cpuCore.name
	int memory;			// KB
	std::string ramCold;		// power-on ram pattern, hex groups with *N runs; empty = memory left alone
	int ramNoise;			// bytes in a thousand that come up wrong in it
	int cpufrq;			// Hz
	std::string turboSteps;		// turbo steps this board has, "1" = none
	int builtin;			// MAC_BI_*: devices on the board, which the user cannot swap
	int resbank;			// RES_*
	int clock;			// MAC_CLOCK_*
	int zifi;			// MAC_ZIFI_*
	int earback;			// EAR_*
	int beepType;			// BEEP_*: what the beeper goes out through
	unsigned earrc:1;
	unsigned beepmic:1;
	unsigned contio:1;
	unsigned contmem:1;
	unsigned scrpwait:1;
	int snapModel;			// SNAP_HW_* a snapshot names it as, 0 = by its core
	std::string geometry;		// layout name
	int contPattern;
	unsigned early:1;
	unsigned brd4t:1;
	unsigned snow:1;		// the ULA snow effect
	unsigned snowcrash:1;		// ...and ram that cannot take it
	unsigned shadow:2;		// the shadow RAM under the ROM, how it is switched (MAC_SHADOW_*)
	unsigned bright:1;		// the Robik's BRIGHT wired (a 48K's two levels; not: all bright)
	unsigned edges:1;		// the Robik's cell-edge lines
	int floatbus;			// FBUS_*: what a port nothing answers reads back
	int brdmin;			// VID_BRD_*: the frame its own screen modes fill
	unsigned brdany:1;		// ...smaller sizes can be picked too, the user's choice
	int psgCount;
	int psgType;			// SND_*, MAC_PSG_FULLER
	double psgFrq;			// MHz, 0 = the chip type's own clock
	int psgStereo;			// AY_*
	xSndPicks snd;			// the user's own sound picks for it, SND_GLOBAL where none
	int soundrive;			// SDRV_*
	int disk;			// DIF_*
	int ide;			// IDE_*
	int drives;			// floppy drives on the cable, 1..4 from A
	std::string drvSound;		// what they are heard as (ds_kinds_read), the shortest way of saying it
	int divmmc;			// DIV_*: a divMMC on the edge connector
	int divmmcRam;			// its SRAM, KB: 128 or 512
	unsigned divmmcWr:1;		// its EEPROM jumper open: the EEPROM takes writes
	unsigned zc:1;			// a Z-Controller on ZX-BUS (not with a divMMC)
	unsigned mouse:1;
	unsigned mouseWheel:1;
	int joy;			// MAC_JOY_*
	int joy2;			// MAC_JOY2_*
	int scantab;			// KBD_*, 0 = the keyboard core's own type
	int kbdWiring;			// KBD_GW_*: how its key matrix is wired, for ghosting
	int joyMatrix;			// its Sinclair joystick sockets are in the key matrix
	int gs;				// MAC_GS_*: none, the General Sound, the NeoGS
	unsigned saa:1;
	unsigned ulaplus:1;
	unsigned ddpal:1;		// Profi's dd palette
	int romBanks;			// 16K rom banks the core can page
	xRomset roms;			// the files it ships with
} xMachine;

void xm_load_all();
// machines of the user's own: making one out of the running machine, and
// dropping it again
bool xm_save_as(const std::string&, const std::string&);
std::string xm_free_id(const std::string&);
bool xm_name_free(const std::string&);
bool xm_delete(const std::string&);
bool xm_ships(const std::string&);	// it comes with the emulator
bool xm_is_users(const std::string&);	// the user made it
bool xm_is_changed(const std::string&);	// it carries something of theirs
QString xm_list_name(const xMachine&);	// its name, marked when it does
QStringList xm_user_files();
bool xm_is_user_file(const QString&);
const QList<xMachine>& xm_list();
std::string xm_turbo_str(Computer*);
void xm_turbo_set(Computer*, std::string);
int xm_turbo_index(Computer*);
void xm_turbo_step(Computer*, int);
bool xm_gluk_fitted(Computer*, const xMachine*, int);	// the Gluk clock in, for a MAC_CLOCK_* choice
void xm_zifi_set(Computer*, int);		// a MAC_ZIFI_* choice onto the board, where it takes one
const xMachine* xm_find(std::string);		// as the user has it
const xMachine* xm_stock(std::string);		// as it ships
const xMachine* xm_find_by_core(std::string);
int xm_ram_size(std::string, int* mask = NULL);
// the sound picks a machine has over Global (conf.snd)
void xm_snd_apply();			// the running machine heard with its own picks over Global
enum {SND_GRP_LAY = 0, SND_GRP_BOARD};	// the Sound page's groups: Stereo (layout), Filters (board filter)
int xm_snd_drop_running(int grp);	// the running machine's own pick of a group dropped: what it was heard as, SND_GLOBAL with none
void xm_snd_drop_own(int grp);		// every machine's own pick of a group dropped from its file

// layouts

typedef struct {
	std::string name;
	vLayout lay;
} xLayout;

// what a machine gets when the layout it names is not there
#define	LAY_DEFAULT	"ULA.48"

bool addLayout(std::string, vLayout);
const xLayout* layout_shipped(const std::string&);
bool addLayoutString(const std::string&);
std::string layoutString(const xLayout&);
void rmLayout(std::string);
xLayout* findLayout(std::string);
void layouts_load_all();
void layouts_save();

// xmap

void load_xmap(QString);
void save_xmap(QString);

// config

#define	YESNO(cnd) ((cnd) ? "yes" : "no")

// video recording, see vidrec.cpp
typedef struct {
	std::string ffmpeg;	// the program; empty: config/ffmpeg, then PATH
	std::string dir;	// empty: the system's videos folder
	int source;		// VREC_SRC_*
	int scale;		// of the emulated picture, 1..VREC_SCALE_MAX
	int fps;		// VREC_FPS_*
	int container;		// VREC_MP4, VREC_MKV
	int codec;		// VREC_H264...
	int chroma;		// VREC_CH_*
	int crf;
	std::string preset;
	unsigned fps60:1;	// blend up to 60 fps
	unsigned keepPitch:1;	// at 50/60 fps: stretch the sound in time, not in pitch
	unsigned autoStart:1;	// start by itself...
	unsigned autoStop:1;	// ...stop by itself
	int autoStartOp;	// VREC_AT_*: own is code in ram
	int autoStartAdr;
	int autoStopOp;		// own is a reset
	int autoStopAdr;
	int acodec;		// VREC_AAC, VREC_OPUS, VREC_AUDIO_AUTO; FFV1 takes FLAC whatever this says
	int abitrate;		// kbps
	std::string extra;	// more encoder options, as typed
	std::string videoOver;	// the picture's options, as typed, in place of the ones made
	std::string soundOver;	// ...and the sound's
	std::string name;	// the file name's template, see vrec_file_name()
	std::string probePath;	// the FFmpeg last asked what it can do, see vrec_probe()
	std::string probeStamp;	// ...its size and time, so a new file is asked again
	std::string probeVersion;
	unsigned probeWorks;
} xRecord;

// conf.autorun, and the run argument of an open: AR_ASK is resolved before the file is read
enum {AR_MOUNT = 0, AR_RUN, AR_ASK};

// conf.macStart: the machine a start takes; unset is asked once
enum {MS_LAST = 0, MS_ASK, MS_THIS, MS_UNSET, MS_RESUME};	// RESUME: the last one, and the last session in it

// conf.upd.check; unset takes the build's default (src/xgui/updatewin.cpp)
enum {UPC_DAY = 0, UPC_WEEK, UPC_NEVER, UPC_UNSET};
// conf.upd.native, for a build under emulation on an ARM64 host:
// ASK - a start's check offers the native build of this version;
// ASKED - offered once; updates still come as the native build;
// NO - updates keep this build's kind; only the menu's check offers the switch
enum {UPN_ASK = 0, UPN_ASKED, UPN_NO};

struct xConfig {
	// the machine, one per process, and the workspace around it
	Computer* zx;
	std::string macId;		// machine definition id
	std::string macBase;		// the one the user last picked, what MS_LAST starts; may be gone
	int macStart;			// MS_*
	std::string macStartId;		// the machine MS_THIS starts
	std::string layName;		// screen layout
	vLayout layGeom;		// the geometry xm_set_layout() last put on the machine
	xRomset roms;			// what it loads: its own, that variant, your files
	std::string ngsFile;		// the NeoGS flash, one for every machine as the card model is
	int boot;			// TDB_*: a TR-DOS disk with no boot file (trdosboot.h)
	std::string bootFile;		// the boot file, UTF-8; empty: path.boot
	QColor bootColor;		// the file menu's (bootmenu.h)
	std::string palette;		// colour palette file
	std::string kmapName;		// keyboard layout picked, empty for the built-in one (KMAP_BUILTIN)
	unsigned kmapBymac:1;		// the layout goes by the machine (keymap_for_machine), not kmapName
	unsigned kbdBasic:1;		// 48 BASIC typed letter by letter, not by keyword keys (basictype.h)
	unsigned kbdTyping:1;		// a key types the symbol it prints (keyTyped), else goes by position
	int kbdGhost;			// KBG_*: phantom keys as the machine's matrix wires them
	std::string jmapNameA;		// the .pad an old config names, brought into the table once
	std::string jmapNameB;
	std::string lastDir;
	struct {
		int sort;		// the column Qt's file dialog sorts by: 0 name, 1 size, 2 type, 3 date
		unsigned desc:1;
		unsigned list:1;	// List View, not Detail
		int w, h;		// the size last left in a file dialog, 0 = none yet
		int side;		// the places list width the user dragged, -1 = fit to the names
	} fdlg;
	struct {
		std::vector<xBrkPoint> list;
	} brk;
	QMap<int, QMap<int, QString> > commap;	// comments: [memtype][addr] = string
	QMap<int, QMap<int, QString> > labmap;	// [memtype][addr] = name
	QList<xLabelSet*> labsets;
	xLabelSet* curlabset;		// curlabset->list = labels

	unsigned running:1;
	unsigned storePaths:1;		// store tape/disk paths
	unsigned mediaSave:1;		// changed disks and tapes into their files by themselves (mediasave.h)
	unsigned cheatOffer:1;		// a game with cheats in the online library says so as it opens
	unsigned autorun:2;		// AR_*: what opening a tape or a disk from the gui does
	unsigned confexit:1;		// confirm on exit
	unsigned single:1;		// one running copy: a later start hands it its files (xcore/single.h)
	unsigned pauseInactive:1;	// pause while another application has the focus
	unsigned pauseMenu:1;		// pause while a menu of the main window is open
	unsigned pauseResume:1;		// input takes off the user's pause
	int xpos;			// window position
	int ypos;
	int wsizeX;			// window size, when resized by hand (the frame's inside); 0: the zoom's
	int wsizeY;
	QList<xRomset> rsList;
	QList<xLayout> layList;
	QList<xBookmark> bookmarkList;
	QStringList recentList;		// the images opened last, newest first (RECENT_MAX)
	QMap<QString, QColor> pal;
	QString labpath;
	QStringList assocKept;		// programs not there any more whose file types are left so (fa_ask_gone)
	std::string style;
	struct {
		unsigned on:1;		// the control port listens (emw_network.cpp), loopback only
		unsigned short port;
	} control;
	struct {
		unsigned on:1;		// DeZog's server listens (xcore/dezog.cpp), loopback only
		unsigned short port;
	} dezog;
	struct {
		std::string server;	// the lobby; empty: the build's own (XP_NETPLAY_SERVER)
		std::string name;	// this player's, as others see it
		std::string session;	// the name the last session hosted had
		unsigned relayOnly:1;	// hosting: no one learns this side's address
		unsigned guestPause:2;	// hosting: what a guest's Pause does, NPGP_* (npwire.h)
		unsigned marksShot:1;	// the pointers and marks go into screenshots and video too
		unsigned hostAtStart:1;	// a session hosted at start, as the Host window last set it
		unsigned admitAll:1;	// hosting: a guest with the right password (any, with none) let in unasked
		unsigned endOwn:1;	// joined: the guest's own machine back when a session ends, else the host's runs on
		unsigned lostWait:2;	// hosting: a guest's link lost - NPLW_*: go on, or wait for it
		int lostWaitS;		// ...this many seconds (NPLW_SECONDS), 0: until the host goes on
		std::vector<std::string> servers;	// lobbies of the user's own, after the build's
	} netplay;
	struct {
		int check;		// UPC_*: how often to ask GitHub for a newer build
		int channel;		// UP_RELEASES, UP_DEV (xcore/update.h); -1: the build's default
		qint64 last;		// unix time of the last check; 0: none yet, the clock starts now
		int native;		// UPN_*
		unsigned off:1;		// --no-update-check: none this run
	} upd;
	struct {
		unsigned fast:1;
		int pause;
		int pauseReq;		// PR_*: asked for in fast mode, taken after a frame drawn whole
		int pauseEnds;		// pauses taken off so far (pause_del)
		// frames the emulation runs ahead of the timeline it keeps, to hide
		// the machine's own reaction time. 0 = off (see ethread.cpp)
		int runahead;
		int tmode;		// XTM_*, never saved
		int slowDiv;		// slow motion runs at 1/slowDiv: one of xtime_slow_steps
		int ffMul;		// fast forward at ffMul: one of xtime_ffwd_steps
		int slowHold;		// XHOLD_*: how the key works
		int ffHold;
		int fastHold;		// Fast mode's key
		int fastPic;		// FPIC_*: the frames fast mode shows
		int fastFps;		// ...this many a second of host time, fast loading's too
		// rewind (xcore/rewind.cpp): a snapshot every step frames, secs of them
		// kept; going back shows one snapshot a frame
		struct {
			unsigned on:1;
			int step;
			int secs;
		} rewind;
		// slow motion: how fast emulated time runs against the host's, 1.0 =
		// normal. It is the host's pace and not the machine's clock, so the
		// frame is the same length in T and the frame rate is what drops
		double speed;
	} emu;
	// a folder mounted as a card or a disk (xcore/vfat_scan.cpp)
	struct {
		unsigned rw:1;		// takes the guest's writes, carried over to its files
		unsigned trash:1;	// a file the guest deletes goes to the trash, not for good
		unsigned asked:1;	// the user has answered the first write's question
	} fold;
	// quick saves and autosaves (xcore/saves.cpp), [SAVES]
	struct {
		unsigned perGame:1;	// a folder per game, else one per machine
		unsigned carry:1;	// the tape and the disks go into the save, not only their names
		int snapMedia;		// the same for a snapshot saved by hand: SNAP_MEDIA_*
		int snapLoad;		// a snapshot opened as a file puts its tape and disks in
		unsigned exitOn:1;	// an autosave on exit
		unsigned timedOn:1;	// and every timedMin minutes of running
		unsigned cleanOn:1;	// saves older than cleanDays go at start
		unsigned keepOne:1;	// ...but a game's newest stays
		int quickKeep;		// how many of each kind a folder keeps
		int exitKeep;
		int timedKeep;
		int timedMin;
		int cleanDays;
		QString dir;		// empty: <config>/saves
		QString last;		// the last session's autosave
	} saves;
	// the ZX Spectrum Next's own card (xcore/sysnext.cpp, xgui/nextcard.cpp), next.card in [MEDIA]
	struct {
		std::string card;	// a folder or an image; empty: none made or picked yet
		unsigned own:1;		// made here: it takes writes and asks nothing
		unsigned espLan:1;	// the ESP's server takes clients from the network, not only 127.0.0.1
	} next;
	struct {
		unsigned fullScreen:1;	// use fullscreen
		unsigned maximized:1;	// the window was left maximized: it starts so
		unsigned keepRatio:1;	// fullscreen, a maximized or resized window: keep the shape, else stretch
		unsigned intScale:1;	// and keep it to whole pixels per dot, the largest that fit (vid_fit)
		unsigned smallText:2;	// STXT_*: View > Crisp Text (config key smalltext), small text redrawn on half-dots
		unsigned fillBorder:1;	// the free room beside a fitted picture shows border first, the side fill past it
		unsigned lowLatency:1;	// show each frame at once (low input lag), else buffer for smooth motion
		unsigned vsync:1;	// wait for the display's vblank, and run at its rate when close (xgui/dispsync)
		unsigned frameSkip:1;	// a frame is left undrawn while the emulation is behind (fast_picture_frame)
		unsigned skipHint:1;	// offer Frame skip when the computer falls behind (MainWin::slowHint)
		unsigned flatScreen:1;	// Flat screen: every look's `flat` knobs 0 (or their nearest), knobs turned too (xgui/displaylook)
		int border;		// VID_BRD_* : how much border to show
		int sideFill;		// SFILL_* : what fills the room beside a fitted picture
		int fillBlur;		// dots per texel of the shrunk frame, SFILL_BLUR_LOW..MAX; 0 Off (sfill_sharp)
		int fillDim;		// its brightness, % of the picture's
		int fillFade;		// how much darker it gets by the screen's edge, %
		int fillEdge;		// dots from the picture's edge to the full dimming
		int fillStretch;	// Mirror: how much the reflection is drawn out towards the screen's edge, %; 0: a plain one
		std::string bezel;	// the cabinet drawn around the picture: a skin of xgui/bezelskin by name, empty: none
		int bezelDepth;		// how deep the screen sits in it - its slope's width from the glass out, tenths of a hundredth of the picture's height
		int bezelRing;		// the black rim between the picture and the slope, in the same tenths; 0: none
		int bezelGlass;		// the radius of its glass's corners, in the same tenths
		int bezelSlope;		// ...of its slope's outer corners: at the glass's value they run with it (bezel_geom)
		int bezelCorner;	// the radius of its outer corners, tenths of a hundredth of the picture's height
		int bezelReflect;	// how much of the picture's light the slope gives back, %
		int bezelBlur;		// how fast the picture in the slope blurs away from the glass, 0 (a mirror) .. 100; -1: the skin's own, not read yet
		int bezelBackdrop;	// what is behind it: BEZEL_BACK_*; -1: the skin's own, not read yet
		int bezelLight;		// the light in the hexagons behind it, 0xRRGGBB; -1: the skin's own, not read yet
		unsigned bezelInside:1;	// the cabinet as wide as the window, the side fill inside its glass
		unsigned bezelDark:1;	// ...in a dark room: its plastic in a dim warm light, its lamps the brighter
		int bezelZoomX;		// how close, horizontally: 0 the whole cabinet's width in the window, 100 the picture's, %
		int bezelZoomY;		// ...and vertically
		int scale;		// x1..x4
		int fcount;		// frames counter (for fps showing) (= fcnt ???)
		long long fctime;	// time of that frame, ns (see paceClockNs)
		double curfps;		// last measured fps
		std::string shader;
		std::string shdPreset;	// the shader's preset: one of the file's, or a user's .preset by name; see xgui/displaylook.h
		int shdTiming;		// sheets of knobs shown: the chain is timed for them...
		double shdGpuUs;	// ...and this is what a paint of the look takes, us; below 0: not known
		int shdRaw;		// the look in use takes frames unmixed: antiflicker is its own to do
		std::string shdError;	// the last shader load's errors, a line each; empty: it loaded. Not saved
		int shd_support;
		int gl;			// the picture goes through OpenGL: decided at start, see gl_probe
	} vid;
	struct {
		unsigned menubar:1;	// the bars of the main window, off in fullscreen anyway
		unsigned toolbar:1;
		unsigned statusbar:1;
		unsigned tbLocked:1;	// the toolbar's buttons are not dragged around
		unsigned onTop:1;	// the main window stays over the others, out of fullscreen
		unsigned ptrHide:1;	// the pointer hides itself, still for a while over the picture (MainWin::ptrArm)
		unsigned borderless:1;	// no title bar, edges or bars: the window is the picture (MainWin::blSet)
		int tbIcons;		// 16 or 24; 0 for what the window's width allows
		std::string tbItems;	// the toolbar's buttons, ids and "|", comma-separated; "*" for the default ones
		QPoint optPos;		// Options where it was last (geometry())...
		bool optPlaced;		// ...if ever: else over the main window
		QRect blRect;		// the borderless window's place and size; none before the first
	} win;
	struct {
		unsigned enabled:1;
		unsigned wavout:1;	// recording to wav, at the output rate
		unsigned mute:1;	// the speakers only: recordings keep the sound
		unsigned fill:1;	// 1 while snd buffer not filled, 0 at end of snd buffer
		// samples the emulation still owes. Filled by the pacer - under VSync on
		// the vblank thread - and drained by the emulation thread, so it has to be atomic -
		// as a plain int a decrement landing inside an addition wiped it out.
		std::atomic<int> need;
		int rate;
		int rateauto;		// take the rate from the device instead (see sound.cpp)
		int chans;
		int latency;		// ms of sound kept in the ring buffer (see sound.h)
		int latauto;		// let the emulator find that number by itself
		int filter;		// filter down to the output rate, else just average
		sndVolume vol;		// what is mixed: its board and psgLay those heard (xm_snd_apply),
					// the devices' levels from lev and heard (snd_vol_heard)
		int lev[SND_CH_COUNT];	// the devices' volumes as set, 0..SND_VOL_MAX
		int heard[SND_CH_COUNT];	// ...and their boxes: 0 puts the device out of the mix
		xSndPicks all;		// Global, the Sound page's, what config.conf keeps
		xSndPicks own;		// the running machine's own, what its file keeps
		int sep;		// the stereo separation, 0..100, one for every machine
		FILE* wavfile;
		struct {		// the floppy drives' sound (drivesound_app.cpp)
			int on;
			int vol;		// 0..SND_VOL_MAX
			// a pack a kind (DS_KIND_*): one built in (its folder under res/drives), or a folder of one
			std::string pack[DS_KINDS];
			xDriveSnd drv[4];	// what the running machine's drives are heard as (its drive.sound)
		} drive;
	} snd;
	struct {
		unsigned autostart:1;
		unsigned fast:1;	// the machine runs flat out while a loader reads the tape
		unsigned flash:1;	// ...the rom's own loader is handed its blocks at once
		unsigned edge:1;	// ...and a loader waiting for an edge gets it at once
		unsigned rewind:1;	// play starts a tape played to its end over
		unsigned setNext:1;	// ...or one of a set goes on to its next tape
		wavExport exp;		// what the wav export writes
	} tape;
//	struct {
//		xGamepad* gpad;
//		xGamepad* gpadb;
//	} joy;
	xGamepadController* gpctrl;
	struct {
		unsigned noBorder:1;
		int count;
		int interval;
		int source;		// VREC_SRC_*: the machine's frame, or the picture the window shows
		int scale;		// 1..SHOT_SCALE_MAX pixels a dot, for the machine's frame
		std::string format;
		std::string dir;
		std::string name;	// the file name's template, see shot_path()
	} scrShot;
	xRecord rec;
	struct {
		unsigned dock:1;	// glued under the emulator window
		unsigned hover:1;	// the key under the pointer is lit dimly
		unsigned bymac:1;	// the skin follows the machine: the Next's on the Next, the 128's on a 128, plain elsewhere
		unsigned haspos:1;	// xpos, ypos hold where it was left undocked
		int xpos, ypos;
		int width;		// window width; the height follows the picture
		std::string skin;	// res/vkbd/zx-<skin>.json: black, white, 128, 128-white - picked by hand
		std::string plain;	// the tone picked last, black or white: By machine shows that one
	} keywin;
	struct {
		int on;			// the player's input over the picture
		int keys;
		int joy;
		int mouse;
		int source;		// IOSD_SRC_*
		int pos;		// IOSD_POS_*
		int size;		// the keyboard's width, percent of the picture's
		int opacity;		// percent
	} iosd;
	int watchOsd;			// the Watcher's marked watches over the picture
	int osdShow;			// 0: nothing over the picture at all, whatever is on below
	int osdIcons;			// the signs over the picture: 16 or 24; 0 for 16 in a 1x window, 24 in a larger one
	QString osdFont;		// the letters over the picture (QFont::toString), empty: the built-in Terminus Bold
	struct {
		unsigned mouse:1;
		unsigned joy:1;
		unsigned keys:1;
		unsigned tape:1;
		unsigned disk:1;
		unsigned message:1;
		unsigned fps:1;
		unsigned halt:1;
		unsigned clock:1;	// cpu clock, shown only when it is not the machine's own
		unsigned fade:1;	// signs and messages fade away instead of vanishing
		unsigned snowNotice:1;	// a game that snows says so (the shade, the snow, the dialog)
	} led;
	struct {
		unsigned enabled:1;	// write the log file
		unsigned console:1;	// mirror the log to stdout
		int level;		// the level a group follows unless set apart
		signed char grp[XLG_COUNT];	// XLOG_FOLLOW, or a level of its own
		std::string dir;	// holds logs/; empty = beside the binary
	} log;
	struct {
		std::string confDir;
		std::string confFile;
		std::string romDir;
		std::string prfDir;	// old profiles, only read once by the migration
		std::string nvDir;	// nvram/, what the machines keep
		std::string palDir;
		std::string font;
		std::string boot;
		std::string esxDir;	// esxdos/: the bundled esxDOS, its firmware and card files
		std::string sysnextDir;	// sysnext/ beside the program, if any (tests): the Next's card when none was made
		std::string nextSystem;	// --next-system: the System/Next a program from elsewhere starts from ("" found: sn_system_dir)
	} path;
	struct {
		unsigned labels:1;
		unsigned segment:1;
		unsigned dimadr:1;	// address column drawn dimmed
		unsigned dimops:1;	// opcode bytes column drawn dimmed
		unsigned synhl:1;	// syntax colors in the command column
		unsigned numtips:1;	// a number's tip on hover: the listing and the dumps
		unsigned blocksep:1;	// empty line after RET/JP/JR
		unsigned romwr:1;
		unsigned showmmap:1;	// blocks of the misc panel
		unsigned showports:1;
		unsigned showsig:1;
		unsigned showray:1;
		unsigned showfrm:1;
		unsigned regsplit:1;	// light a changed byte on its own, not the whole register
		unsigned scrnopix:1;	// screen panel: attributes alone
		unsigned scrnoatr:1;	// screen panel: pixels alone
		unsigned scrnoflash:1;	// screen panel: hold the flash attribute still
		unsigned scrgrid:1;	// screen panel: dim every other cell
		unsigned scrdetach:1;	// screen panel: shown in a window of its own
		unsigned snddetach:1;	// sound panel: shown in a window of its own
		unsigned heatdetach:1;	// heat map panel: shown in a window of its own
		unsigned sndfm:1;	// sound panel: the FM page of the chip, not the PSG one
		unsigned sndfit:1;	// sound panel: the scope centres and scales itself
		unsigned sndlog:1;	// sound panel: the scope draws on a log curve
		unsigned evodetach:1;	// ZX Evolution panel: shown in a window of its own
		unsigned evonames:1;	// ZX Evolution panel: fields by their names in the docs, not in words
		unsigned nxdetach:1;	// ZX Next panel: shown in a window of its own
		unsigned imglabels:1;	// an image's .labels comes with it
		unsigned romlabels:1;	// known ROMs name their routines
		unsigned sysvars:1;	// ...and their systems' variables, in operands
		unsigned sessmac:1;	// Save session writes the machine
		unsigned sessimg:1;	// ...and the tape and disks in it
		QFont font;
		int numfmt;		// how addresses and the listing's values are written, CPU_NUM_*
		int hexfmt;		// the hex form the decimal switch goes back to
		int dbsize;
		int dwsize;
		int dmsize;
		int stackofs;		// first offset the stack panel shows, even, see DBG_STACK_OFS
		int scrzoom;		// screen panel: pixels per dot, or XSCR_FIT
		int scrmode;		// screen panel: which screen, XSCR_*
		int scrpage;		// screen panel: page for XSCR_CUSTOM
		int scrofs;		// screen panel: offset for XSCR_CUSTOM
		int reglayout;		// register panel: columns, or DBG_REGS_AUTO
		int sndchip;		// sound panel: which chip it shows, 0..3
		int evotab;		// ZX Evolution panel: the tab it shows
		int nxtab;		// ZX Next panel, the same
		QPoint pos;
		QSize siz;
		QPoint scrpos;		// screen window, -1 for wherever it lands
		QSize scrsiz;
		QPoint sndpos;		// sound window, the same way
		QSize sndsiz;
		QPoint heatpos;		// heat map window, the same way
		QSize heatsiz;
		QPoint evopos;		// ZX Evolution window, the same way
		QSize evosiz;
		QPoint nxpos;		// ZX Next window, the same way
		QSize nxsiz;
		QPoint cheatpos;	// Cheats window, the same way
		QSize cheatsiz;
		QPoint libpos;		// Online Library, the same way
		QSize libsiz;
		int libsrc;		// ...is on this source, LIB_ZXDB..
		int libscr;		// ...shows the screens
		long long libnext;	// ...asks for a newer list from then on, seconds since 1970
		long long artnext;	// ...for what ZXArt has added, the same
	} dbg;
	struct {			// the slide show of ZXArt's pictures
		double rating = 4;	// 1..5: no less than it
		int from = 0;		// years, 0 for any
		int to = 0;
		int order = 0;		// ZXPO_*
		int secs = 10;		// each picture is shown for
		int names = 1;
		int music = 0;		// ZXMUS_*
		int author = 0;		// its number on the site, 0 for anyone
		std::string authorName;	// UTF-8
		QPoint pos = QPoint(-1, -1);
	} slides;
};

// constants in the disasm listing (labels go bold instead of coloured)

#define DBG_PAL_CONST	"dbg.asm.const.txt"

// what a register field that changed is drawn in

#define DBG_PAL_CHG_BG	"dbg.changed.bg"
#define DBG_PAL_CHG_TXT	"dbg.changed.txt"

// how far either way the stack panel may start from SP

#define DBG_STACK_OFS	16

// register panel layout: the value is the column count, 0 = pick it by width

#define DBG_REGS_AUTO	0
#define DBG_REGS_1COL	1
#define DBG_REGS_2COL	2
#define DBG_REGS_WIDE	4	// 4 register columns, flags beside them

// screen panel: which screen it shows

enum {
	XSCR_AUTO = 0,		// whichever the machine is showing
	XSCR_MAIN,		// page 5
	XSCR_SHADOW,		// page 7
	XSCR_BOTH,		// both at once
	XSCR_CUSTOM		// any page at any offset
};

#define XSCR_FIT	0	// zoom value for "use the whole panel"
#define XSCR_ZOOMMAX	4

// fast mode makes frames far quicker than a screen has anything new to say

#define XSCR_FAST_EVERY	10

#define XSCR_PAGE_MAIN		5
#define XSCR_PAGE_SHADOW	7

extern xConfig conf;

// conf.vid.smallText, View > Crisp Text (smalltext.cpp)
enum {
	STXT_OFF = 0,
	STXT_AUTO,	// a screen that holds text is redrawn (text_letters)
	STXT_ALWAYS,	// ...any screen is
	STXT_MODES
};
// it is on, and the machine shows a 256x192 ZX screen
bool stxt_screen(Video* vid);
bool stxt_layered(Video* vid);
bool stxt_mask_hw(Computer* comp);
void stxt_mask_cut(std::vector<uint8_t>& to, const unsigned char* mask, int stride, int x0, int y0);
void stxt_mask_add(std::vector<uint8_t>& to, const std::vector<uint8_t>& cells);

// A pause reason (PR_*) on or off. The gui, the emulation's thread and DeZog's
// server all change the mask: a bit set by one is not lost to another's write
static inline void pause_add(int msk) {__atomic_fetch_or(&conf.emu.pause, msk, __ATOMIC_SEQ_CST);}
static inline void pause_del(int msk) {
	if (__atomic_fetch_and(&conf.emu.pause, ~msk, __ATOMIC_SEQ_CST) & msk) __atomic_fetch_add(&conf.emu.pauseEnds, 1, __ATOMIC_SEQ_CST);
}
static inline int pause_ends() {return __atomic_load_n(&conf.emu.pauseEnds, __ATOMIC_SEQ_CST);}
static inline int pause_has(int msk) {return __atomic_load_n(&conf.emu.pause, __ATOMIC_SEQ_CST) & msk;}

// run N: the machine pauses at its Nth frame end from now (xThread::runEnd)
void run_start(int frames);		// under emu_lock, with run_stop
void run_stop();
int run_left();				// frames to go, -1: no run

// Flash loading and edge detection are refinements of fast loading, on only with it
static inline int tape_flash() { return conf.tape.fast && conf.tape.flash; }
// what conf.emu.fastFps may be: 1..100 pictures a second, 30 for anything not a number
static inline int fast_fps_valid(int fps) { return (fps < 1) ? 30 : ((fps > 100) ? 100 : fps); }
static inline int tape_edge() { return conf.tape.fast && conf.tape.edge; }
