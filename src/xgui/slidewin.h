#pragma once

#include <QCheckBox>
#include <QComboBox>
#include <QDialog>
#include <QDoubleSpinBox>
#include <QLabel>
#include <QLineEdit>
#include <QPushButton>
#include <QSpinBox>
#include <QStandardItemModel>
#include <QTimer>
#include <functional>

#include "../xcore/download.h"
#include "../xcore/zxart.h"

class QCompleter;

// File > Slide Show: which of ZXArt's pictures to show and how. The site is asked how many there
// are, and for authors as a name is typed, one request at a time.
class xSlideWin : public QDialog {
	public:
		xSlideWin(QWidget* = NULL);
		void showWindow();
		std::function<void()> start;		// conf.slides says what
	protected:
		void hideEvent(QHideEvent*);
		void moveEvent(QMoveEvent*);
	private:
		QDoubleSpinBox* sbRating;
		QSpinBox* sbFrom;
		QSpinBox* sbTo;
		QLineEdit* edAuthor;
		QCompleter* names;
		QStandardItemModel* found;
		QComboBox* boxOrder;
		QSpinBox* sbSecs;
		QComboBox* boxMusic;
		QCheckBox* chkNames;
		QLabel* labCount;
		QPushButton* btnStart;
		int author = 0;			// picked from the list; 0: anyone, or a name not picked
		xDownload dl;
		bool asking = false;
		bool wantNames = false;
		bool wantCount = false;
		int countFrom = 0;		// an author's: they are counted here, page by page
		int count = 0;
		unsigned turn = 0;		// the fields have changed: an answer to an older one is dropped
		QTimer wait;			// till the typing stops
		void load();
		zxartWant want() const;
		void changed();
		void typed();
		void next();
		void gotNames(const dlStatus& st);
		void gotCount(const dlStatus& st);
		void go();
};

// conf.slides as a request
zxartWant slides_want();
