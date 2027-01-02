#pragma once

#include <QLabel>
#include <QProgressBar>
#include <QMainWindow>
#include <QActionGroup>
#include <QMenuBar>
#include <QStatusBar>
#include <QToolBar>
#include <atomic>
#include <functional>
#include <QSet>
#include <QTimer>
#include <QDateTime>
#include <QElapsedTimer>
#include <QWidget>
#include <QString>

#include <memory>

struct xMount;
struct npStatus;
class QPushButton;

#include <QPointer>
#include <QTcpServer>
#include <QTcpSocket>

#include <SDL.h>

#include "xcore/xcore.h"
#include "xgui/xgui.h"
#include "xgui/diskwin.h"
#include "xgui/padwin.h"
#include "xgui/cheatwin.h"
#include "xgui/libwin.h"
#include "xcore/slides.h"
#include "libxpeccy/spectrum.h"
#include "watcher.h"
#include "vkeyboard.h"
#include "osdfont.h"
#include "osdlog.h"
#include "osdsigns.h"
#include "osdwatch.h"
#include "xgui/inputosd.h"
#include "xgui/bezelskin.h"
#include "xgui/bezelsheet.h"
#include "xgui/snownotice.h"
#include "xgui/netplaywin.h"
#include "xcore/npsync.h"
#include "xcore/single.h"
#include "xcore/zxpic.h"
#include "ethread.h"

// the Reset menu's power cycle, beside the RES_* starts
#define RES_POWER	-1

// The two keys that let the mouse and the keyboard go, pressed together and let
// go with nothing between them: Ctrl and the second one. On a Mac Qt names Cmd
// Control and Ctrl Meta.
#ifdef __APPLE__
#define XREL_KEY2 Qt::Key_Meta
#define XREL_MODS (Qt::ControlModifier | Qt::MetaModifier)
#define XREL_KEYS "Ctrl+Cmd"
#else
#define XREL_KEY2 Qt::Key_Alt
#define XREL_MODS (Qt::ControlModifier | Qt::AltModifier)
#define XREL_KEYS "Ctrl+Alt"
#endif

class xSatFilter;
class xBarFilter;
class xPtrFilter;

#if USE_QT_GAMEPAD
#include <QGamepad>
#include <QGamepadManager>
#endif

// for windows
#define STICKY_KEY 1
#if defined(__WIN32) && STICKY_KEY
void win_mods_msg(void* message);	// from a window's nativeEvent()
#endif

inline qreal widgetDpr(const QWidget* w) {
	return w->devicePixelRatioF();
}

// The lights of the tape, the drives and the inputs, in the status bar and over the picture.
// Each READ right after its IDLE.
enum {SB_TAPE_EMPTY = 0, SB_TAPE_IN, SB_TAPE_RD, SB_TAPE_WR, SB_TAPE_RD_HI, SB_TAPE_WR_HI,
	SB_DISK_EMPTY, SB_DISK_IN, SB_DISK_RD, SB_DISK_WR, SB_DISK_RUN, SB_DISK_OUT,
	SB_CARD_EMPTY, SB_CARD_IN, SB_CARD_RD, SB_CARD_WR,
	SB_JOY_IDLE, SB_JOY_READ, SB_MOUSE_IDLE, SB_MOUSE_READ, SB_NET_IDLE, SB_NET_DIRECT, SB_NET_RELAY, SB_COUNT};
static inline bool sb_disk_lit(int st) {return (st == SB_DISK_RD) || (st == SB_DISK_WR) || (st == SB_DISK_RUN);}

// what the machine's speed is doing, shown in the top right corner
enum {
	osd_none = 0,
	osd_fast,
	osd_rewind,
	osd_pause,
	osd_ffwd,	// one per factor of xtime_ffwd_signs, in its order
	osd_slow = osd_ffwd + XTIME_SIGNS(xtime_ffwd_signs),	// the same for xtime_slow_signs
	osd_rec = osd_slow + XTIME_SIGNS(xtime_slow_signs),	// recording, taking turns with the others
	osd_rec_off,	// its other phase, with no speed mode to take turns with
	osd_rzx,	// the same for an RZX recording
	osd_rzx_off,
	osd_rzx_play,	// an RZX playing, when the slot has nothing else
	osd_count
};

#include <QtOpenGL>
#ifdef _WIN32
#include <QOpenGLWindow>
#else
#include <QOpenGLWidget>
#endif
#include <QOpenGLBuffer>
#include <QOpenGLVertexArrayObject>

#include "xgui/shaderchain.h"
#include "xgui/displaysheet.h"

// the frame textures: the queue's four and the frames a shader may look back at
#define XP_RING_MAX	(4 + XSHD_HISTORY_MAX)

// where the image named in the title is (drives are 0..3, the divMMC's cards 5..6)
#define	MEDIA_TAPE	4
#define	MEDIA_CARD	5
#define	MEDIA_SRCS	7
#define	MEDIA_SNAP	-1

// the four bars beside a picture in a view, each cut to clip where there is one
QVector<QRect> fill_bars(const QRect& pic, const QSize& view, const QRect* clip);
// Letterbox: the screen area (the paper) as big as it takes to cover the room, centred on
// it. cover: its rectangle, pixels - all 0 with another fill; paper: its part of the
// frame, rows from the top, or with up from the bottom (a texture drawn into)
void fill_letterbox(const QSize& pic, const QRect& room, bool up, GLfloat cover[4], GLfloat paper[4]);

class MainWin;
class xSlideWin;
struct xSlideShow;		// emw_slides.cpp

// where a command line comes from, and what its answers are given to (kind: OSDL_*)
enum {CMD_CONSOLE = 0, CMD_PORT, CMD_SCRIPT, CMD_LINE};	// CMD_LINE: --exec's
typedef std::function<void(const QString& text, int kind)> xCmdPut;
bool con_free_text(const QString& line);
struct xConVar;

// a screen file shown over the paused machine (MainWin::viewOpen)
struct xScrView {
	bool on = false;
	std::atomic<bool> shown{false};	// drawn once: what the machine does now ends it
	bool waiting = false;		// at start-up: for the machine's first frame, which sets it up
	bool lib = false;		// from the Online Library: it comes back as the user closes the view
	QByteArray data;		// scr_read's
	QByteArray under;		// the machine's frame it covers, put back as it ends
	int underSwaps = -1;		// its bufSwaps, for its marks (frame_mix_back)
	int pal = 0;
	std::vector<unsigned char> dots;	// not a plain screen: drawn over the frame (xZxPic.dots)
	int border = -1;	// the color given with the picture, -1: found from it
	int phase = 0;		// the FLASH shown
	struct {		// of the frame drawn last: where the dots go, and the 16 colors
		int left, top, rows;
		unsigned int cols[16];
	} at = {};
	QTimer* flash = nullptr;
	QSet<int> keys;		// keys it took: their release is not the machine's
	bool click = false;	// clicked with nothing dragged: on till the time for a double click is over
};

// Whether the picture can go through OpenGL here; why not, when it cannot
bool gl_probe(QString* why);
// Its context made meanwhile on a thread of its own, for gl_probe() to take up;
// gl_probe_drop() when the probe is not going to be asked (the thread is waited for)
void gl_probe_begin();
void gl_probe_drop();

// netplay's frames over the picture and their buttons (emw_netlost.cpp); a guest's name as
// the host's link has it (emw_netplay.cpp)
QFrame* net_overlay(QWidget* parent, const char* name);
QPushButton* net_button(const QString& text, const char* name, const char* icon = nullptr);
QString net_peer_name(int peer);

