#pragma once

#include <QString>
#include <QImage>
#include <QStringList>
#include <QDateTime>
#include <atomic>

#include "../libxpeccy/spectrum.h"
#include "../libxpeccy/sound/sndcommon.h"
#include "xcore.h"

// what goes into the video
enum {
	VREC_SRC_PICTURE = 0,	// the emulated frame, no shader, scaled by whole pixels
	VREC_SRC_SCREEN		// the window as shown: shader, indicators and all
};

// what its frame rate says
enum {
	VREC_FPS_MACHINE = 0,	// the machine's own, 48.83 on a Pentagon
	VREC_FPS_50,		// every frame is 20 ms, whatever the machine
	VREC_FPS_60,		// every frame is 1/60 s
	VREC_FPS_NOMINAL	// 50 or 60, the nearer to the machine's frame at the start
};
int vrec_fps_of(int fps, int ns);	// what a VREC_FPS_* takes for a frame of ns: 50, 60, 0 the machine's own

enum {VREC_MP4 = 0, VREC_MKV};
enum {VREC_AAC = 0, VREC_OPUS, VREC_AUDIO_AUTO};
enum {VREC_CH_AUTO = 0, VREC_CH_420, VREC_CH_444};
enum {VREC_H264 = 0, VREC_H265, VREC_FFV1, VREC_H264_NVENC, VREC_H265_NVENC, VREC_H264_AMF, VREC_H265_AMF, VREC_H264_QSV, VREC_H265_QSV,
	VREC_AV1, VREC_AV1_NVENC, VREC_AV1_AMF, VREC_AV1_QSV};

extern const char* vrecPresets[];		// the speeds, x264's names, fastest first
enum {VREC_IDLE = 0, VREC_RUN, VREC_FINISH};

#define VREC_SCALE_MAX	8
#define VREC_NAME_DEF	"xpeccy-plus_%d_%t_%image"

QString vrec_ffmpeg();				// the program that will be run, empty if none
QString vrec_ffmpeg_auto();			// ...when the settings name none
QString vrec_ffmpeg_release(const QString&);	// the release number in its -version line
QString vrec_ffmpeg_dir();			// where a copy fetched for the user goes
QString vrec_find_tool(const QString&);	// on PATH, or in Homebrew on macOS
QString vrec_dir();				// where the videos go
QString vrec_dir_auto();			// ...when the settings name none
typedef struct vrecProbe {
	QString version;	// its -version line, empty if it is not FFmpeg
	unsigned works = 0;	// a bit per VREC_* codec this machine can record with
} vrecProbe;
vrecProbe vrec_probe(const QString& prog, xRecord rec, const std::atomic<bool>* stop = NULL);	// runs it: slow, and safe off the GUI thread
bool vrec_probe_known(const QString& prog, vrecProbe*);	// the settings keep the answer for this very file
void vrec_probe_keep(const QString& prog, const vrecProbe&);
bool vrec_420_only(int codec, int chroma);	// AMF, QSV, AV1 or 4:2:0 asked for: an odd scale is off
int vrec_scale_for(int codec, int chroma, int n);	// ...and goes up to the next
int vrec_acodec(const xRecord&);		// VREC_AAC or VREC_OPUS, Auto resolved
enum {VREC_420 = 0, VREC_444, VREC_RGB};
int vrec_chroma(const xRecord&);		// what the picture is written as

// the two FFmpeg runs a recording makes
typedef struct {
	QStringList enc;	// pictures to video
	QStringList mux;	// video and sound to the file
	QStringList video;	// the picture's options as the settings make them, override or not
	QStringList sound;	// ...and the sound's
	QString out;
	QString tmpVideo;
	QString tmpAudio;
	int wavRate;		// what the wav's header says
	double fps;		// the pictures handed over a second
} vrecCmd;

vrecCmd vrec_command(const xRecord&, int w, int h, int ns, int rate, double lock, const QString& path, bool quiet = true);
QString vrec_command_line(const QStringList&, bool lines = false);
QString vrec_args_line(const QStringList&);
QString vrec_file_name(const QString& tpl, const QString& image, const QDateTime& when, int num = 0);

bool vrec_start(Computer*, const QString& image, int scrW, int scrH, QString* err, const QString& file = QString());
void vrec_stop();
void vrec_note_image(const QString&);	// the image in use, while it records
void vrec_wait();			// until the last one is written, for the exit
int vrec_state();
QString vrec_message(QString* full);	// what the window should say, once; full: the Console, if more

bool vrec_wants_screen();
bool vrec_wants_frames();		// the machine's own picture is being recorded
void vrec_screen(const QImage&);	// the window as painted, bottom row first

// emulation thread
void vrec_frame(Computer*);		// a picture has been made
// drawn over each picture of the machine recorded, on the emulation thread: x0, y0 the frame's
// point (dots) at the picture's top left, kx, ky its pixels a dot
extern void (*vrec_overlay)(QImage& img, double x0, double y0, double kx, double ky);
void vrec_sample(sndPair);		// a sample has gone to the output

// Auto recording: the start is armed once per reset and fires on the pc (code
// in ram, or against an address); the stop is a reset or the pc too, and ends
// any recording. The emulation watches, the window starts and stops.
enum {VREC_AUTO_NONE = 0, VREC_AUTO_START, VREC_AUTO_STOP};
enum {VREC_AT_OWN = 0, VREC_AT_EQ, VREC_AT_GE, VREC_AT_LE};	// own: code in ram to start, a reset to stop
enum {VREC_WATCH_START = 1, VREC_WATCH_STOP = 2};
extern std::atomic<int> vrecWatch;		// what the emulation looks at the pc for
bool vrec_auto_parse(const QString&, int* op, int* adr);	// "ram"/"reset", "#6000", "==#6000", ">=0x6000"...
QString vrec_auto_text(int op, int adr, const char* own);
void vrec_auto_pc(Computer*, int watch);	// emulation thread, while watching: at every opcode
void vrec_auto_cli(int);		// --video-auto 1, --no-video-auto 0: both ends, for this run
bool vrec_auto_cli_start(const QString&);	// --video-autostart AT
bool vrec_auto_cli_stop(const QString&);	// --video-autostop AT
void vrec_auto_apply();			// at the start: the start armed at once
void vrec_auto_settings();		// the settings changed
int vrec_auto_tick();			// the window, now and then: what to do
void vrec_manual();			// started or stopped by hand: the start disarmed until a reset
bool vrec_auto_starts();		// the auto start is on, the command line over the settings
void vrec_auto_out(const QString&);	// --video-out with an auto start: the file it records into
QString vrec_auto_out_file();		// the next auto video's file, empty: the settings' name
void vrec_auto_out_used();		// ...it was started
// --video-duration T: 5:00, 1:02:30, 300 or 300s, 15000f; every recording of the run
bool vrec_cli_duration(const QString&);
// --video-fade in|out|both[:T], T as the duration, 2 s if not given
bool vrec_cli_fade(const QString&);
bool vrec_fade_out_alone();		// a fade-out asked for with no duration to end it
