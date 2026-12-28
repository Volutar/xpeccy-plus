#pragma once

#include <QString>
#include <QStringList>
#include <QWidget>
#include <functional>
#include <string>
#include <utility>
#include <vector>

#include "../xcore/npwire.h"

struct npStatus;

// Netplay's windows (xcore/netplay.h does the work): Host asks how to announce a
// session and starts it; Join lists the sessions on the server, asks the chosen
// one's host and waits for the path, then closes.

#define NET_FIELD_W	260		// the Host window's fields: a lobby's address fits
#define NET_NAME_MAX	24		// a player's name, at most
#define NET_SESSION_MAX	40		// a session's
#define NET_TEST_DELAYS	{0, 20, 50, 100, 150, 200}	// Test Delay's picks, ms

void net_host_dialog(QWidget* parent);
// shown, not waited for; a second call brings the same window up
void net_join_window(QWidget* parent);
// the session's status changed: the Join window, if open, follows it
void net_join_update(const npStatus& st);
// a participant's Xpeccy+: XVERSION, its commit and core hash (buildinfo.h); empty: not known
struct netBuild {
	std::string version, commit, core;
	bool operator==(const netBuild& o) const {return (version == o.version) && (commit == o.commit) && (core == o.core);}
};

// who reaches what: the host's to set, a guest's to see; who: the slots and the players' names
// one in the session, as the Players window lists it
struct netPlayer {
	int peer = -1;		// the host's link to it; -1 the host itself, or not known (a guest's list)
	int id = -1;		// its marks' owner: the host 0, a guest its link id on the host; -1 not known
	int slot = -1;		// -1 none
	int role = 0;		// NPRO_*
	int color = 0;		// net_color()'s
	QString name;
	bool me = false;
	int ping = -1;		// ms over this side's link to it, -1 none (itself, a guest's other guests)
	int loss = -1;		// % of the link's pings lost lately, -1 not known
	netBuild build;
};
// a player drawing for a while: a navigator that keeps its slot
inline bool net_drawing(const netPlayer& p) {return (p.role == NPRO_NAV) && (p.slot >= 0);}
// the host: asks, then kicks a guest from the game (np_drop); true if it did
bool net_kick(QWidget* parent, int peer, const QString& name);
// role: the host's, to give a participant another (NPRO_*); color: to give one another colour
void net_players_window(QWidget* parent, std::function<std::vector<netPlayer>()> who, std::function<void(int peer, int role)> role,
	std::function<void(int id, int color)> color);
// a participant's colour, for its pointer and marks: one of NET_COLORS
#define NET_COLORS 8
QColor net_color(int i);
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
void net_keep_server(const QString& url);	// the lobby used last
// the next join's role, the guest's pick (NPRO_*): the HELLO says it
extern int net_join_role;
// this program, as a lobby lists it: the tag netplay compares, then the version
std::string net_app();
// a lobby's program text against this build: it plays here, of another core it plays with a
// warning, or not at all; words: its version, or why
enum {NET_APP_NO = 0, NET_APP_OTHER, NET_APP_SAME};
int net_app_compatible(const std::string& app, QString* words);
// --role's, for the host too: its own role from each session's start (NPRO_*), -1 a player
extern int net_host_role;
// with no window: host a session as the Host window last set it (--host, Host at start);
// password empty: none
void net_host_now(const QString& password);
// with no window (--join): the session of that name on the lobbies kept, any if empty,
// joined once it is listed; say tells how it goes
void net_join_now(const QString& session, const QString& password, std::function<void(const QString&)> say);
// Guests' Pause (NPGP_*): its name, and a list of the three set to conf's
QString net_guest_pause_name(int rule);
class QComboBox;
QComboBox* net_guest_pause_box();
// the player's name, made at random and kept if there is none: not to be asked at a mere start
std::string net_name();
class QLineEdit;
// a field for it, empty
QLineEdit* net_name_edit();
// what the field has goes into the config; an empty one gets a new name and shows it
void net_name_keep(QLineEdit* name);
// this side's row of a list of players, null if not in it
const netPlayer* net_me(const std::vector<netPlayer>& list);