// The picture through OpenGL: a child that covers MainWin and only draws.
// Keys and the mouse go past it to MainWin. Made only when gl_probe() says
// yes - with no context a GL widget takes the whole window down.
#ifdef _WIN32
// A native window of its own: Game Capture in OBS takes the surface that swaps, and with a
// QOpenGLWidget that is the whole window's, menu bar and all. Qt puts nothing over it: a
// widget there is made native too (over_picture), a see-through one is drawn by paintOver().
class xGLView : public QOpenGLWindow {
	public:
		xGLView(MainWin*);
		void place(const QRect& rc) {box->setGeometry(rc);}
		void repaint();		// at once, on screen or not
		void update();
		void makeCurrent();
		GLuint defaultFramebufferObject();
		QPaintDevice* canvas() {return dev.get();}
	protected:
		bool event(QEvent*) override;
#if QT_VERSION < QT_VERSION_CHECK(6,0,0)
		bool nativeEvent(const QByteArray&, void*, long*) override;
#endif
		void initializeGL() override;
		void paintGL() override;
	private:
		class xCanvas : public QOpenGLPaintDevice {
			public:
				xCanvas(QOpenGLFramebufferObject* f) : QOpenGLPaintDevice(f->size()), fbo(f) {}
				void ensureActiveTarget() override {fbo->bind();}
			private:
				QOpenGLFramebufferObject* fbo;
		};
		void paintKept();
		bool skipRequest = false;	// the pending UpdateRequest is for a frame already on screen
		MainWin* mw;
		QWidget* box;		// its place among MainWin's widgets, and its owner
		std::unique_ptr<QOpenGLFramebufferObject> kept;	// the last frame
		std::unique_ptr<xCanvas> dev;	// a painter's way into it: made with the context current
};
#else
class xGLView : public QOpenGLWidget {
	public:
		xGLView(MainWin*);
		void place(const QRect& rc) {setGeometry(rc);}
		QPaintDevice* canvas() {return this;}
	protected:
		void initializeGL() override;
		void resizeGL(int, int) override;
		void paintGL() override {}
		void paintEvent(QPaintEvent*) override;
	private:
		MainWin* mw;
};
#endif

// For a widget that comes up over the picture: made a native window where the picture is
// one, or it would be under it. Opaque ones only.
void over_picture(QWidget*);
// over the other such windows: QWidget::raise() does nothing for its parent's last child
void raise_native(QWidget*);

class MainWin : public QWidget, protected QOpenGLFunctions {
	Q_OBJECT
	friend class xGLView;
	public:
		MainWin(QMainWindow*);
		~MainWin();
		static void portCli(int port);		// --control, --control-port
//		Computer* comp;
		void rzxWatch();		// the RZX player told of a recording opened or closed
		void addSatellite(QWidget*, bool allKeys = false);
		int hotkeyOf(QKeyEvent*);
		bool cutHeld(QKeyEvent*);	// this key pressed a hotkey and is still down
		void hotkeysNote();
		void setMessage(const QString&, double secs = 3.0, int tag = OSDT_NONE);
		// full: what the Console says instead, a name or a path too long for the picture
		void setMessage(const QString&, const QString& full, double secs = 3.0);
		void fillUserMenu();
		QAction* keywinShow();
		// side: another side of the set in the deck or the drive, picked from its list;
		// note: what the OSD says once it is in
		void openMedia(const QString& path, int id, int drv, int run, bool pinned = false, bool side = false,
			const QString& note = QString());
		void toFront();
		void placeNative();
		void handOver(const xSingleArgs&);	// files another start of the program brings
		bool handReady = false;		// the start is over: they may be opened
		// a tape or a disk, read in the background
		void mountMedia(const QString& path, int id, int drv, bool pinned, const QString& from, const QString& note = QString());
		void sideStep(int step);	// the Next/Previous Tape or Disk keys
		void sideStepIn(int src, int step);	// ...the buttons: in the deck (MEDIA_TAPE) or a drive
		bool hasSides(int src);
		QString mediaIn(int id, int drv);
		void mediaThread(std::function<void()> work, std::function<void()> done);
		void fileSay(const QString& what, const QString& path);
		void mediaOpened(const QString& path, int id, int drv, int run, bool pinned, const QString& from, bool disk, const QString& note = QString());
		void padGame(const QString&);		// an image opened: player 1 takes its .pad, or its own table back
		void offerCheats();		// a game has been opened: it may have cheats in the online library
		bool openCheats(const QString&);	// a .pok, into the Cheats window
		void fsOverlay(QWidget*);
		void setMachine(const std::string&);
		void chooseMachine(const std::string&);		// the user's pick, see xm_choose
		// a Debugger session's machine and images (session_media): put in, nothing started
		void openSession(const QString& session, const QString& machine, const QStringList& media);
		void askStartMachine();
		void resetMachine(int);
		void resetTo(int);
		void hardReset();
		void divToggle(bool ask = true);	// the divMMC in or out, with the power off
		void addDivCards(QMenu*);
		bool drivesBack();		// asks to switch the divMMC off when it has the drives out
		void folderAsk();		// the first write to a folder asks before the folder changes
		void slowHint();		// the computer falls behind: Frame skip offered, once a run
		void nextCard(bool asked = false);		// the Next's own card: made from System/Next, or one the user has
		void writeNews();		// settings, an HDD or SD card image, the sound's WAV that could not be written
		void folderNews();		// says once when a folder could not take what the machine wrote
		void esxCheck();		// says when a card's esxDOS release is one the EEPROM will not start from
		QString esxSeen;		// the power cycle and cards it looked at last
		void fillDrivesMenu();
		void otherImages(QMenu*, int id, int drv, QAction* before = nullptr, int inlineMax = 8);
		void driveOp(std::function<void()>);
		void folderRefresh(bool ide, int which);	// a folder card (-1 the slot's, 0/1 divMMC's) or IDE device read again, running
		void folderRefreshAll();		// every folder card in use
		void folderSaid(const vfRefresh&, const QString& why);
		void cardEject(int card);
		void cardEjectKey();
		void diskOp(int, int);
		void diskNew(int);
		void diskSave(int, bool);
		void diskEject(int);
		void diskDoor(int);
		void tapeEject();
		void hddOpen(int, bool);
		void hddProps(int);
		void cardSay(int card, const QString& path);
		void sdcOpen(int, bool);
		void sdcNewEsx(int);
		void fillCardMenu(QMenu*, int);
		void fillDivMenu();
		void setTurbo(int);
		void addFavorite(const QString& path);
		bool recStart(const QString& file = QString());
	signals:
		void s_options();
		void s_hotkeys();
		void s_debug();
		void s_debug_off();
		void s_machine();		// setMachine() switched to another one
		// void s_prf_change(xProfile*);
		void s_scradr(int, int, int, int);

		void s_tape_show();
		void s_tape_progress(Tape*);
		void s_tape_upd(Tape*);
		void s_tape_blk(Tape*);

		void s_step();

