#include "pathways.h"
#include "szxmount.h"
#include "../libxpeccy/xlog.h"

#include <QFileInfo>
#include <QMutex>
#include <QSet>

PathWays::PathWays(const QString& picked, const std::function<QStringList()>& known, bool exact)
	: from(picked), user(known ? known : std::function<QStringList()>(szx_net_shares)), asIs(exact) {}

void PathWays::walk() {
	if (walked) return;
	walked = true;
	PathLinks way;			// its own: the bad links in it are those the user went through
	auto enter = [this](const QString& name) {
		const QString share = szx_net_share(name);
		if (!shares.contains(share)) shares.append(share);
		return true;
	};
	while ((path_leads(asIs ? path_exact(from) : from, &last, enter, &way) == PLK_BAD) && path_links_pass(&way));
	for (auto it = way.cbegin(); it != way.cend(); ++it) seen.insert(it.key(), it.value());
}

// the user's shares take the emulation's lock: asked for last, and not at all for plain local names
bool PathWays::enter(const QString& name) {
	const QString share = szx_net_share(name);
	walk();
	if (!asked && !shares.contains(share)) {
		asked = true;
		shares += user();
	}
	if (!shares.contains(share)) return false;
	if (!used.contains(share)) used.append(share);
	return true;
}

int PathWays::leads(const QString& path) {
	QString to;
	return path_leads(asIs ? path_exact(path) : path, &to, [this](const QString& name) {return enter(name);}, &seen);
}

bool PathWays::away(const QString& path) {
	int res = leads(path);
	if ((res == PLK_BAD) && !walked) {
		walk();
		res = leads(path);
	}
	return res != PLK_HERE;
}

bool PathWays::leftOut(const QString& path) {
	static QMutex mtx;
	static QSet<QString> told;
	if (!away(path)) return false;
	QMutexLocker lk(&mtx);
	if (told.contains(path)) return true;
	told.insert(path);
	xlog(XLG_FILE, XLL_INFO, "%s leads to another computer or cannot be read as a link, left out", path.toLocal8Bit().constData());
	return true;
}

QString PathWays::where() {
	walk();
	return last;
}

bool path_left_out(const QString& picked, const QString& path) {
	return PathWays(picked).leftOut(path);
}

QString path_offer(const QString& path) {
	const QFileInfo inf(path);
	return path_left_out(inf.absolutePath(), inf.absoluteFilePath()) ? inf.absolutePath() + "/" : path;
}
