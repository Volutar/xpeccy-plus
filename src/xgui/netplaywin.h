#pragma once

#include <QString>
#include <QWidget>

// Netplay's windows (xcore/netplay.h does the work): Host asks how to announce a
// session and starts it; Join lists the sessions on the server, asks the chosen
// one's host and waits for the path, then closes.

// the lobby: the one set in the config, else the build's own
QString net_server();
// true when a session was started
bool net_host_dialog(QWidget* parent);
// shown, not waited for; a second call brings the same window up
void net_join_window(QWidget* parent);
