#include "emulwin.h"
#include "xcore/vscalers.h"
#include "xcore/log.h"
#include "xcore/xthread.h"

#include <QFileInfo>
#include <QOffscreenSurface>
#include <QStandardPaths>
#include <QOpenGLContext>
#include <QThread>
#include <algorithm>
#include <cmath>
#include <memory>
#include <vector>

#ifdef _WIN32
#include <windows.h>
#endif

namespace {

// Interleaved quad: position (x,y) + texcoord (u,v), triangle strip order
// matching the legacy glBegin sequence (RT, LT, RB, LB). Positions are in
// [0,1]² and the vertex shader maps them to NDC with Y flipped so that the
// texture's top-left sample lands at the window's top-left.
constexpr GLfloat kQuadVertices[] = {
	1.0f, 0.0f,  1.0f, 0.0f,
	0.0f, 0.0f,  0.0f, 0.0f,
	1.0f, 1.0f,  1.0f, 1.0f,
	0.0f, 1.0f,  0.0f, 1.0f,
};

// -----------------------------------------------------------------------------
// Side fill: the room beside a fitted picture. The frame is shrunk to a few
// dozen texels a side, blurred there, and drawn over the whole view with the
// small texture's own wrap mode (clamp or mirror) carrying it past the edge.
// The picture is drawn over the middle afterwards.
// -----------------------------------------------------------------------------

// one texel = the average of a block of source texels: read one by one from the
// frame (NEAREST, no mipmaps), or one sample of the mipmap level that size
// (u_lod, the shown picture - a block there is a thousand pixels and more).
// u_blk: source texels per texel here, fractional for the shown picture;
// u_flip: the source's rows go bottom up, as a framebuffer's do
const char* fillDownShaderBody() {
	return
		"uniform sampler2D u_src;\n"
		"uniform vec2 u_blk;\n"
		"uniform int u_flip;\n"
		"uniform float u_lod;\n"
		"out vec4 fragColor;\n"
		"void main() {\n"
		"    ivec2 sz = textureSize(u_src, 0);\n"
		"    if (u_lod >= 0.0) {\n"
		"        vec2 uv = (floor(gl_FragCoord.xy) + 0.5) * u_blk / vec2(sz);\n"
		"        if (u_flip != 0) uv.y = 1.0 - uv.y;\n"
		"        fragColor = vec4(textureLod(u_src, uv, u_lod).rgb, 1.0);\n"
		"        return;\n"
		"    }\n"
		"    ivec2 org = ivec2(floor(gl_FragCoord.xy) * u_blk);\n"
		"    ivec2 end = min(ivec2(ceil((floor(gl_FragCoord.xy) + 1.0) * u_blk)), sz);\n"
		"    vec3 sum = vec3(0.0);\n"
		"    float n = 0.0;\n"
		"    for (int y = org.y; y < end.y; y++) {\n"
		"        for (int x = org.x; x < end.x; x++) {\n"
		"            sum += texelFetch(u_src, ivec2(x, (u_flip != 0) ? sz.y - 1 - y : y), 0).rgb;\n"
		"            n += 1.0;\n"
		"        }\n"
		"    }\n"
		"    fragColor = vec4(sum / max(n, 1.0), 1.0);\n"
		"}\n";
}

// 9-tap gaussian, sigma 2 texels, along u_dir (one texel in uv)
const char* fillBlurShaderBody() {
	return
		"uniform sampler2D u_src;\n"
		"uniform vec2 u_dir;\n"
		"out vec4 fragColor;\n"
		"const float w[5] = float[5](0.2042, 0.1802, 0.1238, 0.0663, 0.0276);\n"
		"void main() {\n"
		"    vec2 uv = gl_FragCoord.xy / vec2(textureSize(u_src, 0));\n"
		"    vec3 c = texture(u_src, uv).rgb * w[0];\n"
		"    for (int i = 1; i < 5; i++) {\n"
		"        c += texture(u_src, uv + u_dir * float(i)).rgb * w[i];\n"
		"        c += texture(u_src, uv - u_dir * float(i)).rgb * w[i];\n"
		"    }\n"
		"    fragColor = vec4(c, 1.0);\n"
		"}\n";
}

// u_pic: the picture in framebuffer pixels from the bottom left, as drawPicture's viewport;
// u_ramp: framebuffer pixels from the picture's edge, at full brightness, to the full dimming;
// u_stretch: k of ln(1 + k*d) / k, d picture sizes out from the edge - the reflection drawn
// out like pulled rubber: as it is by the picture, 1 + k*d times wider further out, and its
// far part off the screen;
// u_cover: Letterbox's cover in fb px (z = 0: off), run into over u_ramp; u_paper: its uv;
// u_only: the dimming alone, to multiply what is drawn there already (sfill_sharp)
const char* fillDrawShaderBody() {
	return
		"uniform sampler2D u_src;\n"
		"uniform vec4 u_pic;\n"
		"uniform vec2 u_view;\n"
		"uniform float u_dim;\n"
		"uniform float u_fade;\n"
		"uniform float u_ramp;\n"
		"uniform float u_stretch;\n"
		"uniform vec4 u_cover;\n"
		"uniform vec4 u_paper;\n"
		"uniform int u_only;\n"
		"out vec4 fragColor;\n"
		"void main() {\n"
		"    vec2 room_lo = max(u_pic.xy, vec2(1.0));\n"
		"    vec2 room_hi = max(u_view - u_pic.xy - u_pic.zw, vec2(1.0));\n"
		"    vec2 out_lo = (u_pic.xy - gl_FragCoord.xy) / room_lo;\n"
		"    vec2 out_hi = (gl_FragCoord.xy - u_pic.xy - u_pic.zw) / room_hi;\n"
		"    vec2 d = max(max(out_lo, out_hi), vec2(0.0));\n"
		"    float f = clamp(max(d.x, d.y), 0.0, 1.0);\n"
		"    vec2 px = max(max(u_pic.xy - gl_FragCoord.xy, gl_FragCoord.xy - u_pic.xy - u_pic.zw), vec2(0.0));\n"
		"    float t = smoothstep(0.0, max(u_ramp, 1.0), max(px.x, px.y));\n"
		"    float k = mix(1.0, u_dim, t);\n"
		"    if (u_only != 0) {\n"
		"        fragColor = vec4(vec3(k * (1.0 - u_fade * f)), 1.0);\n"
		"        return;\n"
		"    }\n"
		"    vec2 p = (gl_FragCoord.xy - u_pic.xy) / u_pic.zw;\n"
		"    if (u_stretch > 0.0) {\n"
		"        vec2 lo = max(-p, vec2(0.0));\n"
		"        vec2 hi = max(p - 1.0, vec2(0.0));\n"
		"        p += lo - log(1.0 + u_stretch * lo) / u_stretch;\n"
		"        p -= hi - log(1.0 + u_stretch * hi) / u_stretch;\n"
		"    }\n"
		"    vec3 c = texture(u_src, vec2(p.x, 1.0 - p.y)).rgb;\n"
		"    if (u_cover.z > 0.0) {\n"
		"        vec2 q = (gl_FragCoord.xy - u_cover.xy) / u_cover.zw;\n"
		"        vec3 b = texture(u_src, u_paper.xy + vec2(q.x, 1.0 - q.y) * u_paper.zw).rgb;\n"
		"        c = mix(c, b, t);\n"
		"    }\n"
		"    fragColor = vec4(c * k * (1.0 - u_fade * f), 1.0);\n"
		"}\n";
}

} // anonymous namespace

