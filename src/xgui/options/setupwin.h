#pragma once

#include <QMap>
#include <QDialog>
#include <QKeyEvent>
#include <QShortcut>
#include <QComboBox>
#include <QButtonGroup>
#include <QGridLayout>
#include <QFrame>
#include <QToolButton>
#include <QStackedWidget>
#include <QLabel>
#include <QModelIndex>
#include <QKeySequence>

#include "../../xcore/xcore.h"
#include "../../xcore/vidrec.h"
#include "../../xcore/vscalers.h"
#include "../bezelsheet.h"
#include "../bezelskin.h"
#include "../portwatch.h"
#include "../displaysheet.h"
#include "opt_romset.h"
#include "opt_diskcat.h"
#include "opt_tapecat.h"
#include "opt_hotkeytab.h"
#include "opt_paledit.h"
#include "opt_filetypes.h"
#include "opt_fileassoc.h"

#include "ui_rsedit.h"
#include "ui_setupwin.h"
#include "ui_layedit.h"

class QRadioButton;
class QTextEdit;
class QThread;

class SetupWin : public QDialog {
	Q_OBJECT
	public:
		SetupWin(QWidget*);
		void prewarmFfmpeg();
		void stopProbe();
		void benchApply();
	public slots:
		void start();
		void startHotkeys();
	protected:
		void moveEvent(QMoveEvent*) override;
	private:
		bool inBench = false;		// benchApply(): no files written, the sound output left alone
		struct {			// the machine's page as filled: applyMachine() sets only what moved
			double cpu = 0, psg = 0;
			int mem = 0;
		} shown;
		void fillPages();
		void machPageState();
		void noteShown();
		QDialog* popOut(QWidget*, const char*);
		void cfgLoaded();
		void fillRomSlots();
		void fillRomSummary();
		void makeDevWidgets();
		void buildSidebar();
		void buildDevices();
		QToolButton* devRow(QGridLayout*, const QString&, QWidget*, QWidget*, const char*);
		QToolButton* sheetButton(QWidget*, const char*);
		void buildStart();
		void fillDevSummary();
		void fillDivFirmware();
		void divFirmwareFile();
		bool applyDivFirmware();
		void showDevRows();
		void showBoardStorage();
		void makeSoundGroup();
		void soundPageOn(bool);
		void sndOwnShow();		// the own picks' texts and the Sound page's marks, as the lists stand
		void fillNextGroup();
		void showDriveRows();
		void tidySoundPage();
		void driveVolEnable();
		void fillGsRom(const QStringList&);
		void fillDosRom();
		void addRomSlot(int, QString, int, const QStringList&, bool, int, QRadioButton* = NULL);
		QString romSlotFileName(int);
		void romSlotPick(int, const QString&);
		void romSlotFile(QComboBox*, int);
		void fillDbgPalette();
		void fillLogPage();
		void applyLogPage();
		void applyMachine();
		void applyGlobal(bool pagesOwn);
		// video recording
		void buildRecording();
		void buildFolders();
		void buildPause();
		void buildSaves();
		void fillSaves();
		void applySaves();
		void buildNetwork();
		void fillNetwork();
		void applyNetwork();
		void fillRecording();
		void applyRecording();
		void showFfmpeg();
		void askFfmpeg(const QString& prog);
		void probeFfmpeg();
		void showProbe(const vrecProbe&);
		void fillCodecs(unsigned works);
		void showRecCmd();
		void recEnables();
		QWidget* recCondBox(QCheckBox*, QComboBox*, QLineEdit*, const QString&);
		void showRecSize();
		void recSizes(QSize*, QSize*);
		void showShotSize();
		vidFit pageFit();
		int fitInt();
		int fitKeep();
		void alignVideoLabels();
		xRecord recFromUi();
		// the side fill's strength, in a pop-up under the gear beside its list; the
		// window shows each move at once, and Cancel puts back what was there
		QFrame* fillPop;
		QFrame* bezelPop;
		xBezelSheet* bezelSheet;	// the pop-up's sliders
		std::string bezelWas;		// conf.vid.bezel, the sheet's values and its tick, as applied
		int bezelWasVal[xBezelSheet::Count];
		bool bezelWasInside;
		bool bezelWasDark;
		int bezelWasBackdrop;
		int bezelWasLight;
		xBezelStore bezelKept;		// each cabinet's settings, as applied
		xSlider* sldFill[5];		// blur, brightness, fade, edge, stretch
		QLabel* fillOff;		// Blur's Off, Stretched Edges' alone
		void fillModeToUi();
		int fillWas[7];			// sideFill, the five, fillBorder, as applied
		void makeFillPopup();
		void makeBezelPopup();
		void bezelList();
		// the Bezel list's last item, Your overlay: no skin's name (a file name has no line break)
		const QString bezelAddItem = QStringLiteral("\n+");
		void bezelToUi();
		bool scaleMoved = false;	// Scale changed on the page since the last s_scale
		QString bezelTip;		// the list's own tip: an old one-pass look puts why it is off in its place
		void bezelEnable();
		void bezelTake();
		void bezelPut();
		void fillToUi();
		void fillSet(int item);		// a Side fill item into conf
		void fillTake();
		void fillPut();
		// the Display look: picked and tuned live, as the side fill is
		xDisplaySheet* dispSheet;
		std::string lookWas[2];		// the shader and its preset, as applied
		xLookStore lookKept;		// ...and the knobs turned
		bool flatWas = true;		// ...and Flat screen
		void makeDisplay();
		void lookToUi();
		void lookTake();
		void lookPut();

