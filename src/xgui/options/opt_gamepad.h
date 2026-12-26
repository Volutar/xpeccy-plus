#pragma once

#include <functional>
#include <QAbstractTableModel>
#include <QButtonGroup>
#include <QCheckBox>
#include <QComboBox>
#include <QDialog>
#include <QLabel>
#include <QMenu>
#include <QPushButton>
#include <QRadioButton>
#include <QSlider>
#include <QTableView>

#include "../../xcore/gamepad.h"

// A player's table: what the Spectrum gets, what presses it, turbo. The rows
// a joystick does not have are left out.
class xPadTableModel : public QAbstractTableModel {
	public:
		xPadTableModel(xGamepad*, QObject* = nullptr);
		void update();
		int padRow(int) const;		// the player's row a table row shows, -1 for none
		int rowCount(const QModelIndex& = QModelIndex()) const;
		int columnCount(const QModelIndex& = QModelIndex()) const;
		QVariant data(const QModelIndex&, int) const;
		QVariant headerData(int, Qt::Orientation, int) const;
	private:
		xGamepad* gpad;
		QList<int> shown;
};

// the inputs of a row, and where a key pressed to add one goes
class xInputBox : public QLabel {
	public:
		xInputBox(QWidget* = nullptr);
		std::function<void(int)> onKey;		// XKEY_*
		bool bindsKeys = false;		// a keyboard player's row: Tab is bound, not a focus move
	protected:
		bool focusNextPrevChild(bool) override;
		void keyPressEvent(QKeyEvent*);
		void mousePressEvent(QMouseEvent*);
};

// One row: what it presses on the left, what presses it on the right.
class xPadRowEdit : public QDialog {
	public:
		xPadRowEdit(QWidget* = nullptr);
		bool edit(xGamepad*, int);		// -1 for a new extra row; true if it was changed
	protected:
		bool eventFilter(QObject*, QEvent*);
	private:
		xGamepad* gpad;
		int idx;
		xPadRow cur;
		bool fresh;				// the next input caught replaces the list
		QLabel* labFixed;			// a joystick row's target, from the joystick
		QWidget* tgtBox;
		QRadioButton* rbVjoy;
		QRadioButton* rbKey;
		QRadioButton* rbJoy;
		QRadioButton* rbMouse;
		QRadioButton* rbCut;
		QRadioButton* rbKept;
		QComboBox* cbKey;
		QComboBox* cbMod;			// Caps or Symbol Shift held with the key
		QLabel* labMod;
		QPushButton* btnPress;
		QComboBox* cbVjoy;			// the player's joystick, whichever it is
		QComboBox* cbJoy;
		QComboBox* cbMouse;
		QComboBox* cbCut;
		QLabel* labKept;
		QList<xJoyMapEntry> kept;		// a target the editor has no control for, as it was
		xInputBox* inBox;
		QPushButton* btnPick;			// "Add from list"
		QMenu* pickMenu;			// every input, by name
		QList<xJoyMapEntry> choices;		// what its menu offers
		QPushButton* btnDefault;
		QLabel* labHint;
		QCheckBox* chkTurbo;
		QList<xJoyMapEntry>& inputs();
		bool& defFlag();
		void addInput(const xJoyMapEntry&);
		void showInputs();
		bool takeTarget();
		void syncTarget();
		void fillJoy(int dir);
};

// One player: which device, which joystick, and the table.
class xGamepadWidget : public QWidget {
	public:
		xGamepadWidget(xGamepad*, QWidget* = nullptr);
		void refresh();
		void updateList();
		bool keyTry(int, bool show);	// a key pressed in the window: bound here? shown on the try line
		int nameWidth();			// the name column, as wide as its longest
		void setNameWidth(int);
		std::function<void()> changed;		// the player's input now does something else
		std::function<bool()> edited;		// ...and it was the table: what a .pad keeps; false: taken back
		std::function<void(const char*, const QString&)> said;	// a "player"'s device, a "joystick" or "gamepad" (bindings) picked, by name
		// shared with the main window's Gamepads menu
		static void presetItems(QMenu*, xGamepad*, const QStringList&, std::function<void(const QString&)>);	// checked on the one in use
		static bool askReset();
	private:
		xGamepad* gpad;
		xPadTableModel* model;
		QComboBox* cbDevice;
		QComboBox* cbLayout;			// on the Next: which pad it is
		QLabel* labTry;
		QLabel* labGame;			// player 1 on a game's .pad
		QPushButton* btnRevert;			// ...and the way off it
		QPushButton* btnReset;
		QPushButton* btnLoad;
		QButtonGroup* grpScheme;
		QComboBox* cbQaop;
		QTableView* table;
		QSlider* sldTurbo;
		QLabel* labTurbo;
		QLabel* labDeadName;
		QSlider* sldDead;
		QLabel* labDead;
		xPadRowEdit* editor;
		void setDevFromCombo();
		void schemeFromControls();
		void inputChanged(int, int, int);
		void tryShow(const xJoyMapEntry&);
		void editRow(int);
		void delRow(int);
		void toggleTurbo(int);
		void rowMenu(const QPoint&);
		void saveAs();
		void loadMenu();
		void browse();
		void load(const QString&);
		void reset();
		void revert();
		bool tableChanged();		// false: the change was taken back
		void tell();
};
