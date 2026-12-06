#pragma once

// The cabinet's settings (conf.vid.bezel*): sliders, ticks and a list, each move written to conf
// at once and told, so the window shows it. Stands in the pop-up of Options' Bezel row
// and in the window the Display menu's Bezel > Settings opens.

#include <QWidget>

class QCheckBox;
class QComboBox;
class xSlider;

class xBezelSheet : public QWidget {
	Q_OBJECT
	public:
		xBezelSheet(QWidget* parent = nullptr);
		void load();			// the controls to what conf has
		static int* value(int i);	// conf's field of the i-th slider
		enum {Depth = 0, Ring, Glass, Slope, Corner, Reflect, ZoomX, ZoomY, Count};
	signals:
		void s_change();		// a setting moved: conf has it
	private:
		xSlider* sld[Count];
		QCheckBox* inside;
		QCheckBox* dark;
		QComboBox* backdrop;
		void byInside();
		bool pickPicture();
};