		Ui::SetupWin ui;
		Ui::LayEditor layUi;

		xRomsetEditor* rseditor;
		QDialog* advWin;		// the machine-defining settings
		QDialog* romSetWin;		// the slots and where a reset starts
		QDialog* ledWin;		// Appearance's indicators
		QDialog* romWin;		// the set, file by file
		xFileTypesBox* ftbox;
		xRomsetModel* rsmodel;
		xRomset roms;			// the set the page edits, until Apply
		int resTarget;			// where a reset starts, until Apply
		bool memArmed = false;		// a change of Memory is the user's, not the page filling
		QButtonGroup* resGroup;
		QComboBox* cbStart;		// the machine a start takes: Last, Ask, then the machines
		QComboBox* cbFolderWrite;	// Folder as a disk: read only or read and write
		QComboBox* cbFolderTrash;	// ...and where a file deleted there goes
		QGridLayout* gridFolders;
		QGridLayout* gridPause;
		QCheckBox* cbPauseInactive;	// the Pause group
		QCheckBox* cbPauseMenu;
		QCheckBox* cbPauseResume;
		// the Saves page
		QCheckBox* cbSavePerGame;
		QSpinBox* sbQuickKeep;
		QCheckBox* cbSaveEmbed;
		QCheckBox* cbExitSave;
		QSpinBox* sbExitKeep;
		QSpinBox* sbTimedMin;		// 0: off
		QSpinBox* sbTimedKeep;
		QSpinBox* sbCleanDays;		// 0: never
		QCheckBox* cbKeepOne;
		QLineEdit* leSaveDir;
		// Network: the player's name, the machine at a session's end, the user's lobbies, the test
		// delay; hosting: the session's name, relay only, Guests' Pause, a guest lost, without
		// asking, host at start
		QLineEdit* leNetName;
		QComboBox* cbNetEnd;
		QLineEdit* leNetSession;
		QCheckBox* cbNetRelay;
		QComboBox* cbNetGuestPause;
		QComboBox* cbNetLost;
		QComboBox* cbNetLostFor;
		QCheckBox* cbNetMarksShot;
		QCheckBox* cbNetUnasked;
		std::string pagesMac;		// the machine fillPages filled the pages for, and if borrowed
		bool pagesBorrowed = false;
		bool pagesGuest = false;	// filled in a session as its guest, with the host's settings
		bool netUnaskedShown = false;	// as fillNetwork set it, so Apply keeps a change made elsewhere
		QCheckBox* cbNetHostStart;
		class QListWidget* lwNetLobby;
		QComboBox* cbNetDelay;
		int netDelayShown = 0;		// the pick fillNetwork made, so Apply changes only a new one
		QCheckBox* cbSnapEmbed;
		QCheckBox* cbSnapLoad;
		bool snapTouched = false;	// the box clicked: an answer, no more asking
		QGridLayout* gridSaves[4];	// their names lined up with Emulation's

