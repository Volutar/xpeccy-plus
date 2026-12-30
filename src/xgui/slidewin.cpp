#include "slidewin.h"

#include <QAbstractItemView>
#include <QCompleter>
#include <QDate>
#include <QGridLayout>
#include <QHBoxLayout>
#include <QLocale>
#include <QRegularExpression>
#include <QVBoxLayout>

#include "xgui.h"
#include "../xcore/xcore.h"

#define SLIDE_OLDEST	1982		// the year before it means any
#define SLIDE_COUNTED	10		// pages of an author's pictures looked through for their number

zxartWant slides_want() {
	zxartWant res;
	res.rating = conf.slides.rating;
	res.from = conf.slides.from;
	res.to = conf.slides.to;
	res.order = conf.slides.order;
	res.author = conf.slides.author;
	return res;
}

static QString slide_num(int num) {
	return QLocale(QLocale::English).toString(num);
}

// A year, or "Any": the least value, and what an empty field and a year too early mean
class xYearBox : public QSpinBox {
	public:
		xYearBox() {
			setRange(SLIDE_OLDEST - 1, QDate::currentDate().year());
			setSpecialValueText("Any");
		}
	protected:
		// any part of the word may be left while a year is typed, and a digit takes its place
		QValidator::State validate(QString& text, int& pos) const override {
			static const QRegularExpression digit("[0-9]"), rest("[^0-9]");
			if (text.contains(digit) && text.contains(rest)) {
				text.remove(rest);
				pos = text.size();
			}
			if ((text != specialValueText()) && specialValueText().startsWith(text)) return QValidator::Intermediate;
			return QSpinBox::validate(text, pos);
		}
		void fixup(QString& text) const override {
			if (text.toInt() < minimum()) text = QString::number(minimum());
		}
};

