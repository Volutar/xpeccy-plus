#pragma once

#include <QTableView>
#include <QDockWidget>
#include <QResizeEvent>
#include <QHeaderView>

#include "../classes.h"

class xDumpText;

class xDiskDumpModel : public xTableModel {
	public:
		xDiskDumpModel(QObject* = NULL);
		QVariant data(const QModelIndex&, int) const;
		void setDrive(int);
		void setTrack(int);
		void recount();			// rows from the track length and rowBytes
		int rowBytes;			// bytes on one line, a multiple of DUMP_GROUP
		int codePage;			// XCP_*: the text column's
		bool hasDisk() const;		// the drive shown holds a disk
		int rowLen(int row) const;	// the bytes of the track on a row
	private:
		int drv;
		int trk;
};

class xDiskDump : public QTableView {
	Q_OBJECT
	public:
		xDiskDump(QWidget* = NULL);
		void update();
		void setRowBytes(int);		// 0 = fit as many groups as there is room for
		void setCodePage(int);		// XCP_*: the text column's
	public slots:
		void setTrack(int);
		void setDrive(int);
		void toTarget();
	private:
		int drv;
		int rowBytes;			// what setRowBytes was given
		void layoutColumns();
		xDiskDumpModel* mod;
		xDumpText* text;
		QModelIndex byteAt(const QPoint&);
		void mousePressEvent(QMouseEvent*) override;
		void mouseMoveEvent(QMouseEvent*) override;
		void resizeEvent(QResizeEvent*);
		void paintEvent(QPaintEvent*);
};

#include "ui_form_fdddump.h"

class xDiskDumpWidget : public xDockWidget {
	Q_OBJECT
	public:
		xDiskDumpWidget(QString, QString, QWidget* = nullptr);
	public slots:
		void draw();
		void setDrive(int);
	private:
		Ui::FDDDump ui;
	private slots:
		void toTarget();
		void bytes_changed();
		void cp_changed();
};
