#pragma once

#include <QBuffer>
#include <QByteArray>
#include <QFile>
#include <QImage>
#include <QString>

#include "../libxpeccy/filetypes/filetypes.h"

// A file of the user's from the program's side, whole or not at all (libxpeccy/fileout.h).
// Not through QFile: its write() says yes to what is only in its buffer, and QSaveFile's
// commit() puts a cut file in place when that buffer could not go out.
inline bool file_put(const QString& path, const QByteArray& data, int flags = 0) {
#ifdef _WIN32
	return fout_put(path.toUtf8().constData(), data.constData(), data.size(), flags | FOUT_UTF8) == ERR_OK;
#else
	return fout_put(QFile::encodeName(path).constData(), data.constData(), data.size(), flags) == ERR_OK;
#endif
}

// a picture: QImage::save() says yes to a cut file too
inline bool file_put_image(const QString& path, const QImage& img, const char* format) {
	QByteArray data;
	QBuffer buf(&data);
	return buf.open(QIODevice::WriteOnly) && img.save(&buf, format) && file_put(path, data);
}
