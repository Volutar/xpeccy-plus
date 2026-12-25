// What this build is, in words: one place, so the log, About and netplay say it alike.
// The only file but the update check to include buildid.h, which changes with every commit

#include "buildinfo.h"
#include "version.h"
#include "buildid.h"
#include "npwire.h"

#include <cctype>
#include <cstdio>
#include <cstdlib>
#include <cstring>

std::string xb_version_words(const std::string& version, const std::string& commit) {
	std::string res = version;
	const size_t plus = version.find('+');
	int y, m, d;
	static const char* const months[] = {"Jan", "Feb", "Mar", "Apr", "May", "Jun", "Jul", "Aug", "Sep", "Oct", "Nov", "Dec"};
	if ((plus != std::string::npos) && (version.size() - plus == 9)
			&& (sscanf(version.c_str() + plus + 1, "%4d%2d%2d", &y, &m, &d) == 3) && (m >= 1) && (m <= 12)) {
		char day[32];
		snprintf(day, sizeof(day), ", %d %s %d", d, months[m - 1], y);
		res = version.substr(0, plus) + day;
	}
	if (!commit.empty()) res += " (" + commit.substr(0, 7) + ")";
	return res;
}

std::string xb_own_words() {
	return xb_version_words(XVERSION, XCOMMIT);
}

std::string xb_commit() {
	return XCOMMIT;
}

std::string xb_day() {
	char buf[16];
	snprintf(buf, sizeof(buf), "%04d-%02d-%02d", XBUILD_YMD / 10000, XBUILD_YMD / 100 % 100, XBUILD_YMD % 100);
	return buf;
}

std::string xb_package() {
	return XPACKAGE;
}

std::string xb_core() {
	return XCORE;
}

std::string xb_tag(int proto, const std::string& core) {
	return "n" + std::to_string(proto) + "." + core;
}

// kept whole in the program for the manual's pictures (static would keep only the tag)
#define XB_STR2(x)	#x
#define XB_STR(x)	XB_STR2(x)
#define XB_TAG_MARK	"xpeccy-net-tag:"
extern const char xb_tag_mark[];
const char xb_tag_mark[] = XB_TAG_MARK "n" XB_STR(NP_PROTO) "." XCORE;

std::string xb_own_tag(size_t coreChars) {
	const std::string tag = xb_tag_mark + strlen(XB_TAG_MARK);
	return tag.substr(0, tag.find('.') + 1 + coreChars);
}

bool xb_tag_read(const std::string& tag, int* proto, std::string* core) {
	const size_t dot = tag.find('.');
	// "n", 1 to 3 digits, ".", 1 to 16 hex digits
	if ((tag.empty()) || (tag[0] != 'n') || (dot == std::string::npos) || (dot < 2) || (dot > 4)
			|| (tag.size() <= dot + 1) || (tag.size() > dot + 17)) return false;
	for (size_t i = 1; i < tag.size(); i++)
		if ((i < dot) ? !isdigit((unsigned char)tag[i]) : ((i > dot) && !isxdigit((unsigned char)tag[i]))) return false;
	*proto = atoi(tag.c_str() + 1);
	*core = tag.substr(dot + 1);
	return true;
}