		void s_rzx_rec(bool);		// recording started or stopped
		void s_rzx_start();		// a recording opened, the one rzx_playing names
		void s_rzx_stop();
		void s_rzx_upd(Computer*);
		void s_rzx_show();
		void s_watch_upd(Computer*);
		void s_watch_show();
		void s_scr_show();
		void s_snd_show();
		void s_heat_show();
		void s_keywin_rall(Keyboard*);
		void s_keywin_upd(Keyboard*);
		void s_keywin_watch(Keyboard*);		// the 50 Hz tick: repaint if the keys moved
		void s_keywin_host(QByteArray, bool, bool);	// a PC key to the machine: the Spectrum keys it presses, down, right side
		void s_keywin_shide();
		void s_keywin_conf();		// its settings changed by name
		void s_vars_applied();		// a setting changed by name: the rest as after Options' Apply
		void s_keywin_close();
		void s_keywin_snap();		// the window moved or changed size
		void s_keywin_menu(QMenu*);	// its settings wanted in that menu
		void s_emulwin_close();
	public slots:
		void d_frame();
		void zoomWindow();
		void doOptions();
		void padWinShow();
		void padWinModal();
		void cheatWinShow();
		void libWinShow(bool back = false);
		void slideWinShow();
		void slidesStart();		// as conf.slides says
		bool slidesOn() const;
		bool slidesShown() const;	// ...with a picture up, not loading the first
		bool viewUp() const {return scrView.on || slidesOn();}	// Esc closes a picture, or a show still loading
		void doDebug();
		void updateWindow();
		void applyOnTop();
		void redrawHeld();		// a paused picture through the colors now set
		// A screen file shown over the paused machine, drawn by the machine's own video and
		// the machine put back at once: open (false: said why), end (the machine goes on)
		bool viewOpen(const QString& path);
		void viewPicture(const xZxPic& pic, int border);	// border -1: found from it
		void viewTake(const xZxPic& pic, int border);
		void viewFlash();
		void viewEnd();
		void viewClose();		// by the user
		void viewHint();
		bool viewKeeps(int xkey);	// a hotkey that does not end it
		void pause(bool, int);
		bool inputResume();
		void tapStateChanged(int,int);
		void tapeNext();
		void onPrfChange();
		void kPress(QKeyEvent*);
		void kRelease(QKeyEvent*);
		void conStart();
		void execLine(const QString& line);	// --exec's
		bool consoleDown() const {return osdLog.isDown();}
		void keyTap(int id, bool down);		// a machine key of our own making, past the key events
		void loadShader(bool tell = false);	// tell: say so when it is ready too (the reload key), not only a failure
		bool reloadMedia();
		// quick saves (emw_saves.cpp)
		int saveState(int kind, QString* file = nullptr);	// file: where a written one went
		bool loadState(const QString& path);
		void loadStateSay(const QString& path);
		void quickSave();
		void quickLoad();
		void quickUndo();
		bool exitSave();		// false: it could not be written
		bool autoSave(int kind);	// the same; nothing to save is no failure
		void timedSave(int ms);
		bool resumeLast();
		void saveHistory();
		void recentSaves(QMenu* menu, const QString& dir);
		void fillPreview();	// Options moved a side fill setting
		// the Display look (emw_opengl.cpp, xgui/displaylook.h)
		void displaySettings();		// its sheet of knobs, beside the picture
		void lookParam(const QString&, float);	// a knob moved
		void lookPicked();		// the look or its values changed as a whole
		void flatPicked();		// ...Flat screen switched: also written to the config
		void placeSaved();
		void startSize();
		void keepSize();
		void keepPlace();
		void blStart();
		void fsStart();
	private slots:
		void updateScreen(QScreen*);
		void vsyncProbe();
		void vsyncUpdate();
		void updateSatellites();
		void menuShow();
		void menuHide();
		void optResize();
		void optApplied();
		void optApply();
		void dbgReturn();
		void rzxStateChanged(int);
		void rzxSeek(int);
		void rzxReplay(QString);
		void profileSelected(QAction*);
		void shdSelected(QAction*);
		void keySelected(QAction*);
		void palSelected(QAction*);
		void reset(QAction*);
		void gpInputChanged(int, int, int);
		void connected();
		void disconnected();
		void socketRead();
		void runEnded();

		void debugAction();
		void frame_timer();
	private:
		unsigned grabMice:1;
		long long mouseReadAt = 0;	// when a program last read the mouse, host ns
		bool relArmed = false;		// both release keys are down, nothing else since
		int menusOpen = 0;		// menus of this window up, submenus counted (PR_MENU)
		bool menuPick = false;		// the UI port picks an item: its aboutToShow opens nothing
		bool clickResumed = false;	// the button down took the pause off: its release is not the machine's
		bool menuPress = false;		// the left button went down on the file menu, and is down
		bool menuClick = false;		// the last left press was there
		int menuWheel = 0;		// the wheel's turn over it, less than a step
		bool pressTaken = false;	// the last press resized the window or ended a pause: no gesture starts with it
		QPoint gestureAt;		// where the gesture being done was clicked
		bool gestureClick = false;	// ...while it is done
		bool dotHeld = false;		// Dot Address by a click, its button still down
		void menuWatch(QMenu*);
		QMetaObject::Connection screenGeometryConnection;
		QMetaObject::Connection screenRateConnection;
		int vsyncShown = 0;		// the rate x100 the VSync note last gave
		int slowTicks = 0;		// fps ticks in a row the machine ran short of its rate
		bool slowAsked = false;		// slowHint has asked, this run
		QPoint movedTo = QPoint(-1, -1);	// the place the last Move gave, to tell it from one a config brought
		QPoint fsHome;		// where the window goes back to from fullscreen, taken on the way in
		QSize fsFree;		// and the size it goes back to, if it had one of its own (winFree)
		QRect fsNormal;		// a maximized one: what Restore gives back afterwards
		int fsStillGen = 0;		// the last fsStillEnd() is the one that counts
		void fsStill();
		void fsStillEnd();
		// the borderless window: the picture only, moved and resized by the mouse (emw_mouse.cpp)
		bool fsFromBl = false;		// fullscreen came from it: the way back goes there
		bool fsLast = false;		// the last updateWindow() had fullscreen entered, not only laid out (fsWait)
		bool fsWait = true;		// not placed yet: fullscreen is laid out, not entered (fsStart)
		bool blWait = false;	// the frame is given back, Qt has not taken it yet (blBack)
		int blWaitGen = 0;		// that wait's own timeout, not an older one's
		bool blBackDue = false;	// a blBack() is on its way: the frame and the way back are its
		QTimer blCover;		// a window covering the screen grows a line once it rests (Windows)
		void blFrameEvent();
		QAction* blAct;
		void blSet(bool on);
		void blFrame(bool on);
		void blBack();
		void blSync();
		void blKeep();
		QRect blPlace(const QRect& pic);
		QRect blWrap(const QRect& pic, bool* cut = nullptr);
		void blPut(const QRect& r);
		void blRetry(std::function<void()> put, bool max);
		void blMaxKeep(const QRect& pic);
		QRect blMaxRestore;		// a maximized framed window's Restore place, from before the borderless one
		QRect blMaxPic;		// ...and the picture's rect the borderless one started at
		bool blConf = false;		// the way back is to another config's place and size (blSync)
		QPoint blConfPos;		// ...that place, kept from the moves on the way
		void blConfBack();
		bool barsOver();
		int barsEdge();
		enum {
			BL_EDGE = 6, BL_CORNER = 16,	// the edge band, a corner's length along each side
			BL_SEEN = 64,		// how much of the kept place a screen must show
			BL_WAIT_MS = 250,	// the most the frame given back is waited for
			BL_SETTLE_MS = 300,	// a window covering the screen rests this long before it grows a line
			BL_GRAB_DRAG = 4	// times the drag distance, while a click would grab the mouse
		};
		enum {BLD_NONE = 0, BLD_ARMED, BLD_MOVE, BLD_SIZE};
		int blDrag = BLD_NONE;		// a press that may move it, or a move or resize done here
		Qt::Edges blEdges;		// the edges a resize done here takes
		QPoint blFrom;		// where the press was, on the screen
		QRect blGeo;		// ...the client area then, for a resize done here
		QPoint blFramePos;	// ...and the frame's place, for a move
		bool blCur = false;		// an edge's resize pointer is up
		bool blMovable();
		Qt::Edges blEdgesAt(QPoint at);
		void blHover(QPoint at);
		void blCursorOff();
		bool dotAt(QPointF w, QPoint* f);
		bool menuPoint(QPointF w, int act, int steps = 0);
		bool blEdgePress(QPoint at, QPoint gpos);
		void blArm(QPoint gpos);
		bool blDragTo(QMouseEvent* ev);
		bool mouseWouldGrab();
		xSatFilter* satFilter = nullptr;	// passes the tool windows' hotkeys on to this one
		friend class xBarFilter;
		// the pointer hides itself, still over the picture (conf.win.ptrHide)
		friend class xPtrFilter;
		QTimer ptrIdle;
		QPoint ptrLast;		// on the screen, at the last move that moved it
		bool ptrStill = false;		// the last move moved nothing
		bool ptrHidden = false;
		int ptrMode = -1;	// the option and fullscreen at the last ptrSync
		void ptrMoved(QPoint);
		void ptrArm();
		void ptrShow();
		void ptrSync();
		void ptrIdleOut();
		void ptrInit();
		unsigned rzxSeen = 0;			// the recording the player was last told of
		void releaseChord(QKeyEvent*, bool);
		void fast_key(bool);
		void fast_toggle();
		QPoint warpAim;		// where the last recentering aimed
		QPoint warpAt;		// that, moved along by readings that sit on it
		unsigned char warpTtl;	// readings it stays a candidate for
		unsigned char warpFail;	// recenterings the host undid in a row
		QPoint mouseLast;	// where the pointer was at the previous reading
		qint64 mouseAt = 0;	// when that was, paceClockNs
		QPointF mouseVel;	// how fast the hand went then, host pixels a millisecond
		double mouseRemX = 0.0;	// what the division by the zoom left over
		double mouseRemY = 0.0;
		bool mouseClipped = false;	// the system keeps the pointer in the window
		unsigned block:1;
		unsigned hasPicture:1;	// the emulation has handed over a frame
		unsigned newShown:1;	// the next paint shows a frame not painted before, for lateShown()
		int upSwaps;		// bufSwaps at the last upload the timer made, -1: upload
		unsigned refit:1;	// geometry changed: re-read the frame before painting it
		unsigned paintOwed:1;	// presentFrame asked, or a new size left an empty framebuffer
		long long paintCount = 0;	// the paints since start (paintNow), the light's too, for the control port
		long long paintAt = 0;		// when the last one was, paceClockNs
		long long paintGapMax = 0;	// the longest time between two since the control port last asked
		int quickSeq = -1;		// faster than x1: the picture last shown (frame_shown_seq)