// The first context made loads the driver: gl_probe_begin() has it made on a thread of
// its own while main() goes on, gl_probe() takes it up. main() must make no window of
// Qt's meanwhile. Qt 6 on Windows only, where Qt's static context is behind a lock.
#if defined(_WIN32) && (QT_VERSION >= QT_VERSION_CHECK(6,0,0))
static xStdThread* probeThread = nullptr;
static QOpenGLContext* probeCtx = nullptr;	// the thread's, read after its join

void gl_probe_begin() {
	if (probeThread) return;
	QThread* gui = QThread::currentThread();
	probeThread = new xStdThread([gui]() {
		QOpenGLContext* ctx = new QOpenGLContext;
		ctx->create();
		// made current and deleted on the GUI thread
		if (ctx->shareGroup()) ctx->shareGroup()->moveToThread(gui);
		ctx->moveToThread(gui);
		probeCtx = ctx;
	});
}

// the context the thread made (valid or not), nullptr when none was begun
static QOpenGLContext* probe_take() {
	if (!probeThread) return nullptr;
	probeThread->join();
	delete probeThread;
	probeThread = nullptr;
	QOpenGLContext* ctx = probeCtx;
	probeCtx = nullptr;
	return ctx;
}
#else
void gl_probe_begin() {}
static QOpenGLContext* probe_take() {return nullptr;}
#endif

void gl_probe_drop() {
	delete probe_take();
}

