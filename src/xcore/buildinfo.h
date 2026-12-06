#pragma once

// What this build is, in words a person reads: the version, the day it was built, the commit

#include <string>

// "2026.12-dev, 6 Dec 2026 (f50c032)" from "2026.12-dev+20261206" and a commit; a release
// "2026.12 (f50c032)"; without a commit no brackets
std::string xb_version_words(const std::string& version, const std::string& commit = std::string());
std::string xb_own_words();		// this build's
std::string xb_commit();		// 40 hex digits, empty without git
std::string xb_core();			// the core's hash netplay compares (genversion.cmake)
