#pragma once

#include <QApplication>
#include <QEvent>
#include <QColor>
#include <QString>

class xApp : public QApplication {
	Q_OBJECT
	public:
		xApp(int& ac, char** av, int iv):QApplication(ac, av, iv) {}
		QString pendingFile;	// a document macOS sent before the machine was up
		bool holdFiles = false;	// ...or while the start question is up
	public slots:
		void d_frame();
		void d_style();
	signals:
		void s_frame();
	protected:
		bool event(QEvent*);
		bool eventFilter(QObject*, QEvent*);
};

// the window's color in the style that is on (a widget the style has polished says it;
// the platform's own with no style). Not valid before the first d_style()
QColor xapp_window_color();