// A context of the default format, made current, and at least what the renderer
// needs: GLSL 330 / 300 es and a VAO. Qt can have no GL at all - its blacklist
// turns the desktop GL of some GPUs off (Arrandale's HD Graphics among them),
// and the fallbacks it would take instead are not shipped.
bool gl_probe(QString* why) {
	std::unique_ptr<QOpenGLContext> made(probe_take());
	if (made && !made->isValid()) made.reset();	// not made there: tried here, as ever
	QOffscreenSurface surf;
	surf.create();
	QOpenGLContext own;
	QOpenGLContext& ctx = made ? *made : own;
	if (!made && !own.create()) {
		*why = "no OpenGL context";
		return false;
	}
	if (!ctx.makeCurrent(&surf)) {
		*why = "the OpenGL context cannot be made current";
		return false;
	}
	const QSurfaceFormat f = ctx.format();
	const int ver = f.majorVersion() * 10 + f.minorVersion();
	const bool es = ctx.isOpenGLES();
	const bool ok = es ? (ver >= 30) : (ver >= 33);
	if (!ok) {
		const char* ren = (const char*)ctx.functions()->glGetString(GL_RENDERER);
		*why = QString("OpenGL %1%2.%3 on %4, %5 needed").arg(es ? "ES " : "")
			.arg(f.majorVersion()).arg(f.minorVersion())
			.arg(ren ? ren : "?").arg(es ? "ES 3.0" : "3.3");
	}
	ctx.doneCurrent();
	return ok;
}

void over_picture(QWidget* w) {
#ifdef _WIN32
	if (!conf.vid.gl) return;
	w->setAttribute(Qt::WA_DontCreateNativeAncestors);
	w->setAttribute(Qt::WA_NativeWindow);
#else
	(void)w;
#endif
}

void raise_native(QWidget* w) {
	if (w && w->isVisible() && w->windowHandle()) w->windowHandle()->raise();
}

#ifdef _WIN32
// The last frame is kept in a framebuffer and put on screen again by an expose, as a
// QOpenGLWidget does (see paintGLView). Not Qt's own (PartialUpdateBlit): at 125% and 150%
// that is rounded down, a line short of the window
xGLView::xGLView(MainWin* p) : mw(p) {
	setFlag(Qt::WindowTransparentForInput);
	box = QWidget::createWindowContainer(this, p);
	box->setFocusPolicy(Qt::NoFocus);
	box->setAttribute(Qt::WA_TransparentForMouseEvents);	// nor found by childAt(), or it would take the drops
	box->setGeometry(p->rect());
	box->lower();
}

// Closing the frame destroys the native window, and an expose Qt has queued before that
// still comes. It has no surface to paint on: Qt would use a null context
bool xGLView::event(QEvent* ev) {
	const QEvent::Type t = ev->type();
	if (!handle() && ((t == QEvent::Expose) || (t == QEvent::Paint) || (t == QEvent::UpdateRequest))) return true;
	if ((t == QEvent::UpdateRequest) && skipRequest) {
		skipRequest = false;
		return true;
	}
	return QOpenGLWindow::event(ev);
}

#if QT_VERSION < QT_VERSION_CHECK(6,0,0)
// The mouse goes to the frame past this window. Qt 5 hands its messages on with their
// place still counted from this window's corner, not the frame's
bool xGLView::nativeEvent(const QByteArray& type, void* msg, long* res) {
	if (static_cast<MSG*>(msg)->message == WM_NCHITTEST) {
		*res = HTTRANSPARENT;
		return true;
	}
	return QOpenGLWindow::nativeEvent(type, msg, res);
}
#endif

void xGLView::update() {
	skipRequest = false;
	QOpenGLWindow::update();
}

// One swap a frame: QOpenGLWindow is dirty again after every paint, so the request update()
// posts would swap once more, and a VRR display's rate would jump
void xGLView::repaint() {
	if (isExposed()) {
		update();
		QEvent ev(QEvent::UpdateRequest);
		QCoreApplication::sendEvent(this, &ev);
		skipRequest = true;
	} else if (isValid()) {		// minimized: a video of the window goes on
		makeCurrent();
		paintKept();
		doneCurrent();
	}
}

void xGLView::makeCurrent() {
	QOpenGLWindow::makeCurrent();
	if (kept && isValid()) kept->bind();
}

GLuint xGLView::defaultFramebufferObject() {
	return kept ? kept->handle() : QOpenGLWindow::defaultFramebufferObject();
}

void xGLView::paintKept() {
	const QSize sz = mw->devSize();
	if (!kept || (kept->size() != sz)) {
		kept.reset(new QOpenGLFramebufferObject(sz, QOpenGLFramebufferObject::CombinedDepthStencil));
		dev.reset(new xCanvas(kept.get()));
		mw->paintOwed = 1;	// it is empty
	}
	dev->setDevicePixelRatio(devicePixelRatio());
	kept->bind();
	context()->functions()->glViewport(0, 0, sz.width(), sz.height());
	mw->paintGLView();
}

