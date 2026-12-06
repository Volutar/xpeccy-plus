// What this build is, in words: one place, so the log, About and netplay say it alike.
// The only file but the update check to include buildid.h, which changes with every commit

#include "buildinfo.h"
#include "version.h"
#include "buildid.h"

#include <cstdio>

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

std::string xb_core() {
	return XCORE;
}
