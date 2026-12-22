#include "xgui.h"
#include "../xcore/xcore.h"
#include <QMessageBox>
#include <QAbstractButton>
#include <QPushButton>
#include <QTextDocument>

void shitHappens(const char* msg) {
	if (!conf.running) return;
	QMessageBox mbx(QMessageBox::Critical,"Shit happens",msg,QMessageBox::Ok);
	mbx.setTextFormat(Qt::PlainText);
	mbx.exec();
}

QMessageBox::StandardButton plainBox(QMessageBox::Icon icon, QWidget* parent, const QString& title, const QString& text,
		QMessageBox::StandardButtons btns, QMessageBox::StandardButton def) {
	QMessageBox box(icon, title, text, btns, parent);
	box.setTextFormat(Qt::PlainText);
	box.setDefaultButton(def);
	return static_cast<QMessageBox::StandardButton>(box.exec());
}

QString plainTip(const QString& text) {
	return Qt::mightBeRichText(text) ? Qt::convertFromPlainText(text) : text;
}

// Yes and No as OK and Cancel look elsewhere
// a style sheet's padding is not in a message box button's width
void boxFitButtons(QMessageBox& box) {
	foreach(QAbstractButton* bt, box.buttons())
		bt->setMinimumWidth(bt->fontMetrics().horizontalAdvance(bt->text()) + 32
			+ (bt->icon().isNull() ? 0 : bt->iconSize().width()));
}

bool areSure(const char* msg, bool rich) {
	QMessageBox mbx(QMessageBox::Question,"Yes? No? What?",msg,QMessageBox::Yes | QMessageBox::No);
	mbx.setTextFormat(rich ? Qt::RichText : Qt::PlainText);
	mbx.button(QMessageBox::Yes)->setIcon(QIcon(":/images/ok-apply.png"));
	mbx.button(QMessageBox::No)->setIcon(QIcon(":/images/cancel.png"));
	boxFitButtons(mbx);
	int res = mbx.exec();
	return (res == QMessageBox::Yes);
}

// Drive Sound switched on with Fast Disk Access on: true to turn Fast Disk Access off
bool fdaTurnOff(QWidget* parent) {
	QMessageBox box(QMessageBox::Warning, "Fast Disk Access is on",
		"Fast Disk Access skips the drive delays,\nso the drives will not sound like real ones.",
		QMessageBox::NoButton, parent);
	QPushButton* off = box.addButton("Turn Off Fast Disk Access", QMessageBox::AcceptRole);
	box.addButton("Ignore", QMessageBox::RejectRole);
	box.setDefaultButton(off);
	boxFitButtons(box);
	box.exec();
	return box.clickedButton() == off;
}

void showInfo(const char* msg) {
	QMessageBox mbx(QMessageBox::Information,"Message",msg,QMessageBox::Ok);
	mbx.setTextFormat(Qt::PlainText);
	mbx.exec();
}