		std::string shdLoaded;	// the shader the chain was loaded from...
		std::string shdPresetLoaded;	// ...and its preset
		bool lookStale();
		xDisplaySheet* dispSheet = nullptr;
		int mediaSrc;		// where the image in use is: a drive, the tape, a divMMC card, or a snapshot
		int sideSrc = -1;	// the drive or the tape last in use, kept while a side changes in it; -1 none
		int mediaSeen;		// the drive motors (bits 0..3), the tape playing, the cards read, as last seen
		QByteArray mediaRaw[7];	// what each drive, the tape and the cards held, as last seen
		int cardReads[2];	// the divMMC cards' read counts as last seen
		void watchMedia();
		Tape* setTape = nullptr;	// the tape whose set was looked for, and its path then
		QByteArray setRaw;
		bool setOn = false;	// and whether a set was looked for at all (Next tape of a set)
		bool tapeSides = false;	// the deck's tape can be stepped by hand (a set, or its archive's list) - not inSet
		QString sideHeld(int src);
		int sideSlot();
		void sideMenu();
		QString sideMenuKey;	// the disks sideMenu last looked at, and whether that drive had a side
		bool sideMenuHas = false;
		QString sideNext(int src, int step, QString* place);
		void sidePut(int src, const QString& path, const QString& place);
		QStringList tapeSeen;	// the tapes that were in, newest first, for the side a set turns back to
		void watchTapeSet(Computer*);
		void spareTape(Computer*, const QString& next, const QString& place);
		std::shared_ptr<xMount> tapeSpare;	// the next tape of the set, read ahead for auto play
		bool tapeSpareReady = false;		// ...and whole
		QString tapeSpareNext;		// its path and place in the set, as watchTapeSet found them
		QString tapeSparePlace;
		quint64 spareGen = 0;
		quint64 mountGen = 0;		// the last mount started (mountMedia)
		quint64 cheatGen = 0;		// ...and the last game looked up (offerCheats)
		QString cheatSaid;		// the image cheats were offered for, till another is opened
		// a file another start of the program brought (handOver)
		struct xHanded {
			QString path;
			int drv;
			int run;		// AR_*, -1: as Options says
			QList<std::shared_ptr<void>> from;	// xSingleArgs::from of each start that brought it
		};
		QList<xHanded> handed;		// still to open
		QTimer handTmr;
		bool handBusy = false;		// one is being opened, its question may be up
		QList<std::shared_ptr<void>> handFrom;	// of the one being opened or read: let go once it is in
		void handNext();
		void exiting(bool on);		// the window is closing, or it was called off
		xScrView scrView;
		bool viewShown() const { return scrView.on && !scrView.waiting; }	// the picture is the view's
		bool viewDraw();
		void viewStart();
		bool drawAhead(void (*prep)(Computer*, void*), void* arg);
		bool redrawHeldBy(void (*prep)(Computer*, void*));	// redrawHeld, prep as drawAhead's; false: not drawn
		void stxtMaskOn();
		void publishHeld(bool keepPrev = false);
		QString mountPath;		// ...the image it reads while it does, empty after
		int mountSrc = -1;		// ...and where it goes: a drive, or MEDIA_TAPE
		QString wavOutPath;		// the sound's file while it is recorded, as picked
		double hwMulSeen = 1.0;	// the board's turbo as last reported
		std::string macSeen;	// ...on this machine
		void watchClock();
		void watchPads();
		void fillPadMenu();
		bool padGameEdited();
		void padSaid(int slot, const char* what, const QString& name);
		int padK8 = -1;		// the joystick rows last seen: 1 an 8-button Kempston's, 2 the Next's, 0 any other's; +4 if there is no Kempston 2, +8 if it has 8 buttons, +16 if there is a Fuller
		void showMedia(const QString&, int src);
		bool shaderUsed();

		int timid;
		int secid;
		int cmsid;
		QImage osdImg[osd_count];
		QImage osdFit[osd_count];	// at the size drawn
		OsdSigns osdSigns;
		int ownSign = osd_none;	// recording or playing: kept out of a video of the window
		xInputOsd inputOsd;
		OsdWatch osdWatch;
		// the snow notice: once per image, over the shaded picture
		xSnowFall* snowFall;
		QPointer<QMessageBox> snowBox;
		QString snowImage;		// the image it goes by, the one the title names
		QStringList snowJoined;		// netplay guest: the images the game joined had in, not new ones when they run
		bool snowNoted = false;	// ...and it was shown for it
		int snowResets = 0;		// xUserResets it last saw: a reset starts the game again
		std::string snowMac;		// ...and the machine: another one is another run
		QImage plainKept;		// no GL: the picture under the snow, drawn once a frame
		void snowNotice();
		void snowBoxEnd();
		bool snowSignOn();
		void snowImageIs(const QString&, int src);
		void snowRestart();
		struct xIosdItem {QAction* act; int* field; int val;};	// val < 0: a switch
		std::vector<xIosdItem> iosdItems;
		void initIosdMenu(QMenu*);

		QTimer frm_tmr;
		QTimer backTmr;		// to the running light's next paint between two frames (backPlan)
		int frm_ns;

		int scrCounter;
		int scrInterval;	// frames to the next shot of a series
		int scrFrame = 0;	// the machine's frame it was last counted at
		bool shotDue = false;	// a shot to save in this paint
		bool shotClip = false;	// one to copy, asked for since the last paint
		QImage shotGrab;	// the picture as this paint showed it, for Source: Screen
		void shotTick();
		void shotTake();
		void grabPicture();
		QRect picRect();
		QSize devSize();
		QSize barsRound();
		void setBezelMost();
		void refitPicture();
		QImage readBack(const QRect&);

		OsdFont osdFont;
		void drawText(QPainter*, int, int, const QString&);
		int textWidth(const QString&);
		int textHeight();

		QTcpServer srv;
		int portAsked = 0;		// the control port asked for, 0: off
		QList<QTcpSocket*> clients;
		void portRead(QTcpSocket*, bool more = false);
		void portLine(QPointer<QTcpSocket>, const QByteArray&);

		struct {
			bool on = false;
			int frames = 0;
			xCmdPut put;			// of whoever asked
			QPointer<QTcpSocket> sock;	// a client of the port: its prompt and its next lines wait
			QTimer watch;			// for what stops the machine before the run is over
		} frameRun;				// `run N`
		QString runStart(int frames, const xCmdPut& put);	// why not, empty when it runs
		void runWatch();
		void runPause();
		void runOver(const QString& why);

		OsdLog osdLog;			// the messages and the console
		QSet<int> conKeys;		// view_key() of the keys down that went to the console
		QSet<int> zxKeys;		// ...and of those the machine was given
		QHash<int, int> cutKeys;	// ...and of those that pressed a hotkey: which one
		void conToggle();
		bool conKey(QKeyEvent*);
		bool conEdit(QKeyEvent*, bool cut);
		void conRun(const QString& line);
		void conComplete();
		int cmdDepth = 0;		// command() within command(): a script's lines
		bool cmdDirty = false;		// a setting changed, not yet written
		QTimer cmdSave;			// ...by the port: it will be in a moment
		bool cmdSet = false;		// this command changed one
		int cmdLines = 0;		// of the scripts one command runs
		qint64 cmdBytes = 0;		// ...and their size
		bool cmdStop = false;		// quit was said: a script ends there
		QString cmdScript;		// the script that runs
		QMap<QString, bool> cmdAsked;	// what the user said of the other computers it names
		bool varSave();
		bool conSaid(const QString& line, int from);
		bool runAction(const QString& name, const xCmdPut& put);
		QString glWords;		// the OpenGL the driver gave, for `info`
		friend struct xCommands;
		bool command(const QString& line, int from, const xCmdPut& put);
		void varApply(const xConVar&, bool on);
		void mountWait();

