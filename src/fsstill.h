#pragma once

#include <QImage>
#include <QWidget>

// Windows: a still over the monitor a window is on, while that window goes into fullscreen or
// out of it in several steps. It takes no input and no focus. It has a thread of its own, and
// goes after half a second by itself, whatever the window's thread is busy with.

#ifdef _WIN32
// what the still holds: pic (RGBA8888, the bottom row first) from the monitor's top left corner,
// or the screen as it is if pic is null. Not while one is up
void still_show(QWidget* win, const QImage& pic);
#endif
bool still_up();
// over a window that has gone on top meanwhile
void still_raise();
// taken off once what is under it has been composed
void still_drop();
