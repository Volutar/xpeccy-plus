# Generates version.h and buildid.h before every build, so a dev build always carries the
# current date - SOURCE_DATE_EPOCH's when that is set (the Nix flake sets the commit's).
# Called from CMakeLists.txt as:
#	cmake -DIN_FILE=... -DOUT_FILE=... -DID_IN_FILE=... -DID_OUT_FILE=... -DSRC_DIR=...
#		-DXVERSION_BASE=... -DXRELEASE=... -DXPACKAGE=... -P genversion.cmake

string(TIMESTAMP XBUILD_YMD "%Y%m%d")
if (XRELEASE)
	set(XBUILD_DATE "")
	set(XVERSION "${XVERSION_BASE}")
	set(XRELEASE_BUILD 1)
else()
	set(XBUILD_DATE "${XBUILD_YMD}")
	set(XVERSION "${XVERSION_BASE}-dev+${XBUILD_DATE}")
	set(XRELEASE_BUILD 0)
endif()

# write to a temp file and copy it only if the content changed: the date changes
# once a day, so nothing depending on version.h is rebuilt on every build
configure_file(${IN_FILE} ${OUT_FILE}.tmp @ONLY)
execute_process(COMMAND ${CMAKE_COMMAND} -E copy_if_different ${OUT_FILE}.tmp ${OUT_FILE})
file(REMOVE ${OUT_FILE}.tmp)

# the commit, empty where there is no git (a source archive): the update check
# tells two nightlies of one day apart by it
set(XCOMMIT "")
find_package(Git QUIET)
if (GIT_FOUND)
	execute_process(COMMAND ${GIT_EXECUTABLE} rev-parse HEAD
		WORKING_DIRECTORY ${SRC_DIR}
		OUTPUT_VARIABLE XCOMMIT
		OUTPUT_STRIP_TRAILING_WHITESPACE
		ERROR_QUIET
		RESULT_VARIABLE res)
	if (NOT res EQUAL 0)
		set(XCOMMIT "")
	endif()
endif()

# the core: the sources that run the machine in a netplay session, untracked too, and the boot file
# a session's TR-DOS disks start (docs/netplay-protocol.md)
file(GLOB_RECURSE core_files RELATIVE ${SRC_DIR}
	${SRC_DIR}/src/libxpeccy/*.c ${SRC_DIR}/src/libxpeccy/*.h
	${SRC_DIR}/src/libxpeccy/*.cpp ${SRC_DIR}/src/libxpeccy/*.hpp ${SRC_DIR}/src/libxpeccy/*.ipp
	${SRC_DIR}/src/xcore/npsync.cpp ${SRC_DIR}/src/xcore/npsync.h
	${SRC_DIR}/src/xcore/machines.cpp ${SRC_DIR}/src/ethread.cpp
	${SRC_DIR}/src/filer.cpp ${SRC_DIR}/src/xcore/szxmount.cpp ${SRC_DIR}/src/xcore/szxmount.h)
file(GLOB core_more RELATIVE ${SRC_DIR}
	${SRC_DIR}/src/xcore/tapetrap.* ${SRC_DIR}/src/xcore/fastload.*
	${SRC_DIR}/src/xcore/sysnext*.* ${SRC_DIR}/src/xcore/esp*.* ${SRC_DIR}/src/xcore/serial.* ${SRC_DIR}/src/xcore/npcard.*)
list(APPEND core_files ${core_more})
list(SORT core_files)
set(core_sums "")
foreach(f ${core_files})
	file(READ ${SRC_DIR}/${f} text)
	string(REPLACE "\r" "" text "${text}")
	string(SHA256 sum "${text}")
	string(APPEND core_sums "${f} ${sum}\n")
endforeach()
file(SHA256 "${SRC_DIR}/config/boot.\$B" sum)
string(APPEND core_sums "config/boot.\$B ${sum}\n")
string(SHA256 XCORE "${core_sums}")
string(SUBSTRING ${XCORE} 0 12 XCORE)
configure_file(${ID_IN_FILE} ${ID_OUT_FILE}.tmp @ONLY)
execute_process(COMMAND ${CMAKE_COMMAND} -E copy_if_different ${ID_OUT_FILE}.tmp ${ID_OUT_FILE})
file(REMOVE ${ID_OUT_FILE}.tmp)