void xGLView::paintGL() {
	paintKept();
	QOpenGLFunctions* gl = context()->functions();
	const QRect all(QPoint(0, 0), kept->size());
	gl->glDisable(GL_SCISSOR_TEST);
	QOpenGLFramebufferObject::blitFramebuffer(nullptr, all, kept.get(), all);
	// Game Capture reads what is bound at the swap: the surface, with paintOver() on it
	gl->glBindFramebuffer(GL_FRAMEBUFFER, context()->defaultFramebufferObject());
	if (!mw->overUp()) return;
	QOpenGLPaintDevice top(all.size());
	top.setDevicePixelRatio(devicePixelRatio());
	QPainter pnt(&top);
	mw->paintOver(pnt);
}
#else
xGLView::xGLView(MainWin* p) : mw(p) {
	setParent(p);
	setFocusPolicy(Qt::NoFocus);
	setAttribute(Qt::WA_TransparentForMouseEvents);
	setGeometry(p->rect());
	lower();
}

void xGLView::paintEvent(QPaintEvent*) { mw->paintGLView(); }
void xGLView::resizeGL(int w, int h) { mw->resizeGL(w, h); }

void MainWin::resizeGL(int w, int h) {
	const qreal r = widgetDpr(this);
	const int vw = int(w * r + 0.5);
	const int vh = int(h * r + 0.5);
	glViewport(0, 0, vw, vh);
	paintOwed = 1;
	qDebug() << "resizeGL logical" << w << h << "dpr" << r << "viewport" << vw << vh;
}
#endif

void xGLView::initializeGL() { mw->initializeGL(); }

void MainWin::initializeGL() {
	qDebug() << __FUNCTION__;
	initializeOpenGLFunctions();
	// what the driver actually gave us, not what was asked for: the shaders are
	// written against #version 330, and a context older than that explains a
	// black window better than any guess
	conf.vid.shd_support = QOpenGLShader::hasOpenGLShaders(QOpenGLShader::Vertex) && QOpenGLShader::hasOpenGLShaders(QOpenGLShader::Fragment);
	// the menus were built before this was known, the shader list with only "none" in it
	QTimer::singleShot(0, this, &MainWin::fillUserMenu);
	if (QOpenGLContext* ctx = QOpenGLContext::currentContext()) {
		const QSurfaceFormat f = ctx->format();
		const char* prof =
			(f.profile() == QSurfaceFormat::CoreProfile) ? "core" :
			(f.profile() == QSurfaceFormat::CompatibilityProfile) ? "compatibility" : "no";
		glWords = QString("%1.%2, %3, %4").arg(f.majorVersion()).arg(f.minorVersion())
			.arg((const char*)glGetString(GL_RENDERER), (const char*)glGetString(GL_VERSION));
		osdLog.restate("opengl: none", "opengl: " + glWords);	// a window that got its GL late
		xlog(XLG_GL, XLL_INFO, "context %d.%d %s profile, %s | vendor %s | renderer %s | version %s | glsl %s | shaders %s",
			f.majorVersion(), f.minorVersion(), prof,
			ctx->isOpenGLES() ? "ES" : "desktop",
			(const char*)glGetString(GL_VENDOR),
			(const char*)glGetString(GL_RENDERER),
			(const char*)glGetString(GL_VERSION),
			(const char*)glGetString(GL_SHADING_LANGUAGE_VERSION),
			conf.vid.shd_support ? "yes" : "no");
	}
	curtex = 0;
	ringSize = 4;
	ringCount = 0;
	// nothing has been rendered yet, see paintEvent
	curtxid = 0;
	glGenTextures(XP_RING_MAX, texids);
	glEnable(GL_MULTISAMPLE);
	for (int i = 0; i < XP_RING_MAX; i++) {
		ringInfo[i] = xFrameTex();
		ringSeq[i] = -1;
		glBindTexture(GL_TEXTURE_2D, texids[i]);
		glTexParameteri(GL_TEXTURE_2D, GL_TEXTURE_WRAP_S, GL_CLAMP_TO_BORDER);
		glTexParameteri(GL_TEXTURE_2D, GL_TEXTURE_WRAP_T, GL_CLAMP_TO_BORDER);
		glTexParameteri(GL_TEXTURE_2D, GL_TEXTURE_MAG_FILTER, GL_NEAREST);
		glTexParameteri(GL_TEXTURE_2D, GL_TEXTURE_MIN_FILTER, GL_NEAREST);
	}

	vao.create();
	vao.bind();
	vbo.create();
	vbo.bind();
	vbo.setUsagePattern(QOpenGLBuffer::StaticDraw);
	vbo.allocate(kQuadVertices, sizeof(kQuadVertices));
	glEnableVertexAttribArray(0);
	glVertexAttribPointer(0, 2, GL_FLOAT, GL_FALSE, 4 * sizeof(GLfloat),
	                      reinterpret_cast<void *>(0));
	glEnableVertexAttribArray(1);
	glVertexAttribPointer(1, 2, GL_FLOAT, GL_FALSE, 4 * sizeof(GLfloat),
	                      reinterpret_cast<void *>(2 * sizeof(GLfloat)));
	vbo.release();
	vao.release();
	// The programs' binaries: beside the config on Windows, where the program keeps to
	// its own folder, in the system's cache elsewhere
#ifdef _WIN32
	const QString cache = QString::fromLocal8Bit(conf.path.confDir.c_str()) + "/shader-cache";
#else
	const QString cache = QStandardPaths::writableLocation(QStandardPaths::GenericCacheLocation) + "/xpeccy-plus/shaders";
#endif
	// a context made again: the fill's programs were the old one's
	fillDown.forget();
	fillBlur.forget();
	fillDraw.forget();
	if (!chain.init(cache)) xlog(XLG_GL, XLL_ERROR, "the default shader failed to compile or link");
	initFill();
	initAround();
	glReady = true;

	loadShader(false);
	if (!conf.vid.shd_support) xlog(XLG_GL, XLL_WARN, "shaders are not supported");
	qDebug() << "end:" << __FUNCTION__;
}