		// the devices' own controls, see makeDevWidgets()
		QCheckBox *cbTapeAuto, *cbTapeRewind, *cbTapeSet, *cbTapeFast, *cbTapeFlash, *cbTapeEdge, *bdtbox, *a80box, *b80box, *c80box, *d80box, *adsbox, *bdsbox, *cdsbox, *ddsbox, *gsrbox, *ratWheel, *cbSwapButtons;
		QComboBox* cbBasicType;		// 48 BASIC typed by keywords or letters
		QToolButton* bootBtn;		// the file menu's color or the boot file
		QColor bootColor;
		QString bootFile;
		void showBoot();
		void pickBoot();
		QComboBox *diskTypeBox, *cbBoot, *cbFlpInterleave, *hiface, *hm_type, *hs_type, *sdrvBox, *cbScanTab, *cbGhost, *cbCpuTurbo, *cbPsgCount, *cbPsgType, *cbPsgFrq;
		xSlider *sldTapeSpeed, *sldSensitivity;
		QLabel *labTapeSpeedVal, *labPsgMhz;
		// the machine's own sound picks: the PSG sheet's Stereo, the Machine page's Board filter
		QComboBox *cbOwnLay = nullptr, *cbOwnBoard = nullptr;
		QLabel* ownLayNote = nullptr;		// under each: what Global setting gives
		xElideLabel* ownBoardNote = nullptr;
		xSndPicks ownPicks();		// the picks as the lists stand
		// the other machines with picks of their own (sndOthersRead), and their spec
		struct xSndOwnRow {QString name; xSndPicks snd; int specLay; int specBoard;};
		QList<xSndOwnRow> sndOthers;
		void sndOthersRead();
		// the Sound page's Stereo and Filters groups (makeSoundGroup)
		QComboBox *cbBoard, *cbPsgLay;
		QCheckBox *chkLowCut, *chkHighCut;	// the Sound page's Filters
		QCheckBox* chkSndOn;	// Emulate sound, over the page's groups
		// Volumes: Master (its box Mute), the devices (SND_CH_*), the drives (box on, list bare or in a case)
		xMixSlider* sldMasterVol;
		QCheckBox* chkMasterOn;
		xMixSlider* sldChVol[SND_CH_COUNT];
		QCheckBox* chkChOn[SND_CH_COUNT];
		QCheckBox* chkDriveOn;
		bool fdaTakenOff = false;	// Fast Disk Access unticked by the question: back if Drive Sound is
		xMixSlider* sldDriveVol;
		void sndClipShow();		// Master's percent red if the output clipped just before
		xSlider* sldSep;
		QLabel* labSep;
		// after each one's list (SND_GRP_*): how many machines override it, hidden with none
		QToolButton* btnOwn[2] = {nullptr, nullptr};
		xIconGroup* grpSnd[2] = {nullptr, nullptr};	// Stereo and Filters: their titles name what the machine shown has
		void sndGroupTitles();
		QStringList sndOwnTips[2];	// each of them and what it has of its own
		void sndResetOwn(int grp);	// the list's value for all machines, asked first
		int psgFrqMul = 1;	// the chip's clock against the AY's the setting holds
		// the machine's devices, on the Machine page
		QComboBox* gsBox;
		QComboBox* saaBox;
		QComboBox* clockBox;		// the Gluk clock (MAC_CLOCK_*), where the board takes one
		QList<QWidget*> clockRow;
		QComboBox* zifiBox;		// what is on the Evo's ZiFi (MAC_ZIFI_*), where the board has it
		QCheckBox* cbZifiLan;		// its sheet's Server on the network: the Next's cbEspLan, the same setting
		QList<QWidget*> zifiRow;
		// the Robik's board: its shadow RAM, BRIGHT and cell edges (rows of its own)
		QComboBox* shadowBox;
		QComboBox* brightBox;
		QComboBox* edgesBox;
		QList<QWidget*> robikRows;
		QComboBox* gsRomBox;
		QComboBox* ngsRomBox;		// the NeoGS flash, in the ROM row while the card is one
		QStackedWidget* gsRomStack;
		QString ngsPick;		// the flash file picked, put on the card by Apply
		QComboBox* dosRomBox;
		QToolButton* dosRomBtn;
		QComboBox* joyBox;
		QComboBox* joy2Box;
		QLabel* joyLabel;
		QLabel* labPsgAuto;
		int boxChip = -1;	// the Fuller Box is picked: the PSG's chip before it
		bool boxOn = false;	// ...and Joystick 1 and 2 before it and as it set them
		int boxJoyWas[2] = {0, 0}, boxJoyPut[2] = {0, 0};
		QList<QWidget*> joy2Row;
		int joyShown[2] = {0, 0};	// the machine's as last seen here: a row still at it was not touched
		QComboBox* mouseBox;
		QLabel* tapeSum;
		QLabel* sdSum;
		QLabel* slotSum;
		QList<QWidget*> sdRow;
		QComboBox* divBox;		// the SD card board (SD_BOARD_*); a divMMC's RAM, jumper below
		int sdBoard();			// what divBox says, of what the machine takes
		QComboBox* divRamBox;
		QCheckBox* divWrBox;
		QComboBox* divFwBox;		// what its EEPROM holds, and what Apply writes there
		QList<QWidget*> divRow;
		QList<QWidget*> diskRow;	// Floppy disk and Hard disk: off while the divMMC is on
		QList<QWidget*> hddRow;
		QList<QWidget*> slotRow;
		QList<QWidget*> kbdRow;
		QComboBox* uartBox[2];		// the Next's UARTs: a serial port of the host each
		QCheckBox* cbEspLan;		// the emulated ESP's server reachable from the network
		QWidget* devArea;		// the device groups of every machine but the Next
		QWidget* nxArea;		// the Next's own: what NextZXOS set, and this computer's for it
		QMap<QString, QLineEdit*> nxText;	// NextZXOS's settings, by the menu's name: a value
		QMap<QString, QCheckBox*> nxFlag;	// and on or off
		xElideLabel* nxSdSum;		// the card's whole path, shortened in the middle
		QLabel* nxCore;			// the core's version, in the heading
		QLabel* nxTapeSum;
		QCheckBox* nxMouseOn;		// the Next's mouse row: this computer's mouse in use, or not
		QList<QWidget*> drvRow[4];
		QComboBox* cbDrvSnd[4];		// what each drive sounds like: DS_KIND_* * 2 + in a case
		QComboBox* drvCountBox;
		// screenshots
		QString shdErrLog;		// the last shader load's errors, as the button beside the list shows them
		void shaderError(const QString& log);
		void shaderErrorLog();
		QComboBox* cbShotSrc;
		QComboBox* cbShotScale;
		QLineEdit* leShotName;
		QLabel* labShotSize;
		// video recording
		QLineEdit *leRecFfmpeg, *leRecDir, *leRecExtra, *leRecVOver, *leRecSOver;
		QComboBox *cbRecSrc, *cbRecScale, *cbRecFps, *cbRecBox, *cbRecCodec, *cbRecPreset, *cbRecAcodec, *cbRecAbr, *cbRecChroma;
		QSpinBox* sbRecCrf;
		QCheckBox *cbRec60, *cbRecPitch, *cbRecStart, *cbRecStop;
		QComboBox *cbRecStartAt, *cbRecStopAt;
		QLineEdit *leRecStartAt, *leRecStopAt;
		QDialog* recHelpWin = NULL;
		QLineEdit* leRecName;
		QTextEdit* teRecCmd;
		QLabel *labRecSrc, *labRecOut, *labRecFfm, *labRecSize, *labRecFmt;
		QToolButton* btnRecGet;
		xElideLabel* labRecName;
		xSideButton* btnRecAdv;
		QWidget* boxRecAdv;
		int machColMin;		// the button columns as the .ui has them, the least they get
		int appColMin;
		void fitWidths();
		QString borderText(int);
		int recBoxKeep = 0;	// the container picked for a codec that has a choice
		bool recFilling = false;	// the controls are being set, not changed
		bool recProbing = false;	// FFmpeg is being asked what it can do
		QString recProbeFor;		// ...and this is the one the field names
		QThread* recProbeThr = NULL;
		std::atomic<bool> recProbeStop{false};

