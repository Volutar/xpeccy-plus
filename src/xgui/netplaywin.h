#pragma once

#include <QString>
#include <QStringList>
#include <QWidget>
#include <functional>
#include <string>
#include <utility>
#include <vector>

struct npStatus;

// Netplay's windows (xcore/netplay.h does the work): Host asks how to announce a
// session and starts it; Join lists the sessions on the server, asks the chosen
// one's host and waits for the path, then closes.

void net_host_dialog(QWidget* parent);
// shown, not waited for; a second call brings the same window up
void net_join_window(QWidget* parent);
// the session's status changed: the Join window, if open, follows it
void net_join_update(const npStatus& st);
// who reaches what: the host's to set, a guest's to see; who: the slots and the players' names
void net_players_window(QWidget* parent, std::function<std::vector<std::pair<int, QString>>()> who);
// a host's question about a guest knocking, shown, not waited for: answer gets the pick
// (closing the window refuses)
class QDialog* net_ask_window(QWidget* parent, const QString& name, const QString& app, std::function<void(bool)> answer);

// names and words from the lobby and other players are text, never markup: a tooltip
// of these lines, and a name for a menu (an & is no shortcut)
QString net_tip(const QStringList& lines);
QString net_menu_text(const std::string& text);

// the build's own lobbies, as the Server lists show them; an address cleaned, empty if none
QStringList net_build_servers();
QString net_lobby_url(const QString& text);