void MainWin::cleanupGL() {
	if (!glw || (!vao.isCreated() && !vbo.isCreated())) return;
	glw->makeCurrent();
	if (vao.isCreated()) vao.destroy();
	if (vbo.isCreated()) vbo.destroy();
	if (vaoWide.isCreated()) vaoWide.destroy();
	if (vboWide.isCreated()) vboWide.destroy();
	dropAround();
	chain.destroy();
	glDeleteTextures(XP_RING_MAX, texids);
	fillDown.destroy();
	fillBlur.destroy();
	fillDraw.destroy();
	glReady = false;
	glDeleteFramebuffers(2, fillFbo);
	glDeleteTextures(2, fillTex);
	glDeleteTextures(1, &fillPic);
	glw->doneCurrent();
}

// The side fill's two small render targets. Its programs are built when a fill is
// first drawn (fillPrograms). If any of it fails the fill is not drawn - black, as
// with no fill.
void MainWin::initFill() {
	vaoWide.create();
	vaoWide.bind();
	vboWide.create();
	vboWide.bind();
	vboWide.setUsagePattern(QOpenGLBuffer::DynamicDraw);
	vboWide.allocate(kQuadVertices, sizeof(kQuadVertices));		// made for the picture on its first draw
	glEnableVertexAttribArray(0);
	glVertexAttribPointer(0, 2, GL_FLOAT, GL_FALSE, 4 * sizeof(GLfloat), reinterpret_cast<void *>(0));
	glEnableVertexAttribArray(1);
	glVertexAttribPointer(1, 2, GL_FLOAT, GL_FALSE, 4 * sizeof(GLfloat), reinterpret_cast<void *>(2 * sizeof(GLfloat)));
	vboWide.release();
	vaoWide.release();
	wideFor = QRect();
	glGenTextures(2, fillTex);
	glGenFramebuffers(2, fillFbo);
	fillSize = QSize(1, 1);
	glGenTextures(1, &fillPic);
	glBindTexture(GL_TEXTURE_2D, fillPic);
	glTexParameteri(GL_TEXTURE_2D, GL_TEXTURE_MAG_FILTER, GL_LINEAR);
	glTexParameteri(GL_TEXTURE_2D, GL_TEXTURE_MIN_FILTER, GL_LINEAR);	// with mipmaps when they are made
	fillPicSize = QSize();
	bool ok = true;
	for (int i = 0; i < 2; i++) {
		glBindTexture(GL_TEXTURE_2D, fillTex[i]);
		glTexParameteri(GL_TEXTURE_2D, GL_TEXTURE_MAG_FILTER, GL_LINEAR);
		glTexParameteri(GL_TEXTURE_2D, GL_TEXTURE_MIN_FILTER, GL_LINEAR);
		glTexImage2D(GL_TEXTURE_2D, 0, GL_RGBA8, 1, 1, 0, GL_RGBA, GL_UNSIGNED_BYTE, nullptr);
		glBindFramebuffer(GL_FRAMEBUFFER, fillFbo[i]);
		glFramebufferTexture2D(GL_FRAMEBUFFER, GL_COLOR_ATTACHMENT0, GL_TEXTURE_2D, fillTex[i], 0);
		if (glCheckFramebufferStatus(GL_FRAMEBUFFER) != GL_FRAMEBUFFER_COMPLETE) ok = false;
	}
	glBindFramebuffer(GL_FRAMEBUFFER, glw->defaultFramebufferObject());
	glBindTexture(GL_TEXTURE_2D, 0);
	if (!ok) xlog(XLG_GL, XLL_WARN, "side fill: framebuffer incomplete");
	fillFboOk = ok;
	fillState = 0;
}

