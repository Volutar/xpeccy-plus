#pragma once

#include <QString>
#include <QStringList>
#include <functional>
#include <string>

// System/Next, what the ZX Spectrum Next's SD card holds: its ROMs, NextZXOS and the
// programs that come with it. It is not shipped with Xpeccy+ - its license passes on
// exact entire copies only - so a card is made from the official release archive,
// downloaded or put beside the program.

struct snRelease {
	QString release;	// "24.11", "26.11a"
	QString site;		// "gitlab.com" or "specnext.com"
	QString page;		// ...its page about the release, for people
	QString url;		// the archive there
	QString file;		// ...and its name
	QString archiveSha;	// the archive's sha256 (local's, when there is one), empty when not known
	QString treeSha;	// sn_tree_hash() of what it unpacks to, empty when not known
	qint64 bytes = 0;	// the archive's size, 0 when not known
	QString local;		// an archive of it here, else empty
	bool cached = false;	// ...downloaded before, in sn_cache_dir(), not beside the program
	QString unpacked;	// its folder in <config>/next-system/, for programs (sn_system_dir)
	bool checked() const {return !treeSha.isEmpty();}
};

// sysnext_rel.cpp: the releases, by their names alone
// the ones known here, newest first, with the archives in the two folders
QList<snRelease> sn_releases_in(const QString& cache, const QString& beside);
void sn_add_tags(QList<snRelease>*, const QByteArray& json);	// tags from GitLab's API added, unchecked
void sn_add_unpacked(QList<snRelease>*, const QString& release, const QString& dir);
QString sn_tags_url();				// GitLab's list of the repository's tags, as JSON
// which to take, own being the model's release; the first of these there is:
// - an archive the user put beside the program: own's, else the newest
// - own
// - the newest with known checksums, else the newest
// here: only those with an archive or a folder here, checksums or not. -1: none
int sn_pick(const QList<snRelease>&, const QString& own, bool here);

QList<snRelease> sn_releases();			// sn_releases_in() the folders of this install
// the release for a machine's model (its id, empty: the running one): its core came with it
QString sn_own_release(const std::string& mac = std::string());
QString sn_cache_dir();				// <config>/downloads/: archives downloaded, kept for the next card

// A .tar.gz or a .zip, by the name the archive goes by: both are read here, so making a
// card needs no tar, unzip or PowerShell on the machine. The destination must be empty;
// the caller discards it on failure or cancellation. tick(done, total) false stops it.
// pick, when given, is asked for each file: where it goes in dir, or empty to leave it.
bool sn_unpack_archive(const QString& archive, const QString& dir, QString* err,
	std::function<bool(qint64, qint64)> tick = nullptr,
	std::function<QString(const QString&)> pick = nullptr);

// the checksum of a tree: sha256 over the sorted "sha256  path" lines of its files, as
// sha256sum prints them - the same whatever packed them. tick() false stops it.
QString sn_tree_hash(const QString& dir, std::function<bool()> tick = nullptr);
QString sn_file_hash(const QString& file, std::function<bool()> tick = nullptr);
// the folder an archive unpacked to: the one folder in dir when that is all there is
QString sn_unpacked_root(const QString& dir);
// a FAT32 image of size bytes holding the tree; err says why not. tick(percent) false stops it.
bool sn_make_image(const QString& dir, const QString& file, qint64 size, QString* err, std::function<bool(int)> tick = nullptr);
// a card the Next can start from: System/Next's machine folder on it
bool sn_card_ok(const QString& path);

// System/Next as a program from elsewhere starts from (filer.cpp load_next), whatever card the
// user has: --next-system's folder; else the release sn_pick() takes of those here, unpacked into
// <config>/next-system/ from its archive and checked, once; else sysnext/ beside the program.
// Empty, with *err saying why, when there is nothing to start from. mac: as sn_own_release()
QString sn_system_dir(QString* err, const std::string& mac = std::string());
// the System/Next folders here already: --next-system's, then the releases unpacked and checked, own
// (sn_own_release) before the others. Nothing is unpacked, and sysnext/ beside the program is not
// looked in. On any thread: a folder on a share that is off takes long
QStringList sn_system_here(const QString& own);
// a folder sn_system_dir() gives or gave: a snapshot's card record names one. beside: sysnext/
// beside the program counts too, which in a user's install is their own card
bool sn_system_is(const QString& path, bool beside = true);
QString sn_default_path(bool image);
