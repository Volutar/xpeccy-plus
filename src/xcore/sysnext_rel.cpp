#include "sysnext.h"

#include <QDir>
#include <QFileInfo>
#include <QHash>
#include <QJsonArray>
#include <QJsonDocument>
#include <QJsonObject>
#include <QRegularExpression>

#include <algorithm>
#include <string.h>

// The System/Next releases known here, their archives by name and which one to take. Qt Core
// only, no settings: tests/sysnext builds it on its own.

#define SN_REPO		"https://gitlab.com/thesmog358/tbblue"
#define SN_PROJECT	"thesmog358%2Ftbblue"
#define SN_TAGPFX	"system/next_"
#define SN_DISTRO	"https://www.specnext.com/distro/"

// A release is checked by the tree it unpacks to, which stays the same whatever packed it;
// GitLab builds its archives on request, so the archive's own checksum is only the quick way
// to the same answer. kind: "" for GitLab's archive of the tag, else SpecNext's own, which
// has one of each. The first of a release is the one downloaded.
struct snPin {
	const char* release;
	const char* kind;
	const char* archiveSha;
	const char* treeSha;
	qint64 bytes;
};

static const snPin snPins[] = {
	{"26.11a", "complete", "9d9289c851b9e1e572b3b78213b867143506f3c053666da69b5df2c4b063e4df",
		"6fe03470503ee8fc01b4dcb4e0391e11127a9570191087cd155f521add18bee6", 77727047},
	{"26.11a", "nosrc", "067f6fcfecf9256e93b7530534f799e3427afcb595986c1e27a7b6e073f5adcb",
		"8c9be03316c6c6999862b98e789638b642d489d594b3b1b5974706ccb0cff2c0", 76016870},
	{"26.11a", "lite", "807a0fc1fc4facf2c507aa6f67ab11a6865641ad0d9694c989c6e6298f28c605",
		"066762b12c05c0b353e6b75189dd6ed7e48047a3a3bdbd1bbca24626c8512e14", 57057004},
	{"24.11", "", "10b7e2c79544f5d5ae5c6e562139e6b8c33b03a0c204ac35d45e00c699eb4e66",
		"968ace3457111d7d9523365dafad1e15a9452a30dfa2328f075e18267bbead6d", 53574377},
};

static const snPin* sn_pin(const QString& release, const QString& kind) {
	for (const snPin& pin : snPins)
		if ((release == pin.release) && (kind == pin.kind)) return &pin;
	return nullptr;
}

QString sn_tags_url() {
	return "https://gitlab.com/api/v4/projects/" SN_PROJECT "/repository/tags?per_page=100&search=%5E"
		+ QString(SN_TAGPFX).replace("/", "%2F");
}

// 26.2 < 26.11 < 26.11a < 26.12
static bool sn_newer(const QString& a, const QString& b) {
	const QStringList pa = a.split('.');
	const QStringList pb = b.split('.');
	auto digits = [](const QString& s) {
		int n = 0;
		while ((n < s.size()) && (s[n] >= '0') && (s[n] <= '9')) n++;
		return n;
	};
	for (int i = 0; i < qMax(pa.size(), pb.size()); i++) {
		const QString sa = pa.value(i), sb = pb.value(i);
		const int na = digits(sa), nb = digits(sb);
		const int va = sa.left(na).toInt(), vb = sb.left(nb).toInt();
		if (va != vb) return va > vb;
		const QString la = sa.mid(na), lb = sb.mid(nb);
		if (la != lb) return la > lb;
	}
	return a > b;
}

static void sn_sort(QList<snRelease>* list) {
	std::sort(list->begin(), list->end(), [](const snRelease& a, const snRelease& b) {
		return sn_newer(a.release, b.release);
	});
}

static snRelease* sn_find(QList<snRelease>* list, const QString& release) {
	for (snRelease& rel : *list)
		if (rel.release == release) return &rel;
	return nullptr;
}