		void updateHead();
		void screenShot(bool clip = false);
		void videoRec();
		void rzxRec(bool finalize = false);
		void rzxContinue();
		void rzxContStep();
		void rzxFinalizeFile();
		int rzxContStage = 0;		// Open and Continue: 1 waits for the playback, 2 for the run to its end
		void grabScreen();
		void drawPicture(bool wide = false, bool soft = false, const QVector<QRect>* cuts = nullptr);
		bool signSmall();
		double watchScale();
		QRect modeSlot();
		QRect signPx();
		void drawSign(QPainter&, int);
		int speedOsd();
		int recOsd();
		void signsTake();
		void drawIcons(QPainter&, bool again = false);
		void drawInputOsd(QPainter&);
		void drawWatches(QPainter&);
		void presentFrame();
		void paintNow();
		void lateShown();
		void uploadFrame(bool prev = false);
		void uploadOffPaint(bool prev = false);
		void ringPush(bool prev = false);
		void renderFrame();

#if USE_QT_GAMEPAD
		QGamepadManager* gpadmgr;
#endif
		void mapJoystick(xGamepad*, int, int, int);
		void mapPress(Computer*, xJoyMapEntry);
		void mapRelease(Computer*, xJoyMapEntry);
		void portApply();
		void openServer(int port);
		void closeServer();
		QMenu* userMenu;
		QAction* viewAct;		// its first item, while a picture is shown or a slide show loads
		QMenu* bookmarkMenu;
		QMenu* profileMenu;
		QMenu* resMenu;
		QMenu* dskMenu;		// the floppies; its root opens the Disk manager
		QMenu* drvMenu;		// the same items under Media's Floppy Drives
		QMenu* cartMenu;
		QMenu* sdcMenu;
		QMenu* hddMenu;
		xDiskWin* diskWin;
		xPadWin* padWin;
		xPadWin* pads();
		xCheatWin* cheatWin;
		xLibWin* libWin = nullptr;	// built on first use
		xSlideWin* slideWin = nullptr;	// ...too
		std::shared_ptr<xSlideShow> slides;	// ...and this with the first show
		void slidesEnd();
		void slidesLook();
		void slidesTune();
		void slidesShow(const zxartPic& about, const xZxPic& pic);
		void slidesSay();
		void slidesHold(bool hold);
		bool slidesHeld() const;	// the show is paused on a picture
		void slidesGo(int by);
		bool slidesKey(QKeyEvent* ev);
		bool slidesPad(xGamepad* gp, int type, int num, int state);
		QString libScreen;		// a screen it has given to open
		QMenu* turboMenu;
		QMenu* shdMenu;
		QMenu* keyMenu;
		QMenu* ghostMenu;		// Keymap > Ghosting, after Type PC Symbols
		QMenu* sndMenu;		// the right-click menu's Sound: Mute and the Board filter
		QActionGroup* boardGrp;	// the Board filter's picks, there and in the mute button's list
		QAction* boardMacAct = nullptr;	// By machine of them
		void makeBoardActs();
		QAction *lowCutAct, *highCutAct;	// the Sound page's Low cut and High cut, beside them
		void addBoardActs(QMenu*);
		QMenu* padMenu;		// the window, then each player's joystick
		QMenu* palMenu;
		QMenu* dbgMenu;		// the toolbar's Debugger button: a click opens it, its list the panels
		QMenu* toolsMenu;	// the right-click menu's Tools, the menu bar's list
		QAction* pckAct;