		QDialog* layeditor;
		xKeyEditor* kedit;
		xPalEditor* paleditor;

		xPortWatch* portwid;
		QLabel* padSum[2];
		QCheckBox* cbPadFiles;

		QList<QColor> editpal;
		QMap<QString, QList<QColor> > palPending;	// edited, written on Apply
		void fillPalettes();

		int eidx;

		xLayout nlay;
		void editLayout();

		QFont dbgfnt;
		QString osdFnt;		// as conf.osdFont, till Apply

		int bindidx;
		void buildkeylist();

	signals:
		void closed();
		void s_apply();
		void s_scale();		// another scale picked: the window gets its size, as View > Size gives it
		void s_prf_changed();
		void s_padwin();		// open the gamepads window
		void s_fill();			// a side fill setting moved: the window shows it
		void s_look();			// another Display look, or its knobs as a whole
		void s_lookParam(const QString& name, float value);	// one knob moved
		void s_palette();		// the colors changed: a paused picture is drawn again
	private slots:
		void reject();
		void apply();
		void okay();
		void setmszbox(int);
		void selsspath();
		void chabsz();
		void chaspd();
		void chaflc();
		void chapsg();
		void chasnow();
		void chasndlat();

		void paledit();
		void palchoosecol(QPoint);
		void palstore();
		void palButtons();
		void palRestore();

		void selLogDir();
		void openLogDir();



		void addRom();
		void editRom();
		void delRom();
		void setRom(xRomFile);
		void romPreset();
		void resetMachine();
		void showRomFiles();
		void updateMachineButtons();
		void saveMachine();
		void cfgExport();
		void cfgImport();
		void cfgReset();
		void delMachine();

		void padSummary();
		void joyRows(bool all);
		void boxJoyNote();
		void boxJoyPick();
		void showJoy2Row();



		void edLayout();
		void addNewLayout();
		void delLayout();
		void layEditorChanged();
		void layEditorOK();
		void layNameCheck(QString);

		void selectColor();
		void selectDbgFont();
		void selectOsdFont();
		void showOsdFont();
		void triggerColor();
};
