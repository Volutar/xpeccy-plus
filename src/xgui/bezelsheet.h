#pragma once

// The cabinet's settings (conf.vid.bezel*): sliders, ticks and a list, each move written to conf
// at once and told, so the window shows it. Stands in the pop-up of Options' Bezel row
// and in the window the Display menu's Bezel > Settings opens.

#include <QWidget>

class QCheckBox;
class QComboBox;
class QGridLayout;
class QPushButton;
class QToolButton;
class xSlider;

class xBezelSheet : public QWidget {
	Q_OBJECT
	public:
		xBezelSheet(QWidget* parent = nullptr);
		void load();			// the controls to what conf has
		static int* value(int i);	// conf's field of the i-th slider
		enum {Depth = 0, Ring, Glass, Slope, Corner, Reflect, Blur, ZoomX, ZoomY, Count};
	signals:
		void s_change();		// a setting moved: conf has it
		void s_skins();			// the skins there are changed (an overlay removed, renamed)
	private:
		QGridLayout* grid;
		xSlider* sld[Count];
		QCheckBox* inside;
		QCheckBox* dark;
		QComboBox* backdrop;
		QToolButton* light;		// the hexagons' light: its color
		QWidget* overlayRow;		// an overlay's own buttons: Place Screen, Remove
		QPushButton* defaults;		// in the overlay's row while it shows
		void byInside();
		void byBackdrop();
		void pickLight();
		void byKind();
		QWidget* dialogHost();
		bool pickPicture();
};