		void initUserMenu();
		// the menu bar of the window around this one
		QMainWindow* frame;
		QMenu* fileMenu;
		QMenu* viewMenu;
		QAction* recAct;
		QAction* rzxRecAct;
		QAction* wavAct;
		QAction* fullAct;
		QAction* ratioAct;
		QAction* intAct;
		QMenu* stxtMenu;		// View > Crisp Text (conf.vid.smallText)
		QAction* watchOsdAct;		// View > Watches (conf.watchOsd)
		QAction* osdAct;		// View > Indicators and OSD (conf.osdShow)
		void smallTextSet(int);
		int stxtRows = 0;		// text rows the last picture shown had redrawn
		QLabel* sbText;			// the status bar's sign of it
		QList<QAction*> sizeActs;
		typedef struct {QAction* act; QString name; int id;} xCutAct;
		QList<xCutAct> cutActs;		// menu items that are hotkeys, to show the key
		QHash<int, QAction*> cutById;
		QAction* cutAct(const QString& name, int id, const QString& icon = QString());
		QAction* cutAction(QMenu*, const QString& name, int id, const QString& icon = QString());
		QMenu* keywinMenu(QMenu*);
		QAction* keywinShowAct = nullptr;
		QMenu* sizeMenu;
		QMenu* brdMenu;
		QAction* brdAnyAct;		// View > Border > Allow Smaller Sizes
		void fillBorderMenu();
		QMenu* fillMenu;
		QMenu* bezelMenu = nullptr;
		QActionGroup* bezelGroup = nullptr;
		void fillBezelMenu();
		QDialog* bezelDlg = nullptr;	// Bezel > Settings...: the cabinet's sliders, by the window
		xBezelSheet* bezelSheet = nullptr;
		void bezelSettings();
		QMenu* recentMenu;
		void fillRecent();
		QMenu* quickMenu;
		QAction* resumeAct;
		void syncResume();
		qint64 timedMs = 0;		// running time since the last periodic autosave
		void fillQuickSaves();
		// the toolbar and the status bar (emw_bars.cpp)
		QToolBar* toolBar;
		QToolBar* fsTool = nullptr;	// the same buttons over the picture in fullscreen and the borderless window, under fsBar
		QWidget* fsToolBox = nullptr;	// what holds fsTool: placed, shown and hidden in its stead
		QStatusBar* statusBar;
		QLabel* sbMachine = nullptr;
		QLabel* sbClock;
		QLabel* sbTape;
		QProgressBar* sbTapeBar;	// where the tape stands in this block
		QLabel* sbDisk[4];	// "A:" and so on
		QLabel* sbDiskIcon[4];
		QWidget* sbDiskBox[4] = {nullptr, nullptr, nullptr, nullptr};
		QLabel* sbCard;		// "SD" and the light of the divMMC's cards or the machine's own
		QLabel* sbCardIcon;
		QWidget* sbCardBox = nullptr;
		int sbCardShown = -1;
		int cardLight = SB_CARD_IN;
		int cardLook[3][2] = {{0, 0}, {0, 0}, {0, 0}};	// reads and writes at the last look: the divMMC's two cards, the slot's
		QLabel* sbTapeIcon;
		QWidget* sbTapeBox = nullptr;
		QLabel* sbJoyIcon;
		QLabel* sbMouseIcon;
		QWidget* sbInputBox = nullptr;
		// netplay (emw_netplay.cpp): its light, its menus, the guests asking in
		QLabel* sbNet = nullptr;
		QLabel* sbNetIcon = nullptr;
		QWidget* sbNetBox = nullptr;
		QString sbNetText;		// all of it, whatever there is room for
		bool sbNetBrief = false;	// the ping alone
		int sbFpsWidth = 0;		// without VSync's word
		bool sbBarRoom = true;		// the tape's progress has its place
		std::atomic<bool> netDue{false};	// an update is on its way to the GUI thread
		unsigned netNotes = 0;			// the notes shown so far
		unsigned netScreen = 0;			// the lines over the picture shown so far
		unsigned netPassWarned = 0;		// the attempt whose wrong password was told
		long long netReplaySeen = 0;		// the light: frames run again as of netReplayAt (ms)...
		qint64 netReplayAt = 0;
		int netReplayRate = 0;			// ...and a second
		QList<QPair<qint64, long long>> netStallLog;	// the light: the waits for the others as they changed, a minute back
		QMap<QString, QPointer<class QDialog>> netAsks;
		void initNetplay();
		// a netplay session (npsync.h): the HELLO said, the guests in it
		unsigned netHelloFor = 0;		// the attempt the HELLO went for
		QMap<int, int> netSyncGuests;		// host: the guests in the game, each with its slot (-1 none)
		QSet<int> netNavigators;		// host: guests with no slot whose pointer is shown
		QMap<int, int> netColors;		// host: each participant's colour, by its id (the host's 0)
		QByteArray netRosterSent;		// host: the roster as it went last
		std::vector<netPlayer> netRoster;	// guest: as the host said it
		void netSendRoster();
		void netSetRole(int peer, int role);
		int netHostRole = 0;			// host: its own, NPRO_* (a player); slot 0 stays its
		void netSetHostRole(int role);
		void netPtrGone(int owner);
		void netSetColor(int id, int color);
		// pointers and marks over the picture (emw_netmarks.cpp), by owner id: the others' and
		// this side's own strokes
		struct netRing {
			QPoint at;
			qint64 t;			// the click (ms): a ring grows from it and fades
		};
		struct netMarks {
			QPoint at;			// the pointer, quarter dots of the whole frame
			bool on = false;		// over the picture
			bool pen = false;		// drawing
			qint64 movedAt = 0;		// the pointer's last move (ms): it goes out a while after
			QList<QVector<QPoint>> strokes;
			QList<netRing> rings;
			qint64 drawnAt = 0;		// the last stroke's end (ms): the marks stay a while after it
			quint64 gen = 0;		// changed as lines go: the window draws its picture of them again
		};
		void netStrokeEnd(netMarks&);
		QMap<int, netMarks> netMarkOf;
		QTimer netMarkTimer;			// fading, and this side's pointer sent
		void netMarkWake();
		QVector<QPoint> netPtrOut;		// this side's pen points not sent yet
		QPoint netPtrAt;
		bool netPtrOn = false;
		bool netPenDown = false;
		bool netPenFresh = false;		// the next points open a stroke
		bool netPenMoved = false;		// the stroke is a drag, not a click
		bool netPtrDirty = false;
		QPoint netPenStart;			// where the stroke began
		qint64 netPtrMovedAt = 0;		// this side's pointer's last move, for a shot
		qint64 netPtrSentAt = 0;		// the last sent, and with the pen down or not
		bool netPtrSentPen = false;
		bool netMayPoint();
		int netOwnId();
		bool netFrameAt(QPointF w, QPoint* f);
		void netPtrMove(QPointF w);
		bool netPenPress(QPointF w);
		bool netPenRelease();
		void netPtrSend();
		void netMarksIn(int peer, const uint8_t* data, size_t size);
		void netMarksTick();
		void netMarksClear();
		void drawNetMarks(QPainter&);
		std::vector<struct netMarkView> netMarksView(bool own);
		void netMarksOnto(QImage& img, std::function<QPointF(QPoint)> map, double dot, double ax);
		QImage shotImage();
		void netMarksPublish();
		QRect shotGrabRc;		// where shotGrab is in the window, device pixels from the bottom
		void netAllObserve();
		void netCommand(int id);		// a Netplay menu item or its key (XCUT_NP_*)
		static QString menuKeyText(const QString& name, int id);	// a refilled menu's item, its hotkey after a tab
		void netSyncMessage(int peer, const std::vector<uint8_t>& msg);
		void netSendHello();
		std::string netOwnMac;			// guest: its machine before a join switched it, till the game
		std::string netHomeMac;			// guest: its machine before the game, till the session ends
		bool netBorrowSaid = true;		// the borrowed settings said at the session's end
		bool netTakeMachine(const std::string& sig, const std::string& hints, std::string* why);
		void netLeaveSaying(const QString& text);
		// the host's SD card coming (guest) or going to each guest (host), as the bars show it
		void netCardIn(const std::vector<uint8_t>& msg);
		void netMachineComing();		// guest: the host's machine on its way, its wait counted from now
		qint64 netCardSaidAt = 0;
		qint64 netCardHeadAt = 0;		// guest: the card's head came (ms), 0 none on its way
		int netCardWants = 0;			// guest: answers to its asks in a row that still lacked parts
		int netCardLists = 0;			// guest: other STATEs in a row that lacked parts
		bool netCardAsked = false;		// guest: it asked for parts, none came since
		// guest: this side's own System/Next read for the parts of the host's card it holds too
		// (npc_own_find), once till a STATE goes in; the ask for the rest waits for it
		std::shared_ptr<struct netOwnLook> netOwn;
		bool netOwnLooked = false;
		bool netOwnStart(int peer, uint32_t serial, const npcManifest& m, const std::vector<uint32_t>& want);
		void netOwnEnd(const std::shared_ptr<struct netOwnLook>& look, bool done);
		void netOwnStop();
		void netOwnFinish();
		void netCardAsk(int peer, uint32_t serial, const std::vector<uint32_t>& want);
		QMap<int, npCardSent> netCardOut;	// host: the card on its way to each guest
		QMap<int, uint32_t> netCardOutSeen;	// ...by which sending, once shown
		QMap<int, qint64> netCardOutAt;		// ...since when (ms)
		void netCardOutShow(const npStatus& st);
		unsigned netBorrowFor = 0;		// the attempt a refusal's machine was taken for: once each
		QMap<int, netBuild> netPeerBuild;	// host: each guest's, from its HELLO, for the roster
		int netResyncSeen = 0;			// resyncs said: one with a build of another core says so
		int netPauseMask(int msk, bool on);
		void netOwnPausesEnd();
		// a guest's Pause (Guests' Pause, NPGP_*)
		QMap<int, qint64> netPauseAsk;		// host: the guests asking for a pause, since when
		QSet<int> netPauseGiven;		// host: those it was given to: they may go on
		QMap<int, qint64> netPauseNo;		// host: when each was last turned down
		QFrame* netPauseBar = nullptr;		// host: the request, over the picture
		QLabel* netPauseText = nullptr;
		QTimer netPauseTimer;			// host: a request goes unanswered
		int netPauseRule = 0;			// guest: the host's Guests' Pause
		void netPauseIn(int peer, int on);
		void netPauseAnswer(int peer, int what, int secs = 0);
		void netPauseGive();
		void netPauseRefuse(bool all);
		void netPauseShow();
		void netPauseReset();
	public:
		void netSetGuestPause(int rule);
	private:
		// a link lost (PR_NETLOST, a guest's bar, the host's wait), a player drawing: emw_netlost.cpp
		struct netLostState;
		struct netLostFree {void operator()(netLostState* p) const;};
		std::unique_ptr<netLostState, netLostFree> netLostSt;
		netLostState& NL();
		typedef QList<QPair<QString, std::function<void()>>> netButtons;	// a bar's: text, what it does
		void netLostTick(const npStatus& st);
		void netLostShow(const QString& text, const netButtons& buttons);
		void netLostHide();
		netButtons netRejoinButtons();
		void netGuestEnded(const npStatus& st);
		void netGuestOver(const npStatus& st, bool guest);	// a session's end, the bar's part
		void netStateTaken();
		void netJoinAgain();
		void netGoneIn(const npStatus& st);
		void netWaitShow();
		void netWaitSend();
		void netWaitEnd();
		void netWaitIn(const uint8_t* data, size_t size);
		void netWaitBack(int peer);
		bool netFolderSend(int peer);
		bool netFolderAsking = false;	// the host is asked about its folder card
		void netOverlaysPlace();
		void netOverlaysChanged();		// one came or went
		QList<QWidget*> netOverlays();		// those up now
		void netDrawToggle();
		void netDrawRoster();
		void netPenIn(int peer, int on);
		void netPenSend(bool on);
		void netHandsBack(const char* msg);
		bool netDrawMine();			// this side draws now, its slot kept
		bool netDrawingNow();			// guest: the pen asked for
		// tests (--np-host, --np-join): a session started, guests let in, no questions
		int netTest = 0;		// NP_ROLE_*
		QString netTestServer;
	public:
		void netTestStart(int role, const QString& server);
		void netTestEvents(int ms, unsigned seed, const QString& open);
		void netTestRoles(int ms, unsigned seed);
		void netTestHostile(int frame);
		void netTestOpen(int frame, const QString& path);
		std::vector<netPlayer> netPlayers();
	private:
		void netUpdate();
		void fillNetMenu(QMenu*);
		void netContextMenu(const QPoint& at);
		QPixmap sbPix[SB_COUNT];
		int sbTapeShown = -1;
		int sbDiskShown[4] = {-1, -1, -1, -1};
		int sbJoyShown = -1;
		int sbMouseShown = -1;
		int flpSeen[4] = {0, 0, 0, 0};	// since the last look: bit 0 read, 1 written, 2 the head stepped, 3 the motor turned (the selected drive)
		int flpTrk[4] = {0, 0, 0, 0};	// the track the head was on the frame before
		int tapeLight = SB_TAPE_EMPTY;	// SB_* as the last look found them
		int diskLight[4] = {SB_DISK_EMPTY, SB_DISK_EMPTY, SB_DISK_EMPTY, SB_DISK_EMPTY};
		int diskTrk[4] = {0, 0, 0, 0};	// the head's cylinder, read each frame and at each look
		int diskOsd = -1;		// the drive lit over the picture, as the last look chose it
		QPixmap diskPix[4];		// each drive's light with its number, made when either changes
		int diskPixKey[4] = {-1, -1, -1, -1};
		const QPixmap& diskLightPix(int drv);
		void diskIconShow(int drv);
		void diskTrkFrame();
		int lightPhase = 0;
		void lightLook();
		bool joySeen = false;		// read since the status bar last looked
		bool mouseSeen = false;
		QMenu* flpMenu[4] = {nullptr, nullptr, nullptr, nullptr};	// each drive's own, from the Drives menu
		void tapeMenu(const QPoint&);
		QLabel* sbFps;
		QAction* mbShowAct = nullptr;	// none on a mac: the menu bar is the system's
		QAction* tbShowAct;
		QAction* sbShowAct;
		QAction* topAct;
		QAction* ptrAct;
		QAction* pauseAct;
		QAction* fastAct;
		QAction* tapeAct;
		QAction* tapeRecAct;
		QAction* mouseAct;
		QAction* ffAct;
		QAction* slowAct;
		int slowShown = 0;		// the slow speed its icon shows
		int ffShown = 0;		// the fast forward speed its icon shows
		int tbHeld = 0;			// the time key a toolbar button holds down
		bool tbDown = false;		// a time button is down: its click is not a switch
		QAction* rewAct;
		QAction* diskAct;
		QAction* divAct;		// the divMMC on or off: hotkey and toolbar
		QAction* divItem;		// the same in the menus while it is off
		QMenu* divMenu;			// while it is on: its cards, and the switch
		QAction* muteAct;
		QAction* watchAct;
		QMenu* helpMenu;
		typedef struct {QString id; QString group; QAction* act; int kind; QMenu* list;} xTbItem;
		QList<xTbItem> tbCatalog;	// everything a button can be
		QStringList tbList;		// what the bar holds, ids and separators
		const xTbItem* tbFind(const QString&);
		void initBars();
		void initMachineMenus();
		void tbBuild();
		void tbFill(QToolBar*);
		void tbSize(QToolBar*, int);
		void tbAuto();
		QTimer tbRestyled;		// a style or a font changed the buttons' widths
		void tbApply();
		void tbMove(int, int);
		void tbMenu(const QPoint&, int);
		void showBars();
		void syncActions();
		void speedIcons();
		void tbLetGo();
		QMenu* volumeMenu();
		class xVolBox* volPop;
		QTimer volTimer;
		void volumeChanged();
		void updateStatus();
		void sbFitted();
		int sbNetWidth(bool brief);
		bool sbSize(int width);
		void sbAuto();
		void cutTexts();
		void cutText(const xCutAct& cut);
		void initMenuBar();
		// the menu over the picture in fullscreen, while the pointer is at the top
		QMenuBar* fsBar = nullptr;
		QWidget* mbHint = nullptr;	// the strip at the top while the pointer is in a window's band
		void mbHintShow(bool);
		QTimer fsShow;
		QTimer fsReplace;	// the bars over the picture placed again once the window has its new width
		int fsY;		// where the pointer was last seen over the window, -1 for gone
		int fsX = -1;		// ...and across it: a borderless window's top corners resize it
		bool fsPress = false;	// ...with a mouse button down: a drag, which the bars do not cover
		unsigned fsTall:1;	// a line taller than the screen, while a menu is up
		unsigned winFit:1;	// the window is not the zoom's size: the picture is fitted to it
		unsigned winFree:1;	// given another size by the user or the system, not maximized
		unsigned stateMoving:1;	// maximized or restored: laid out once its size has come
		QSize wszAsked;		// the zoom's size, the picture's area the window was last given
		QSize frameAsked;	// ...and the frame's around it, bars and all
		QSize restoreFree;	// started maximized: the size the first Restore gives (startSize)
		QSize frameSeen;	// the frame's size at the last look: did it change, or only the bars
		bool laidShown = false;	// the last layout was of a shown window (updateWindow)
		// a cabinet on or off: the picture stays where it is on the screen (cabPlace)
		QString cabLaid;	// the cabinet the window was last laid out with, empty for none
		QRect picLaid;		// the picture's place in this widget then, its pixels from the top (picTop)
		struct {
			bool had = false;	// the cabinet came on in a window of the zoom's size: it goes back
			QPoint from;		// ...to its corner then (frame_corner), kept till it has gone back
			bool put = false;	// the corner it was put at with the cabinet on is known
			QPoint at;
		} cabWin;
		bool barsAgain = false;	// laid out again once, the bars measured before they showed
		bool cabShown();
		bool framed();
		QRect picTop();
		void cabPlace(const QString& cab, bool zoomWas, const QPoint& cornerWas);
		void cabCornerFit(const QPoint& to);
		bool maxWanted();
		void fitWindow();
		bool fsCompose(bool);
		bool fpsOsd();
		bool fsHeld();
		bool fsCovers();
		QSize fsRoom();
		bool fsRefit = false;	// a refit to the fullscreen size the window got is queued
		void popupUserMenu(const QPoint&);
		void popupRecent();
		void placeWindow();
		QTimer fsLinger;	// the bars over the top, the pointer gone from them
		void fsReveal(QPoint at, bool held = false);
		bool fsGone(int y);
		void fsHide();
		void fsPlace();
		bool mbHidden();
		void mbSet(bool);
		void mbGoneNote(bool);
		bool mbSeen = true;	// the menu bar as the last Options apply or View left it
		void showAbout();
		void openManual();
		void favManage();
		void calcCoords(QPoint, bool);
		void watchGrab(QPoint);
		bool dragFar(QPoint);
		bool watchDragTo(QMouseEvent*);
		void watchDrop();
		QPoint watchFrom;		// where the press on the watches was
		bool mouseGesture(int, Qt::KeyboardModifiers, QPoint);
		QPoint winCenter();		// the middle of the window, on the screen
		void winCursorTo(QPoint);
		QPoint winCursorPos();
		bool winFar(QPoint);
		bool winInner(QPoint);	// a point on the screen is in the picture, off its edge
		bool mouseHeld();
		void mouseGrabOn();
		void mouseGrabOff();
		void mouseRecenter(int fresh = 0);
		void mouseWarp();
		void mouseRead();
		void mouseWatch();
		void rawMouse(bool);
		bool mouseByStep();
		void mouseClip(bool);
		void dropAsk(QString);
		int askRun();
		int askRunKeep(const QString&);

