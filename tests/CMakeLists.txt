# The quick test tier: libxpeccy as a static library with no Qt and no SDL, and the
# headless benches linked against it. A project of its own, so the app's build never
# sees it:
#
#	cmake -S tests -B build/out/tests
#	cmake --build build/out/tests
#
# tests/regress.py quick does both and runs the benches.

cmake_minimum_required(VERSION 3.13...4.1)
project(xpeccy-tests C CXX)

set(XROOT ${CMAKE_CURRENT_SOURCE_DIR}/..)
set(XLIB ${XROOT}/src/libxpeccy)

include(TestBigEndian)
test_big_endian(BIG_ENDIAN)
if(BIG_ENDIAN)
	set(XENDIAN WORDS_BIG_ENDIAN)
else()
	set(XENDIAN WORDS_LITTLE_ENDIAN)
endif()

# the app's own flags, so the core is compiled as it ships (no fused multiply-add too)
set(CMAKE_C_FLAGS "-std=gnu99 -Wall -O2 -ffp-contract=off ${CMAKE_C_FLAGS}")
set(CMAKE_CXX_FLAGS "-std=c++14 -Wall -O2 ${CMAKE_CXX_FLAGS}")

# MinGW GCC prints through msvcrt unless asked: 8.1 leaves a cut string unterminated
if(MINGW AND CMAKE_C_COMPILER_ID STREQUAL "GNU")
	add_definitions(-D__USE_MINGW_ANSI_STDIO=1)
endif()

set(THREADS_PREFER_PTHREAD_FLAG ON)
find_package(Threads REQUIRED)
find_package(ZLIB REQUIRED)