xSlideWin::xSlideWin(QWidget* p) : QDialog(p) {
	setWindowTitle("Slide Show");
	setObjectName("slideWin");
	setWindowIcon(QIcon(":/images/grp-picture.png"));

	sbRating = new QDoubleSpinBox;
	sbRating->setObjectName("slideRating");
	sbRating->setRange(1, 5);
	sbRating->setDecimals(1);
	sbRating->setSingleStep(0.1);
	sbRating->setLocale(QLocale::c());
	auto year = [](const char* name) {
		QSpinBox* box = new xYearBox;
		box->setObjectName(name);
		return box;
	};
	sbFrom = year("slideFrom");
	sbTo = year("slideTo");
	edAuthor = new QLineEdit;
	edAuthor->setObjectName("slideAuthor");
	edAuthor->setPlaceholderText("Anyone");
	edAuthor->setClearButtonEnabled(true);
	edAuthor->setMaxLength(60);
	boxOrder = new QComboBox;
	boxOrder->setObjectName("slideOrder");
	boxOrder->addItems({"Random", "Best first", "By year"});	// ZXPO_*
	sbSecs = new QSpinBox;
	sbSecs->setObjectName("slideSecs");
	sbSecs->setRange(SLIDE_SECS_MIN, SLIDE_SECS_MAX);
	sbSecs->setSuffix(" s");
	boxMusic = new QComboBox;
	boxMusic->setObjectName("slideMusic");
	boxMusic->addItems({"Off", "Best", "Demoscene", "From games", "AY", "Beeper", "Exotic"});	// ZXMUS_*
	boxMusic->setToolTip("Plays random tunes of ZXArt, one after another. They are downloaded as they play, up to 100 MB an hour.");
	chkNames = new QCheckBox("Show names");
	chkNames->setObjectName("slideNames");
	chkNames->setToolTip("Shows the name, author and year of each picture and tune.");
	labCount = new QLabel;
	labCount->setObjectName("slideCount");
	btnStart = new QPushButton(QIcon(":/images/play-green.png"), "Start");
	btnStart->setObjectName("slideStart");
	btnStart->setDefault(true);
	QPushButton* btnClose = new QPushButton(QIcon(":/images/cancel.png"), "Close");
	btnClose->setAutoDefault(false);

	found = new QStandardItemModel(this);
	names = new QCompleter(found, this);
	names->setCompletionMode(QCompleter::UnfilteredPopupCompletion);	// the site has looked already
	names->popup()->setObjectName("slideFound");
	edAuthor->setCompleter(names);
	connect(names, static_cast<void(QCompleter::*)(const QModelIndex&)>(&QCompleter::activated), this, [this](const QModelIndex& idx) {
		author = idx.data(Qt::UserRole).toInt();
		wantNames = false;
		changed();
	});

	QHBoxLayout* years = new QHBoxLayout;
	years->addWidget(sbFrom, 1);
	years->addWidget(new QLabel("to"));
	years->addWidget(sbTo, 1);
	QGridLayout* grid = new QGridLayout;
	int row = 0;
	auto add = [grid, &row](const char* text) {grid->addWidget(new QLabel(text), row++, 0);};
	grid->addWidget(sbRating, row, 1);
	add("Rating from");
	grid->addLayout(years, row, 1);
	add("Years from");
	grid->addWidget(edAuthor, row, 1);
	add("Author");
	grid->addWidget(boxOrder, row, 1);
	add("Order");
	grid->addWidget(sbSecs, row, 1);
	add("Each for");
	grid->addWidget(boxMusic, row, 1);
	add("Music");
	grid->addWidget(chkNames, row, 1);
	grid->setColumnStretch(1, 1);
	QHBoxLayout* bottom = new QHBoxLayout;
	bottom->addWidget(labCount, 1);
	bottom->addWidget(btnStart);
	bottom->addWidget(btnClose);
	QVBoxLayout* lay = new QVBoxLayout(this);
	lay->addLayout(grid);
	lay->addSpacing(6);
	lay->addLayout(bottom);
	lay->setSizeConstraint(QLayout::SetFixedSize);
	edAuthor->setMinimumWidth(edAuthor->fontMetrics().horizontalAdvance('0') * 32);
	labCount->setMinimumWidth(labCount->fontMetrics().horizontalAdvance("Pick an author from the list"));

	wait.setSingleShot(true);
	wait.setInterval(500);
	connect(&wait, &QTimer::timeout, this, &xSlideWin::next);
	connect(sbRating, static_cast<void(QDoubleSpinBox::*)(double)>(&QDoubleSpinBox::valueChanged), this, &xSlideWin::changed);
	connect(sbFrom, static_cast<void(QSpinBox::*)(int)>(&QSpinBox::valueChanged), this, &xSlideWin::changed);
	connect(sbTo, static_cast<void(QSpinBox::*)(int)>(&QSpinBox::valueChanged), this, &xSlideWin::changed);
	// one end takes the other with it
	connect(sbFrom, static_cast<void(QSpinBox::*)(int)>(&QSpinBox::valueChanged), this, [this](int year) {
		if ((sbTo->value() >= SLIDE_OLDEST) && (sbTo->value() < year)) sbTo->setValue(year);
	});
	connect(sbTo, static_cast<void(QSpinBox::*)(int)>(&QSpinBox::valueChanged), this, [this](int year) {
		if ((year >= SLIDE_OLDEST) && (sbFrom->value() > year)) sbFrom->setValue(year);
	});
	connect(edAuthor, &QLineEdit::textEdited, this, &xSlideWin::typed);
	connect(edAuthor, &QLineEdit::textChanged, this, [this](const QString& text) {
		if (text.isEmpty() && author) typed();		// by its clear button
	});
	connect(btnStart, &QPushButton::clicked, this, &xSlideWin::go);
	connect(btnClose, &QPushButton::clicked, this, &QDialog::close);
}

void xSlideWin::load() {
	const QSignalBlocker b1(sbRating), b2(sbFrom), b3(sbTo);
	sbRating->setValue(conf.slides.rating);
	sbFrom->setValue(conf.slides.from);		// 0 is any: the least there is
	sbTo->setValue(conf.slides.to);
	author = conf.slides.author;
	edAuthor->setText(author ? QString::fromStdString(conf.slides.authorName) : QString());
	boxOrder->setCurrentIndex(conf.slides.order);
	sbSecs->setValue(conf.slides.secs);
	boxMusic->setCurrentIndex(conf.slides.music);
	chkNames->setChecked(conf.slides.names);
}

zxartWant xSlideWin::want() const {
	zxartWant res;
	res.rating = qRound(sbRating->value() * 10) / 10.0;
	res.from = (sbFrom->value() < SLIDE_OLDEST) ? 0 : sbFrom->value();
	res.to = (sbTo->value() < SLIDE_OLDEST) ? 0 : sbTo->value();
	res.author = author;
	return res;
}

void xSlideWin::showWindow() {
	load();
	place_window(this, QRect(conf.slides.pos, size()), PW_CLIENT | PW_KEEPSIZE | ((conf.slides.pos == QPoint(-1, -1)) ? PW_NOPLACE : 0));
	show();
	raise();
	activateWindow();
	btnStart->setFocus();
	changed();
	wait.stop();
	next();
}

void xSlideWin::hideEvent(QHideEvent* ev) {
	QDialog::hideEvent(ev);
	if (ev->spontaneous()) return;		// minimized
	wait.stop();
	wantNames = wantCount = false;
	if (asking) dl.cancel();
}