		void xkey_press(int, bool cmd = false, QKeyEvent* ev = nullptr);
		void xkey_release(int);
		void xcut_release(int);
		void nmi_let_go();
		int mapHotkey(const QKeySequence&, int, Qt::Key*, Qt::KeyboardModifier*);
		bool padHolds(int);
		bool mapIsHotkey(const xJoyMapEntry&, int cut = -1);
		// what the players' buttons have pressed and not let go of yet
		struct padPress {
			xGamepad* gp;
			xJoyMapEntry ent;
			unsigned gone;		// xKeysGone as it was pressed
			bool met;		// mapReplayHeld()'s
		};
		QList<padPress> padDown;
		int padFind(xGamepad*, const xJoyMapEntry&);
		bool mapCounts(const xJoyMapEntry&);
		void mapSend(xGamepad*, const xJoyMapEntry&);
		void mapReplayHeld(xGamepad*);
		void mapDropKeys();
		void mapChanges();
		void xcut_drop();
		QSet<int> padTaken;		// keys down that a player took, by scan code
		bool padKey(QKeyEvent*, bool);
		bool padLive();
#if defined(__WIN32) && STICKY_KEY
		friend void win_mods_msg(void*);
		void winMods(int scan = 0, bool down = false);
		void winModsLetGo();
#endif
		void mapOut(xGamepad*, const xJoyMapEntry&);
		long long padTurboNs = 0;	// when turbo was last stepped
		void mapZxKey(Computer*, int, bool, int stick = 0);
		void machineKey(Computer*, keyEntry*, bool);
		void mapKeySeq(const xJoyMapEntry&, bool);