// the three programs, from the cache or compiled, the first time a fill is to be drawn
bool MainWin::fillPrograms() {
	if (fillState) return fillState > 0;
	fillState = -1;
	if (!fillFboOk) return false;
	const QByteArray vtx = xshd_compose(xshd_full_vertex());
	chain.builtin(fillDown, vtx, xshd_compose(fillDownShaderBody()));
	chain.builtin(fillBlur, vtx, xshd_compose(fillBlurShaderBody()));
	chain.builtin(fillDraw, vtx, xshd_compose(fillDrawShaderBody()));
	if (fillDown.ready() && fillBlur.ready() && fillDraw.ready()) fillState = 1;
	return fillState > 0;
}

// a fill is chosen, there is a frame, and the picture leaves room beside it
// (its programs are the caller's to ask for: fillPrograms() or aroundPrograms()).
// A cabinet stands in that room too, with any fill.
bool MainWin::fillWanted() {
	if (((conf.vid.sideFill == SFILL_BLACK) && !bezelOn) || !curtxid) return false;
	bool room;
	if (conf.vid.intScale) {
		// placed in device pixels: a gap of one would round away in logical ones
		const QRect pic = picRect();
		const QSize dev = devSize();
		room = (pic.x() > 0) || (pic.y() > 0) || (pic.right() + 1 < dev.width()) || (pic.bottom() + 1 < dev.height());
	} else {
		room = (drawX > 0) || (drawY > 0) || (drawX + drawW < width()) || (drawY + drawH < height());
	}
	return room;
}

// The picture shrunk into fillTex[0] and blurred there, across and down. Mirror
// reflects the picture as it is shown - through the shader, a curved screen and
// its black corners too - so it is read back from the framebuffer, drawn already;
// Stretched edges carries the frame's own edge out, which a curved screen leaves
// black; Letterbox reads the frame as Edges does. The wrap mode is set before
// the blur, so the blur at the edge already sees what is drawn past it.
void MainWin::prepareFill() {
	Video* vid = conf.zx->vid;
	const bool mirror = (conf.vid.sideFill == SFILL_MIRROR);
	const int blk = qBound(SFILL_BLUR_LOW, conf.vid.fillBlur, SFILL_BLUR_MAX);	// the blur is 2 texels: 2 * blk dots
	QSize sz((vid->vsze.x + blk - 1) / blk, (vid->vsze.y + blk - 1) / blk);
	GLuint src = curtxid;
	QSize srcSize(vid->vsze.x * 2, vid->vsze.y);		// two frame texels per dot across
	if (mirror) {
		const QRect pic = picRect();
		srcSize = pic.size();
		glBindTexture(GL_TEXTURE_2D, fillPic);
		if (srcSize != fillPicSize) {
			glTexImage2D(GL_TEXTURE_2D, 0, GL_RGBA8, srcSize.width(), srcSize.height(), 0, GL_RGBA, GL_UNSIGNED_BYTE, nullptr);
			fillPicSize = srcSize;
		}
		glCopyTexSubImage2D(GL_TEXTURE_2D, 0, 0, 0, pic.x(), pic.y(), srcSize.width(), srcSize.height());
		src = fillPic;
	}
	const GLfloat bx = GLfloat(srcSize.width()) / sz.width();
	const GLfloat by = GLfloat(srcSize.height()) / sz.height();
	// A strong blur leaves few texels here, each a long loop over the picture's
	// pixels: then the mipmaps are cheaper (measured: 0.08 ms against 0.20 at
	// Blur 8 on an RTX 4070), and dearer at Blur 2, where the loops are short.
	const bool useMip = mirror && (sz.width() * sz.height() < 8000);
	if (mirror) {
		glTexParameteri(GL_TEXTURE_2D, GL_TEXTURE_MIN_FILTER, useMip ? GL_LINEAR_MIPMAP_LINEAR : GL_LINEAR);
		if (useMip) glGenerateMipmap(GL_TEXTURE_2D);
	}
	const GLint wrap = mirror ? GL_MIRRORED_REPEAT : GL_CLAMP_TO_EDGE;
	for (int i = 0; i < 2; i++) {
		glBindTexture(GL_TEXTURE_2D, fillTex[i]);
		if (sz != fillSize)
			glTexImage2D(GL_TEXTURE_2D, 0, GL_RGBA8, sz.width(), sz.height(), 0, GL_RGBA, GL_UNSIGNED_BYTE, nullptr);
		glTexParameteri(GL_TEXTURE_2D, GL_TEXTURE_WRAP_S, wrap);
		glTexParameteri(GL_TEXTURE_2D, GL_TEXTURE_WRAP_T, wrap);
	}
	fillSize = sz;
	glDisable(GL_BLEND);
	glViewport(0, 0, sz.width(), sz.height());
	glActiveTexture(GL_TEXTURE0);
	vao.bind();
	glBindFramebuffer(GL_FRAMEBUFFER, fillFbo[0]);
	glUseProgram(fillDown.id());
	glUniform1i(fillDown.loc("u_src"), 0);
	glUniform2f(fillDown.loc("u_blk"), bx, by);
	glUniform1i(fillDown.loc("u_flip"), mirror ? 1 : 0);
	glUniform1f(fillDown.loc("u_lod"), GLfloat(useMip ? std::log2(std::max(bx, by)) : -1.0));
	glBindTexture(GL_TEXTURE_2D, src);
	glDrawArrays(GL_TRIANGLE_STRIP, 0, 4);
	glUseProgram(fillBlur.id());
	glUniform1i(fillBlur.loc("u_src"), 0);
	glBindFramebuffer(GL_FRAMEBUFFER, fillFbo[1]);
	glUniform2f(fillBlur.loc("u_dir"), GLfloat(1.0 / sz.width()), GLfloat(0));
	glBindTexture(GL_TEXTURE_2D, fillTex[0]);
	glDrawArrays(GL_TRIANGLE_STRIP, 0, 4);
	glBindFramebuffer(GL_FRAMEBUFFER, fillFbo[0]);
	glUniform2f(fillBlur.loc("u_dir"), GLfloat(0), GLfloat(1.0 / sz.height()));
	glBindTexture(GL_TEXTURE_2D, fillTex[1]);
	glDrawArrays(GL_TRIANGLE_STRIP, 0, 4);
	glUseProgram(0);
	vao.release();
	glBindFramebuffer(GL_FRAMEBUFFER, glw->defaultFramebufferObject());
}

