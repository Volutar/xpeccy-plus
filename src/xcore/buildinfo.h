#pragma once

// What this build is, in words a person reads: the version, the day it was built, the commit

#include <string>

// "2026.12-dev, 6 Dec 2026 (f50c032)" from "2026.12-dev+20261206" and a commit; a release
// "2026.12 (f50c032)"; without a commit no brackets
std::string xb_version_words(const std::string& version, const std::string& commit = std::string());
std::string xb_own_words();		// this build's
std::string xb_commit();		// 40 hex digits, empty without git
std::string xb_day();			// "2026-12-25", the day it was built
std::string xb_package();		// "win-x64": the release's file it is of, empty for any other build
std::string xb_core();			// the core's hash netplay compares (genversion.cmake)

// netplay's tag of a build, "n<NP_PROTO>.<core>": 6 of the core's digits in a lobby, else 12
std::string xb_tag(int proto, const std::string& core);
std::string xb_own_tag(size_t coreChars);
bool xb_tag_read(const std::string& tag, int* proto, std::string* core);	// false: not a tag
