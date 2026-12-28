#pragma once

#include <QByteArray>
#include <QImage>
#include <QString>

// The Online Library's pictures. Their bytes come from a server: nothing in them may take
// much memory or time, or reach another file.

bool lib_is_scr(const QString& path);
// a .scr, a PNG or a GIF's first frame; null for anything else
QImage lib_picture(const QString& path, const QByteArray& data);