// fillTex[0], dimmed, into the room beside the picture only: the bars at the sides,
// corners and all, and the strips above and below it. clip: the framebuffer
// rectangle the caller has scissored to, which the bars are cut to as well.
// dimOnly: over the picture drawn on past its edges (sfill_sharp), Brightness and Fade multiplied in
void MainWin::drawFill(const QRect* clip, bool dimOnly) {
	if (dimOnly && (conf.vid.fillDim >= 100) && (conf.vid.fillFade <= 0)) return;
	const QSize dev = devSize();
	const int vw = dev.width();
	const int vh = dev.height();
	// the picture as drawPicture's viewport has it, from the bottom left
	const QRect pic = picRect();
	const int px = pic.x();
	const int py = pic.y();
	const int pw = pic.width();
	const int ph = pic.height();
	glViewport(0, 0, vw, vh);
	glUseProgram(fillDraw.id());
	glUniform1i(fillDraw.loc("u_src"), 0);
	glUniform4f(fillDraw.loc("u_pic"), GLfloat(px), GLfloat(py), GLfloat(pw), GLfloat(ph));
	glUniform2f(fillDraw.loc("u_view"), GLfloat(vw), GLfloat(vh));
	glUniform1f(fillDraw.loc("u_dim"), GLfloat(conf.vid.fillDim / 100.0));
	glUniform1f(fillDraw.loc("u_fade"), GLfloat(conf.vid.fillFade / 100.0));
	// a dot is pw / vsze.x pixels across, and as many down
	glUniform1f(fillDraw.loc("u_ramp"), GLfloat(conf.vid.fillEdge * pw / (double)conf.zx->vid->vsze.x));
	// 100 %: k = 10, the far edge of a bar a third of the picture wide drawn out 4 times
	const bool mirror = (conf.vid.sideFill == SFILL_MIRROR);
	glUniform1f(fillDraw.loc("u_stretch"), GLfloat(mirror ? conf.vid.fillStretch * 0.1 : 0.0));
	// (the frame's own rows, from the top)
	GLfloat cover[4];
	GLfloat paper[4];
	fill_letterbox(pic.size(), QRect(0, 0, vw, vh), false, cover, paper);
	glUniform4f(fillDraw.loc("u_cover"), cover[0], cover[1], cover[2], cover[3]);
	glUniform4f(fillDraw.loc("u_paper"), paper[0], paper[1], paper[2], paper[3]);
	glUniform1i(fillDraw.loc("u_only"), dimOnly ? 1 : 0);
	glActiveTexture(GL_TEXTURE0);
	glBindTexture(GL_TEXTURE_2D, fillTex[0]);
	vao.bind();
	if (dimOnly) {
		glEnable(GL_BLEND);
		glBlendFunc(GL_ZERO, GL_SRC_COLOR);
	}
	glEnable(GL_SCISSOR_TEST);
	for (const QRect& cut : fill_bars(pic, dev, clip)) {
		if (cut.isEmpty()) continue;
		glScissor(cut.x(), cut.y(), cut.width(), cut.height());
		glDrawArrays(GL_TRIANGLE_STRIP, 0, 4);
	}
	if (dimOnly) glDisable(GL_BLEND);
	if (clip) {
		glScissor(clip->x(), clip->y(), clip->width(), clip->height());
	} else {
		glDisable(GL_SCISSOR_TEST);
	}
	vao.release();
	glUseProgram(0);
}