		void closeEvent(QCloseEvent*) override;
		bool eventFilter(QObject*, QEvent*) override;
		bool focusNextPrevChild(bool) override {return false;}	// Tab is a key of the machine
		void dragEnterEvent(QDragEnterEvent*) override;
		void dropEvent(QDropEvent*) override;
		void paintEvent(QPaintEvent*) override;
		void keyPressEvent(QKeyEvent*) override;
		void keyReleaseEvent(QKeyEvent*) override;
		void mousePressEvent(QMouseEvent*) override;
		void mouseDoubleClickEvent(QMouseEvent*) override;
		void contextMenuEvent(QContextMenuEvent*) override;
		void mouseReleaseEvent(QMouseEvent*) override;
		void mouseMoveEvent(QMouseEvent*) override;
		void wheelEvent(QWheelEvent*) override;
		void focusOutEvent(QFocusEvent*) override;
		void focusInEvent(QFocusEvent*) override;
		void timerEvent(QTimerEvent*) override;
		void moveEvent(QMoveEvent*) override;
		void resizeEvent(QResizeEvent*) override;
		void paintPlain(QPainter&);
		xGLView* glw = nullptr;		// the picture through OpenGL; none: drawn here, plain
		// The frames' textures, a ring written at curtex: four for the queue, and as many
		// more as the shader looks back (OriginalHistoryN). ringSeq: a slot's place in
		// the row of frames, so the frame N back is known to be that one
		int curtex = 0;
		int ringSize = 4;
		int ringCount = 0;
		int heldShift = 0;		// held paints since the machine's last frame, added to its number
		GLuint texids[XP_RING_MAX];
		xFrameTex ringInfo[XP_RING_MAX];
		int ringSeq[XP_RING_MAX];
		GLuint curtxid;
		QList<GLuint> queue;
		void initializeGL();
#ifndef _WIN32
		void resizeGL(int,int);
#endif
		void paintGLView();
		void paintTop(QPainter&, bool again = false);
		bool overUp();
		void paintOver(QPainter&);
		void updateOver();
		void cleanupGL();
		bool glReady = false;		// initializeGL has run: the textures and programs are real
		xShaderChain chain;		// the shader's passes, and the built-in program
		xChainFrame chainFrame;		// this paint's frame, for the chain
		bool shdSettled = true;		// the load's outcome has been told
		bool shdTell = false;		// ...and is told when it is a success too (the reload key)
		bool sheetTimed = false;	// the chain is timed for a sheet of knobs (conf.vid.shdTiming)
		bool gpuAsked = false;		// ...and for the control port's gpu-time
		bool chainPoll = false;		// a paint is asked for a chain being built while the machine stands
		void chainFrameSet();
		void shaderSay();
		QOpenGLVertexArrayObject vao;
		QOpenGLBuffer vbo;
		// the side fill (emw_opengl.cpp): the frame shrunk and blurred in fillTex[0]
		xGlProgram fillDown;
		xGlProgram fillBlur;
		xGlProgram fillDraw;
		int fillState = 0;		// its programs: 0 not built yet, 1 there, -1 no fill
		bool fillFboOk = false;
		bool fillPrograms();
		GLuint fillTex[2] = {0, 0};
		GLuint fillFbo[2] = {0, 0};
		QSize fillSize;
		GLuint fillPic = 0;		// Mirror: the picture as shown, read back from the framebuffer
		QSize fillPicSize;
		bool fillOn = false;		// this paint has drawn it
		bool fillWide = false;		// as the picture itself, drawn on past its edges (sfill_sharp)
		// the picture's quad with its coordinates run on to the view's edges: drawPicture(true)
		QOpenGLVertexArrayObject vaoWide;
		QOpenGLBuffer vboWide;
		QRect wideFor;			// the picture's rectangle and the view's size it was made for
		QSize wideView;
		void initFill();
		bool fillWanted();
		void prepareFill();
		void drawFill(const QRect* clip = nullptr, bool dimOnly = false);
		// What is around the picture (emw_around.cpp), for the built-in program and a
		// chain: Stretched Edges drawn by the look's own shader, the other fills from
		// the picture as it is seen. An old one-pass file keeps the fill above.
		xGlProgram aroundDraw;
		int aroundState = 0;		// its program: 0 not built yet, 1 there, -1 none
		xSoftTex seen;			// the picture as drawn, in a texture the window's size (one level; tex: it is there)
		xSoftTex aroundSoft;		// ...shrunk and blurred
		bool fillAround = false;	// this paint's fill is this one
		bool aroundOk = false;		// ...and its textures are there to draw again from
		void initAround();
		void dropAround(bool programToo = true);
		bool aroundPrograms();
		bool seenTarget(const QSize& view);
		void aroundPaint(const QRect* clip = nullptr);
		void aroundEdges(const QRect* clip, bool more);
		void aroundUniforms(const QRect& pic, const QSize& view, bool only, int fill, bool bezel);
		void aroundDim(const QRect* clip);
		double glassRadius(const QRect& pic);
		QPointF glassBend(int ph);
		int mirrorDepth(const QRect& pic);
		// the light running behind the cabinet, painted between two frames in slow motion too
		bool backLightOn() const;
		bool backLightDue() const;
		void backStep();
		void backPlan();
		void backPresent();
		void backPaint();
		// the cabinet around the picture (conf.vid.bezel, xgui/bezelskin)
		xBezelSkin bezelSkin;
		xBezelGeom bezelGeom;		// where it stands this paint
		GLuint faceTex = 0;		// its face, the window's size
		QString faceKey;		// what the face was drawn for
		GLuint backTex = 0;		// the backdrop behind it: a tile of carbon or hexagons, or the user's picture
		QString backKey;		// what it was made for
		QRectF backAt;			// where it lies, device pixels from the bottom left (a tile: its size)
		bool backSheen = false;		// ...carbon: a clear coat's sheen over it
		bool backHex = false;		// ...hexagons: the room's light over them
		bool backRun = false;		// ...and a light running along their channels, by backClock
		bool backRainbow = false;	// ...each of a color of its own, not conf.vid.bezelLight
		double backClock = 0;		// its seconds: on in each paint, by the time since the last one
		QElapsedTimer backTick;		// (at most 0.1 s: hidden, no paint, so it stands)
		long long backFrom = 0;		// when the machine's last frame was painted, paceClockNs
		bool backOwed = false;		// backPresent asked for the paint
		double backHold = -1;		// >= 0: held at that second (control port, for shots)
		QString backWant;		// the window and the skin it was looked for for...
		QElapsedTimer backLook;		// ...and when: the user's file looked for again a second on
		QString backPicKey;		// the user's picture read last (file, time, picks), and it whole
		QImage backPic;
		QString bezelKey;		// the skin and depth the fit was told of
		QString bezelName;		// the skin asked for last, read or not
		int bezelSerial = -1;		// ...and the skins' files as they were then (bezel_skins_serial)
		int bezelTried = -1;		// ...and an overlay's place tried on (bezel_overlay_try_serial)
		QImage overlayScaled;		// the part of the overlay's PNG the window shows, at its size, rows up
		QString overlayScaledKey;
		bool bezelOn = false;		// a cabinet is drawn: chosen, its skin there, no old one-pass shader
		// what is drawn is an overlay: its picture over the screen
		bool overlayOn() const {return bezelOn && bezelSkin.overlay();}
		xSoftTex bezelSharp;		// the picture at the machine's own dots, for its reflection by the glass
		xSoftTex bezelSoft;		// the picture small and blurred, for its reflections
		bool bezelSync();
		void bezelFace(const QRect& pic, const QSize& view);
		void overlayFace(const QRect& glass, double rad, const QSize& view);
		void bezelBackdrop(const QSize& view);
		void dropTex(GLuint& tex, QString& key);
		void putTex(GLuint& tex, const QImage& img, GLint wrap);
		QRect glassRect(const QRect& pic);
};