// a release as its site has it, with the checksums if they are known
static snRelease sn_make(const QString& release, const QString& kind) {
	snRelease rel;
	rel.release = release;
	if (kind.isEmpty()) {
		const QString tag = SN_TAGPFX + release;
		rel.site = "gitlab.com";
		rel.page = SN_REPO;
		rel.file = "tbblue-" + QString(tag).replace('/', '-') + ".tar.gz";
		rel.url = SN_REPO "/-/archive/" + tag + "/" + rel.file;
	} else {
		rel.site = "specnext.com";
		rel.page = "https://www.specnext.com/latestdistro/";
		rel.file = "sn-" + kind + "-" + release + ".zip";
		rel.url = SN_DISTRO + release + "/" + rel.file;
	}
	if (const snPin* pin = sn_pin(release, kind)) {
		rel.archiveSha = pin->archiveSha;
		rel.treeSha = pin->treeSha;
		rel.bytes = pin->bytes;
	}
	return rel;
}

QList<snRelease> sn_releases_in(const QString& cache, const QString& beside) {
	QList<snRelease> list;
	for (const snPin& pin : snPins)
		if (!sn_find(&list, pin.release)) list.append(sn_make(pin.release, pin.kind));
	// the archives here by the names their sites give them. Of one release the one beside the
	// program wins, then GitLab's .tar.gz, whose own checksum may be known, and the fuller of SpecNext's
	static const QRegularExpression rxLab("^tbblue-system-next_([0-9][0-9A-Za-z.]*)\\.(tar\\.gz|zip)$");
	static const QRegularExpression rxNext("^sn-(complete|nosrc|lite)-([0-9][0-9A-Za-z.]*)\\.zip$");
	static const QStringList kinds = {"complete", "nosrc", "lite"};
	QHash<QString, int> best;
	for (const QString& dir : {beside, cache}) {
		const bool cached = (dir == cache);
		foreach(QFileInfo inf, QDir(dir).entryInfoList(QStringList() << "tbblue-system-next_*" << "sn-*.zip", QDir::Files, QDir::Name)) {
			const QRegularExpressionMatch lab = rxLab.match(inf.fileName());
			const QRegularExpressionMatch next = rxNext.match(inf.fileName());
			if (!lab.hasMatch() && !next.hasMatch()) continue;
			const QString release = lab.hasMatch() ? lab.captured(1) : next.captured(2);
			const QString kind = lab.hasMatch() ? QString() : next.captured(1);
			const bool zipLab = lab.hasMatch() && (lab.captured(2) == "zip");
			const int rank = (cached ? 10 : 0) + (lab.hasMatch() ? (zipLab ? 1 : 0) : kinds.indexOf(kind));
			snRelease rel = sn_make(release, kind);
			snRelease* had = sn_find(&list, release);
			// the other site's archive of a release known here: not the same files, and nothing to check them by
			if (had && had->checked() && !rel.checked()) continue;
			if (best.contains(release) && (best[release] <= rank)) continue;
			best[release] = rank;
			if (zipLab) rel.archiveSha.clear();
			rel.local = inf.absoluteFilePath();
			rel.cached = cached;
			if (had) *had = rel;
			else list.append(rel);
		}
	}
	sn_sort(&list);
	return list;
}

void sn_add_tags(QList<snRelease>* list, const QByteArray& json) {
	QJsonDocument doc = QJsonDocument::fromJson(json);
	if (!doc.isArray()) return;
	foreach(QJsonValue val, doc.array()) {
		QString tag = val.toObject().value("name").toString();
		if (!tag.startsWith(SN_TAGPFX)) continue;
		QString release = tag.mid(strlen(SN_TAGPFX));
		if (release.isEmpty() || sn_find(list, release)) continue;
		list->append(sn_make(release, QString()));
	}
	sn_sort(list);
}

void sn_add_unpacked(QList<snRelease>* list, const QString& release, const QString& dir) {
	if (snRelease* had = sn_find(list, release)) {
		had->unpacked = dir;
		return;
	}
	snRelease rel;
	rel.release = release;
	rel.unpacked = dir;
	list->append(rel);
	sn_sort(list);
}

int sn_pick(const QList<snRelease>& list, const QString& own, bool here) {
	int res = -1;
	int most = 0;
	for (int i = 0; i < list.size(); i++) {
		const snRelease& rel = list[i];
		if (here && rel.local.isEmpty() && rel.unpacked.isEmpty()) continue;
		const bool mine = (rel.release == own);
		const bool beside = !rel.local.isEmpty() && !rel.cached;
		int rank = 1;
		if (here || rel.checked()) rank = 2;
		if (mine) rank = 3;
		if (beside) rank = 4;
		if (beside && mine) rank = 5;
		if (rank <= most) continue;		// newest first: of two alike the newer
		most = rank;
		res = i;
	}
	return res;
}
