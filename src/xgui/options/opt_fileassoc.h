#pragma once

#include <QDialog>
#include <QList>

#include "../../xcore/fileassoc.h"

class QLabel;
class QPushButton;
class QTreeWidget;
class QTreeWidgetItem;

// Options - File types - Open with Xpeccy+ (xcore/fileassoc.h). It has its own OK and Apply:
// what it changes is the system's, not the program's settings.
class xFileAssocWin : public QDialog {
	public:
		xFileAssocWin(QWidget* = nullptr);
		void open() override;
	protected:
		void changeEvent(QEvent*) override;
	private:
		struct Row {
			xFaType type;
			xFaState state;
			bool was;		// ticked when last read
			QTreeWidgetItem* item;
		};
		QList<Row> rows;
		QTreeWidget* tree;
		QLabel* note;
		QPushButton* btnSystem;
		void read(bool ticks);		// ticks: set them too, else only what is changed by now
		bool apply();
};

// at a plain start: our entries name a program that is not there, as after its folder was moved
void fa_ask_gone(QWidget* parent);