// The shader filters a picture that has been scaled up; at 1:1 there is nothing
// for it to work on, so the chosen one is not drawn through. Its chain stays
// loaded, and draws again as soon as the size does.
bool MainWin::shaderUsed() {
	return (drawZoom != 1) && !conf.vid.shader.empty();
}

// Holds the widget's context current while it is in scope, and only takes it
// when it is not current already: initializeGL() and paintEvent() are handed
// it by Qt, and releasing it under them would leave Qt drawing into nothing.
namespace {
	struct glHold {
		xGLView* win;
		bool taken;
		glHold(xGLView* w) : win(w) {
			taken = (QOpenGLContext::currentContext() != w->context());
			if (taken) win->makeCurrent();
		}
		~glHold() { if (taken) win->doneCurrent(); }
	};
}

// Loading programs needs the context current on this thread, and the options
// dialog, the shader menu and the reload hotkey all get here from outside a paint
// event. Calling GL with no current context is undefined, and the Intel Gen9.5
// driver crashes on it from its shader compiler thread a couple of seconds later.
// A program found in the cache is there on return; what has to be compiled is
// built over the next paints, the picture drawn by the built-in program meanwhile
// (paintGLView). A shader that fails stays chosen: fixed, the reload key takes it.
void MainWin::loadShader(bool tell) {
	if (!glw || !conf.vid.shd_support || !glReady) return;
	glHold hold(glw);
	// A preset that is gone, or none named where the file has them: the file's first is
	// loaded. The config keeps the name it has: the preset may be back at the next start
	const xLook lk = look_current();
	shdLoaded = conf.vid.shader;
	shdPresetLoaded = conf.vid.shdPreset;
	shdSettled = false;
	shdTell = tell;
	backTmr.stop();		// the kept picture is the old look's: no light over it till the next frame
	chain.load(xres_path("shaders", lk.file), look_values(lk));
	look_set_old(!lk.file.isEmpty() && chain.legacyFile());
	shaderSay();
	if (dispSheet) dispSheet->setLook();
	if (QAction* act = shdMenu->findChild<QAction*>("displaySettings"))
		act->setEnabled(look_has_knobs(lk));
}

// another look chosen (Options, the menu): its chain is to be loaded
bool MainWin::lookStale() {
	return conf.vid.shd_support && ((conf.vid.shader != shdLoaded) || (conf.vid.shdPreset != shdPresetLoaded));
}

// an item of the Display menu: a look, as file and preset, or the sheet of knobs
void MainWin::shdSelected(QAction* act) {
	if (act->objectName().startsWith("bezel")) return;	// the Bezel submenu's own, not a look
	if (act->objectName() == "displaySettings") {
		displaySettings();
		return;
	}
	if (act->objectName() == "flatScreen") {
		conf.vid.flatScreen = act->isChecked() ? 1 : 0;
		flatPicked();
		return;
	}
	const QStringList id = act->data().toStringList();
	xLook lk;
	lk.file = id.value(0);
	lk.preset = id.value(1);
	look_choose(lk);
	loadShader(false);
}

// the knobs of the look, beside the running picture
void MainWin::displaySettings() {
	if (!dispSheet) {
		dispSheet = new xDisplaySheet(this);
		connect(dispSheet, &xDisplaySheet::s_param, this, &MainWin::lookParam);
		connect(dispSheet, &xDisplaySheet::s_look, this, &MainWin::lookPicked);
		connect(dispSheet, &xDisplaySheet::s_flat, this, &MainWin::flatPicked);
	}
	dispSheet->setLook();
	dispSheet->show();
	dispSheet->raise();
	dispSheet->activateWindow();
}

// a knob moved: the picture shows it at once, paused or not
void MainWin::lookParam(const QString& name, float value) {
	chain.setParam(name, value);
	presentFrame();
	// moved in Options' copy of the sheet: this one shows it too
	if (dispSheet && dispSheet->isVisible() && (sender() != dispSheet)) dispSheet->setLook();
}

// the sheet made or removed a preset, or put every knob back: the chain follows
void MainWin::lookPicked() {
	// (Flat screen switched in Options, or by a knob of the sheet)
	if (QAction* act = shdMenu->findChild<QAction*>("flatScreen"))
		act->setChecked(conf.vid.flatScreen);
	loadShader(false);
	presentFrame();
	// (its tips name Flat screen: set even where no chain was loaded)
	if (dispSheet && dispSheet->isVisible()) dispSheet->setLook();
}

// Flat screen switched in the menu, or off by a knob of the sheet: written at once
void MainWin::flatPicked() {
	saveConfig();
	lookPicked();
}