void xSlideWin::moveEvent(QMoveEvent* ev) {
	QDialog::moveEvent(ev);
	if (isVisible()) conf.slides.pos = geometry().topLeft();
}

// ------------------------------------------------------------------ what the site is asked

void xSlideWin::changed() {
	turn++;
	countFrom = count = 0;
	const bool unknown = !author && !edAuthor->text().trimmed().isEmpty();
	const bool empty = sbTo->value() >= SLIDE_OLDEST && (sbTo->value() < sbFrom->value());
	wantCount = !unknown && !empty;
	labCount->setText(unknown ? "Pick an author from the list" : empty ? "No such years" : QString());
	btnStart->setEnabled(wantCount);
	wait.start();
}

void xSlideWin::typed() {
	author = 0;
	found->clear();
	wantNames = edAuthor->text().trimmed().size() > 1;
	changed();
}

void xSlideWin::next() {
	if (asking || wait.isActive() || !isVisible()) return;	// each end comes back here
	if (wantNames) {
		wantNames = false;
		asking = true;
		const QString name = edAuthor->text().trimmed();
		dl.header = ZXART_ENGLISH;
		dl.toMemory(QString::fromStdString(zxart_authors_url(name.toStdString())), 15, ZXART_REL_MAX);
		dl_follow(this, &dl, NULL, NULL, [this, name](const dlStatus& st) {
			asking = false;
			if (name == edAuthor->text().trimmed()) gotNames(st);
			next();
		});
	} else if (wantCount) {
		wantCount = false;
		asking = true;
		const zxartWant now = want();
		const unsigned mine = turn;
		dl.header = ZXART_PACKED;
		// an author's are counted here, of others the site says the number
		dl.toMemory(QString::fromStdString(zxart_pics_url(now, countFrom, now.author ? ZXART_PICS : 1)), 15, ZXART_REL_MAX);
		dl_follow(this, &dl, NULL, NULL, [this, mine](const dlStatus& st) {
			asking = false;
			if (mine == turn) gotCount(st);
			next();
		});
	}
}

void xSlideWin::gotNames(const dlStatus& st) {
	if ((st.state == DL_CANCEL) || author) return;
	std::vector<zxartAuthor> list;
	std::string err = st.error.toStdString();
	if ((st.state != DL_DONE) || !zxart_authors(dl.data().toStdString(), &list, &err)) {
		labCount->setText(QString::fromStdString(err));
		return;
	}
	found->clear();
	for (const zxartAuthor& one : list) {
		QStandardItem* item = new QStandardItem(QString::fromStdString(one.name));
		item->setData(one.id, Qt::UserRole);
		item->setEditable(false);
		found->appendRow(item);
	}
	if (list.empty()) labCount->setText("No such author");
	else if (edAuthor->hasFocus()) names->complete();
}

void xSlideWin::gotCount(const dlStatus& st) {
	if (st.state == DL_CANCEL) return;
	std::vector<zxartPic> pics;
	QByteArray data = dl.take();
	QString why = st.error;
	const bool ok = (st.state == DL_DONE) && zxart_unpack(&data, &why);
	std::string err = why.toStdString();
	int rows = 0;
	const int total = ok ? zxart_pics(data.toStdString(), &pics, &rows, &err) : -1;
	if (total < 0) {
		labCount->setText(QString::fromStdString(err));	// those kept can be shown still
		return;
	}
	if (author) {
		const zxartWant now = want();
		for (const zxartPic& pic : pics) count += now.fits(pic);
		countFrom += ZXART_PICS;
		if (rows && (countFrom < total) && (countFrom < SLIDE_COUNTED * ZXART_PICS)) {
			wantCount = true;
			return;
		}
	} else {
		count = total;
	}
	labCount->setText((count == 1) ? QString("1 picture") : QString("%0 pictures").arg(count ? slide_num(count) : "No"));
	btnStart->setEnabled(count > 0);
}

void xSlideWin::go() {
	sbFrom->interpretText();	// a year being typed: a click on Start leaves it in the field on macOS
	sbTo->interpretText();
	const zxartWant now = want();
	conf.slides.rating = now.rating;
	conf.slides.from = now.from;
	conf.slides.to = now.to;
	conf.slides.author = author;
	conf.slides.authorName = author ? edAuthor->text().trimmed().toStdString() : std::string();
	conf.slides.order = boxOrder->currentIndex();
	conf.slides.secs = sbSecs->value();
	conf.slides.music = boxMusic->currentIndex();
	conf.slides.names = chkNames->isChecked() ? 1 : 0;
	hide();
	start();
}