# CONFIGURE_DEPENDS: a build tree made before a core file was added picks it up
file(GLOB_RECURSE XLIB_SOURCES CONFIGURE_DEPENDS ${XLIB}/*.c ${XLIB}/*.cpp)
# included by lh1_decoder.c, not a translation unit of its own
list(REMOVE_ITEM XLIB_SOURCES ${XLIB}/filetypes/unpackers/lh1/bit_stream_reader.c)
add_library(xpeccycore STATIC ${XLIB_SOURCES})
target_include_directories(xpeccycore PUBLIC ${XLIB} ${ZLIB_INCLUDE_DIR})
target_compile_definitions(xpeccycore PUBLIC ${XENDIAN})
target_link_libraries(xpeccycore PUBLIC ${ZLIB_LIBRARY} Threads::Threads)

set(BENCHES tsconf baseconf divmmc tape pok zxnext kbd brk dsk gs beeper phoenix smuc joy nmi power fdtrap basictype snapbeta snow tsuline savefail tdboot)
foreach(BENCH ${BENCHES})
	add_executable(${BENCH}-bench core/${BENCH}/main.c)
	target_link_libraries(${BENCH}-bench xpeccycore)
endforeach()
target_sources(gs-bench PRIVATE core/gs/dma.c)
target_sources(zxnext-bench PRIVATE core/zxnext/debugger.c core/zxnext/ram.c core/zxnext/ks3.c core/zxnext/joy.c)

option(XPECCY_QT_TESTS "Build label and expression checks with Qt" OFF)
if(XPECCY_QT_TESTS)
	set(QTVERSION 6 CACHE STRING "Qt major version")
	find_package(Qt${QTVERSION} REQUIRED COMPONENTS Widgets Network)
	if(QTVERSION EQUAL 6)
		find_package(Qt6 REQUIRED COMPONENTS Core5Compat)
	endif()
	find_path(SDL2_INCLUDE_DIR SDL_joystick.h PATH_SUFFIXES SDL2)
	if(NOT SDL2_INCLUDE_DIR)
		message(FATAL_ERROR "Set SDL2_INCLUDE_DIR to the SDL2 headers")
	endif()
	add_executable(labels-check core/labels/main.cpp ${XROOT}/src/xcore/labels.cpp ${XROOT}/src/xcore/dbgtext.cpp
		${XROOT}/src/xcore/breakpoints.cpp ${XROOT}/src/xcore/xexpr.cpp ${XROOT}/src/xcore/xthread.cpp)
	# the breakpoint log's header names the build: this one is the test's
	file(WRITE ${CMAKE_CURRENT_BINARY_DIR}/qtgen/version.h "#define XPRODUCT \"Xpeccy+\"\n#define XVERSION \"labels-check\"\n")
	target_include_directories(labels-check PRIVATE ${CMAKE_CURRENT_BINARY_DIR}/qtgen)
	set_target_properties(labels-check PROPERTIES CXX_STANDARD 17 CXX_STANDARD_REQUIRED ON)
	target_include_directories(labels-check PRIVATE ${SDL2_INCLUDE_DIR})
	target_link_libraries(labels-check PRIVATE xpeccycore Qt${QTVERSION}::Widgets)
	if(QTVERSION EQUAL 6)
		target_link_libraries(labels-check PRIVATE Qt6::Core5Compat)
	endif()
	if(MINGW)
		target_link_options(labels-check PRIVATE -static-libgcc -static-libstdc++)
	endif()
	enable_testing()
	add_test(NAME labels COMMAND labels-check ${CMAKE_CURRENT_SOURCE_DIR}/core/labels)
	# the Watcher's lists: a game each, and a file that can't be written at once
	add_executable(watches-check core/watches/main.cpp ${XROOT}/src/xcore/watches.cpp)
	set_target_properties(watches-check PROPERTIES CXX_STANDARD 17 CXX_STANDARD_REQUIRED ON)
	target_include_directories(watches-check PRIVATE ${CMAKE_CURRENT_BINARY_DIR}/qtgen ${SDL2_INCLUDE_DIR})
	target_link_libraries(watches-check PRIVATE xpeccycore Qt${QTVERSION}::Widgets)
	if(QTVERSION EQUAL 6)
		target_link_libraries(watches-check PRIVATE Qt6::Core5Compat)
	endif()
	if(MINGW)
		target_link_options(watches-check PRIVATE -static-libgcc -static-libstdc++)
	endif()
	add_test(NAME watches COMMAND watches-check)
	# a folder in as a card, and read again
	add_executable(foldcard-check core/foldcard/main.cpp ${XROOT}/src/xcore/vfat_scan.cpp ${XROOT}/src/xcore/pathways.cpp ${XROOT}/src/xcore/pathlinks.cpp)
	set_target_properties(foldcard-check PROPERTIES CXX_STANDARD 17 CXX_STANDARD_REQUIRED ON)
	target_include_directories(foldcard-check PRIVATE ${CMAKE_CURRENT_BINARY_DIR}/qtgen ${SDL2_INCLUDE_DIR})
	target_link_libraries(foldcard-check PRIVATE xpeccycore Qt${QTVERSION}::Widgets)
	if(QTVERSION EQUAL 6)
		target_link_libraries(foldcard-check PRIVATE Qt6::Core5Compat)
	endif()
	if(MINGW)
		target_link_options(foldcard-check PRIVATE -static-libgcc -static-libstdc++)
	endif()
	add_test(NAME foldcard COMMAND foldcard-check)
	# Integer Scale's step in a window with a bezel
	add_executable(fitcab-check core/fitcab/main.cpp ${XROOT}/src/xcore/vscalers.cpp)
	set_target_properties(fitcab-check PROPERTIES CXX_STANDARD 17 CXX_STANDARD_REQUIRED ON)
	target_include_directories(fitcab-check PRIVATE ${CMAKE_CURRENT_BINARY_DIR}/qtgen ${SDL2_INCLUDE_DIR})
	target_link_libraries(fitcab-check PRIVATE xpeccycore Qt${QTVERSION}::Widgets)
	if(QTVERSION EQUAL 6)
		target_link_libraries(fitcab-check PRIVATE Qt6::Core5Compat)
	endif()
	if(MINGW)
		target_link_options(fitcab-check PRIVATE -static-libgcc -static-libstdc++)
	endif()
	add_test(NAME fitcab COMMAND fitcab-check ${XROOT}/res/bezels)
	# which command lines go to the copy already running
	add_executable(single-check core/single/main.cpp ${XROOT}/src/xcore/single.cpp)
	set_target_properties(single-check PROPERTIES CXX_STANDARD 17 CXX_STANDARD_REQUIRED ON)
	target_link_libraries(single-check PRIVATE xpeccycore Qt${QTVERSION}::Network)
	if(MINGW)
		target_link_options(single-check PRIVATE -static-libgcc -static-libstdc++)
	endif()
	add_test(NAME single COMMAND single-check)
	# which files the system opens with the program
	add_executable(fileassoc-check core/fileassoc/main.cpp ${XROOT}/src/xcore/fileassoc.cpp
		${XROOT}/src/xcore/fileassoc_win.cpp ${XROOT}/src/xcore/fileassoc_xdg.cpp)
	set_target_properties(fileassoc-check PROPERTIES CXX_STANDARD 17 CXX_STANDARD_REQUIRED ON)
	target_link_libraries(fileassoc-check PRIVATE xpeccycore Qt${QTVERSION}::Gui)
	if(WIN32)
		target_link_libraries(fileassoc-check PRIVATE shlwapi)
	endif()
	if(MINGW)
		target_link_options(fileassoc-check PRIVATE -static-libgcc -static-libstdc++)
	endif()
	add_test(NAME fileassoc COMMAND fileassoc-check ${XROOT})
	# the Online Library's pictures, bad files too
	add_executable(libpic-check core/libpic/main.cpp ${XROOT}/src/xgui/libpic.cpp)
	set_target_properties(libpic-check PROPERTIES CXX_STANDARD 17 CXX_STANDARD_REQUIRED ON)
	target_link_libraries(libpic-check PRIVATE xpeccycore Qt${QTVERSION}::Widgets)
	if(MINGW)
		target_link_options(libpic-check PRIVATE -static-libgcc -static-libstdc++)
	endif()
	add_test(NAME libpic COMMAND libpic-check)
	# ZXArt's list, its download and files, over a site of the test's own
	add_executable(zxart-check core/zxart/main.cpp ${XROOT}/src/xcore/zxart.cpp ${XROOT}/src/xcore/zxartfeed.cpp
		${XROOT}/src/xcore/zxdb.cpp ${XROOT}/src/xcore/xthread.cpp)
	set_target_properties(zxart-check PROPERTIES CXX_STANDARD 17 CXX_STANDARD_REQUIRED ON)
	target_link_libraries(zxart-check PRIVATE xpeccycore Qt${QTVERSION}::Gui)
	target_compile_definitions(zxart-check PRIVATE ZXART_LIST="${XROOT}/library/zxart.txt.gz")
	if(MINGW)
		target_link_options(zxart-check PRIVATE -static-libgcc -static-libstdc++)
	endif()
	add_test(NAME zxart COMMAND zxart-check)

	# the slide show's pictures: their order, bad files, a site that is gone
	add_executable(slides-check core/slides/main.cpp ${XROOT}/src/xcore/slides.cpp ${XROOT}/src/xcore/zxart.cpp
		${XROOT}/src/xcore/zxdb.cpp ${XROOT}/src/xcore/zxpic.cpp)
	set_target_properties(slides-check PROPERTIES CXX_STANDARD 17 CXX_STANDARD_REQUIRED ON)
	target_link_libraries(slides-check PRIVATE xpeccycore Qt${QTVERSION}::Gui)
	if(MINGW)
		target_link_options(slides-check PRIVATE -static-libgcc -static-libstdc++)
	endif()
	add_test(NAME slides COMMAND slides-check)

	# the slide show's music: which tune is next, and tunes played
	set(VORBIS_DIR ${XROOT}/thirdparty/vorbis)
	file(GLOB VORBIS_SRC ${VORBIS_DIR}/ogg/src/*.c ${VORBIS_DIR}/vorbis/lib/*.c)
	add_library(xpvorbis STATIC ${VORBIS_SRC})
	target_include_directories(xpvorbis PUBLIC ${VORBIS_DIR}/ogg/include ${VORBIS_DIR}/vorbis/include PRIVATE ${VORBIS_DIR}/vorbis/lib)
	target_compile_options(xpvorbis PRIVATE -w)
	add_executable(tunes-check core/tunes/main.cpp ${XROOT}/src/xcore/tunes.cpp ${XROOT}/src/xcore/tune.cpp ${XROOT}/src/xcore/zxart.cpp
		${XROOT}/src/xcore/zxdb.cpp ${XROOT}/src/xcore/xthread.cpp)
	set_target_properties(tunes-check PROPERTIES CXX_STANDARD 17 CXX_STANDARD_REQUIRED ON)
	target_compile_definitions(tunes-check PRIVATE TUNE_FILES="${CMAKE_CURRENT_SOURCE_DIR}/core/tunes/files")
	target_link_libraries(tunes-check PRIVATE xpeccycore xpvorbis Qt${QTVERSION}::Gui)
	if(MINGW)
		target_link_options(tunes-check PRIVATE -static-libgcc -static-libstdc++)
	endif()
	add_test(NAME tunes COMMAND tunes-check)
endif()

# the emulated ESP-01 on the Next's UART and the Evo's ZiFi, with its host sockets: the app's own sources
set(XESP ${XROOT}/src/xcore)
add_executable(esp-bench core/esp/main.cpp ${XESP}/esp.cpp ${XESP}/esp_basic.cpp ${XESP}/esp_wifi.cpp ${XESP}/esp_tcp.cpp
	${XESP}/espline.cpp ${XESP}/espnet.cpp ${XESP}/esp_host.cpp ${XESP}/xthread.cpp)
target_link_libraries(esp-bench xpeccycore)
if(WIN32)
	target_link_libraries(esp-bench ws2_32 iphlpapi)
endif()

# ZX pictures that are not a plain screen: the slide show's formats, bad files too
add_executable(zxpic-bench core/zxpic/main.cpp ${XROOT}/src/xcore/zxpic.cpp)
target_link_libraries(zxpic-bench xpeccycore)
set_target_properties(zxpic-bench PROPERTIES CXX_STANDARD 17 CXX_STANDARD_REQUIRED ON)

# sibling images: the side/part sets of file names, the app's own source
add_executable(siblings-bench core/siblings/main.cpp ${XROOT}/src/xcore/siblings.cpp)

# the online library's list and search: the app's own source
add_executable(zxdb-bench core/zxdb/main.cpp ${XROOT}/src/xcore/zxdb.cpp)
target_link_libraries(zxdb-bench xpeccycore)

# netplay's SD card from the host's to a guest's in memory: the app's own sources, Monocypher's hash
set(MONO ${XROOT}/thirdparty/monocypher/src)
add_executable(npcard-bench core/npcard/main.cpp ${XROOT}/src/xcore/npcard.cpp ${XROOT}/src/xcore/npwire.cpp ${XROOT}/src/xcore/xthread.cpp ${MONO}/monocypher.c)
target_include_directories(npcard-bench PRIVATE ${MONO})
target_link_libraries(npcard-bench xpeccycore)
set_target_properties(npcard-bench PROPERTIES CXX_STANDARD 17 CXX_STANDARD_REQUIRED ON)	# the guest's cache: std::filesystem

# the floppy drives' sound from the pack the app ships: the app's own source, dr_flac (public domain)
set(DRFLAC ${XROOT}/thirdparty/dr_flac)
add_executable(drivesound-bench core/drivesound/main.cpp ${XROOT}/src/xcore/drivesound.cpp ${DRFLAC}/dr_flac.c)
target_include_directories(drivesound-bench PRIVATE ${XROOT}/src/xcore ${DRFLAC})

# netplay's stream between two sides in virtual time over a simulated path: the app's own source
add_executable(npchan-bench core/npchan/main.cpp ${XROOT}/src/xcore/netplay_chan.cpp)

# our threads, started without MinGW's winpthreads: the app's own source
add_executable(thread-bench core/thread/main.cpp ${XROOT}/src/xcore/xthread.cpp)
target_link_libraries(thread-bench Threads::Threads)

# the video recorder's sound fitted to the pictures: the app's own source
add_executable(vrecfit-bench core/vrecfit/main.cpp ${XROOT}/src/xcore/vrecfit.cpp)

# a changed disk or tape into its file by itself: the app's own source
add_executable(autosave-bench core/autosave/main.cpp ${XROOT}/src/xcore/imgwrite.cpp)
target_link_libraries(autosave-bench xpeccycore)

# a folder volume taking writes, with FatFs (thirdparty/fatfs, ChaN's 1-clause BSD) as the guest
set(FATFS ${CMAKE_CURRENT_SOURCE_DIR}/thirdparty/fatfs)
add_executable(vfat-bench core/vfat/main.c ${FATFS}/ff.c ${FATFS}/ffunicode.c)
target_include_directories(vfat-bench PRIVATE ${FATFS})
target_link_libraries(vfat-bench xpeccycore)
set_source_files_properties(${FATFS}/ff.c ${FATFS}/ffunicode.c PROPERTIES COMPILE_FLAGS -w)

# GPL v2+ (see tools/z80test/LICENSE): the Z80 sources only, never the library
file(GLOB Z80_SOURCES CONFIGURE_DEPENDS ${XLIB}/cpu/Z80/*.c)
add_executable(z80-coretest ${XROOT}/tools/z80test/coretest.c ${Z80_SOURCES})

# no MinGW runtime on PATH needed to run them
if(MINGW)
	foreach(BENCH ${BENCHES})
		target_link_options(${BENCH}-bench PRIVATE -static)
	endforeach()
	target_link_options(z80-coretest PRIVATE -static)
	target_link_options(vfat-bench PRIVATE -static)
	target_link_options(esp-bench PRIVATE -static)
	target_link_options(siblings-bench PRIVATE -static)
	target_link_options(zxdb-bench PRIVATE -static)
	target_link_options(zxpic-bench PRIVATE -static)
	target_link_options(npcard-bench PRIVATE -static)
	target_link_options(npchan-bench PRIVATE -static)
	target_link_options(drivesound-bench PRIVATE -static)
	target_link_options(vrecfit-bench PRIVATE -static)
	target_link_options(autosave-bench PRIVATE -static)
	target_link_options(thread-bench PRIVATE -static)
endif()
