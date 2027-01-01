#pragma once

#include <QCoreApplication>
#include <QString>

// The AppImage the program runs from, empty: none. It runs from a mount made anew each time,
// so its own path says nothing; the variables may be another AppImage's that started it.
inline QString appimage_path() {
	const QString mount = qEnvironmentVariable("APPDIR");
	const QString image = qEnvironmentVariable("APPIMAGE");
	return (!mount.isEmpty() && QCoreApplication::applicationDirPath().startsWith(mount)) ? image : QString();
}
