#include "emulwin.h"
#include "xcore/vscalers.h"
#include "xcore/log.h"
#include "xcore/vidrec.h"
#include "xcore/rewind.h"
#include "xcore/bootmenu.h"
#include "xcore/pacing.h"

#include <QFileInfo>
#include <QImageReader>
#include <QPainter>
#include <QWindow>

#include <algorithm>
#include <cmath>

// -----------------------------------------------------------------------------
// What is around the picture, for the built-in program and a chain.
//
// Two kinds of surface. Stretched Edges is the screen itself going on: the look's
// own shader draws it, the picture's quad run on past its edges, so the mask and
// the scanlines cross the picture's edge with nothing to see there; with a blur,
// the bars are drawn once more from the shader's textures blurred. Mirror and
// Letterbox are other things lit by the picture: they take the picture as it is
// seen - drawn into a texture first - shrunk and blurred as light, with no pattern
// of the tube left in it.
// -----------------------------------------------------------------------------

namespace {

// One pass over the window: the picture where it stands, texel for texel out of u_seen,
// the fill out of u_src (the picture shrunk and blurred, rows from the bottom) elsewhere.
// u_pic: the picture in framebuffer pixels from the bottom left;
// u_ramp: framebuffer pixels from the picture's edge, at full brightness, to the full dimming;
// u_stretch: k of ln(1 + k*d) / k, d picture sizes out from the edge - the reflection drawn
// out like pulled rubber: as it is by the picture, 1 + k*d times wider further out;
// u_cover: Letterbox's cover in fb px (z = 0: off), run into over u_ramp; u_paper: its uv;
// u_only: the dimming alone, to multiply what is drawn there already (Stretched Edges);
// u_rad: the radius of the screen's corners in fb px, 0: square
const char* aroundDrawBody() {
	return
		"uniform highp sampler2D u_seen;\n"
		"uniform highp sampler2D u_src;\n"
		"uniform highp sampler2D u_face;\n"
		"uniform highp sampler2D u_glow;\n"
		"uniform highp sampler2D u_sharp;\n"
		"uniform highp sampler2D u_half;\n"
		"uniform float u_least;\n"
		"uniform float u_blur;\n"
		"uniform vec4 u_pic;\n"
		"uniform vec2 u_view;\n"
		"uniform float u_dim;\n"
		"uniform float u_fade;\n"
		"uniform float u_ramp;\n"
		"uniform float u_stretch;\n"
		"uniform vec4 u_cover;\n"
		"uniform vec4 u_paper;\n"
		"uniform int u_only;\n"
		"uniform float u_rad;\n"
		"uniform int u_fill;\n"
		"uniform int u_bezel;\n"
		"uniform int u_overlay;\n"
		"uniform vec4 u_bz;\n"
		"uniform float u_glassR;\n"
		"uniform vec4 u_sides;\n"
		"uniform vec4 u_outer;\n"
		"uniform vec2 u_outerEdge;\n"
		"uniform vec4 u_cham;\n"
		"uniform vec3 u_slopeCol;\n"
		"uniform vec4 u_shade;\n"
		"uniform float u_reflect;\n"
		"uniform float u_edge;\n"
		"uniform vec4 u_room;\n"
		"uniform vec4 u_glass;\n"
		"uniform int u_inside;\n"
		"uniform vec2 u_bend;\n"
		"uniform highp sampler2D u_backTex;\n"
		"uniform int u_back;\n"
		"uniform vec4 u_backAt;\n"
		"uniform float u_backLit;\n"
		"uniform float u_backSheen;\n"
		"uniform vec2 u_backHex;\n"
		"uniform vec3 u_hexLight;\n"
		"uniform int u_backRun;\n"
		"uniform float u_backTime;\n"
		"out vec4 fragColor;\n"
		// a hash of three integers, 0..1 (32 bits: GLES has ints mediump unless told)
		"float hash3(highp int a, highp int b, highp int c) {\n"
		"    highp uint n = uint(a) * 1664525u ^ uint(b) * 2246822519u ^ uint(c) * 3266489917u;\n"
		"    n ^= n >> 15; n *= 2654435761u; n ^= n >> 13; n *= 2246822519u; n ^= n >> 16;\n"
		"    return float(n & 0xffffffu) / 16777215.0;\n"
		"}\n"
		// a pure color by its place on the color wheel, 0..1, as light
		"vec3 hue(float h) {\n"
		"    return pow(clamp(abs(mod(6.0 * h + vec3(0.0, 4.0, 2.0), 6.0) - 3.0) - 1.0, 0.0, 1.0), vec3(2.2));\n"
		"}\n"
		// the hexagons' running light at p (radii, rows down): tailed charges along zigzag lines of walls,
		// all in one color or each in its own
		"vec3 hexRun(vec2 p, float t, vec3 light, bool rainbow) {\n"
		"    float q = (0.57735 * p.x - p.y / 3.0);\n"
		"    float r = 0.66667 * p.y;\n"
		"    vec3 c = vec3(q, -q - r, r);\n"
		"    vec3 rc = floor(c + 0.5);\n"
		"    vec3 dc = abs(rc - c);\n"
		"    if ((dc.x > dc.y) && (dc.x > dc.z)) rc.x = -rc.y - rc.z;\n"
		"    else if (dc.y <= dc.z) rc.z = -rc.x - rc.y;\n"
		"    vec2 mid = vec2(1.73205 * (rc.x + 0.5 * rc.z), 1.5 * rc.z);\n"
		"    vec2 d = p - mid;\n"
		// (the wall by its normal, k * 60 degrees; its middle)
		"    float k = mod(floor(atan(d.y, d.x) / 1.04720 + 0.5), 6.0);\n"
		"    float a = k * 1.04720;\n"
		"    vec2 wm = mid + 0.86603 * vec2(cos(a), sin(a));\n"
		"    int way = int(k) - 3 * (int(k) / 3);\n"
		"    float li = 0.0;\n"
		"    vec3 sum = vec3(0.0);\n"
		"    for (int f = 0; f < 3; f++) {\n"
		"        if (f == way) continue;\n"
		"        float fa = float(f) * 1.04720;\n"
		"        vec2 dir = vec2(cos(fa), sin(fa));\n"
		"        highp int line = int(floor((dot(wm, vec2(-dir.y, dir.x)) / 0.75 - 1.0) * 0.5 + 0.5));\n"
		"        float sg = (hash3(f, line, 3) < 0.5) ? 1.0 : -1.0;\n"
		"        float v = 2.5 + 3.0 * hash3(f, line, 4);\n"
		"        float gap = 9.0 + 14.0 * hash3(f, line, 5);\n"
		"        float u = (dot(p, dir) * sg - v * t) / gap + hash3(f, line, 6);\n"
		"        float n = floor(u);\n"
		"        float behind = (1.0 - (u - n)) * gap;\n"
		"        if ((hash3(f + 3, line, int(n) + 1) < 0.3) && (behind < gap - 0.06)) {\n"
		"            float e = exp(-behind / 1.3);\n"
		"            li += e;\n"
		"            sum += e * (rainbow ? hue(hash3(f + 6, line, int(n) + 1)) : light);\n"
		"        }\n"
		"    }\n"
		"    return sum * min(1.0, 1.5 / max(li, 0.001));\n"
		"}\n"
		// the distance to a rectangle of half size h with corners of radius r, about the origin
		"float box(vec2 p, vec2 h, float r) {\n"
		"    vec2 q = abs(p) - h + r;\n"
		"    return length(max(q, vec2(0.0))) + min(max(q.x, q.y), 0.0) - r;\n"
		"}\n"
		// a point about the glass's middle (half size h) as the bent glass has it: the look's
		// warp (u_bend: what it multiplies by across and down)
		"vec2 bend(vec2 p, vec2 h) {\n"
		"    vec2 q = p / h;\n"
		"    return p * (1.0 + vec2(q.y * q.y * u_bend.x, q.x * q.x * u_bend.y));\n"
		"}\n"
		// ...and put back where the screen shows it: that warp undone, nearly - it is small
		"vec2 unbend(vec2 p, vec2 h) {\n"
		"    vec2 q = p / h;\n"
		"    return p / (1.0 + vec2(q.y * q.y * u_bend.x, q.x * q.x * u_bend.y));\n"
		"}\n"
		// how much of a pixel d from an edge (inside: below 0) lies inside it
		"float inside(float d) {\n"
		"    return clamp(0.5 - d, 0.0, 1.0);\n"
		"}\n"
		// the light of a coded color, and back
		"vec3 lin(vec3 c) {\n"
		"    return pow(c, vec3(2.2));\n"
		"}\n"
		"vec3 enc(vec3 c) {\n"
		"    return pow(c, vec3(1.0 / 2.2));\n"
		"}\n"
		// how much of the picture a mirror shows d past the picture's end, gone over `over`
		"float seen(float d, float over) {\n"
		"    return 1.0 - 0.75 * smoothstep(0.0, over, d);\n"
		"}\n"
		// the picture's dots as light (a square, with crisp()'s last power 1.1, for a power 2.2),
		// share: how much of the copy at half their size
		"vec3 dots(vec2 uv, float share) {\n"
		"    vec3 c;\n"
		"    if (share <= 0.0) c = textureLod(u_sharp, uv, 0.0).rgb;\n"
		"    else if (share >= 0.999) c = textureLod(u_half, uv, 0.0).rgb;\n"
		"    else c = mix(textureLod(u_sharp, uv, 0.0).rgb, textureLod(u_half, uv, 0.0).rgb, share);\n"
		"    return c * c;\n"
		"}\n"
		// The picture's dots under a gaussian of s of them (up to 2.4): from 1.2 on the copy at half
		// their size comes in. v: its variance, less the 0.33 of the copy itself. Along the glass's
		// edge the dots 1 and 2 away are one tap between them; across it three taps, a dot apart,
		// of variance v (wo: the weight of each outer one, v / 2, a third at the most)
		"vec3 crisp(vec2 uv, float s, bool side) {\n"
		"    float lod = max(log2(s / 1.2), 0.0);\n"
		"    float k = exp2(lod);\n"
		"    vec2 d = k / vec2(textureSize(u_sharp, 0));\n"
		"    s /= k;\n"
		"    float v = max(s * s - 0.33, 0.001);\n"
		"    vec2 go = side ? vec2(0.0, d.y) : vec2(d.x, 0.0);\n"
		"    vec2 over = side ? vec2(d.x, 0.0) : vec2(0.0, d.y);\n"
		"    float wo = min(0.5 * v, 0.333);\n"
		"    float w1 = exp(-0.5 / v);\n"
		"    float w2 = exp(-2.0 / v);\n"
		"    float pair = w1 + w2;\n"
		"    go *= 1.0 + w2 / max(pair, 1e-6);\n"
		"    vec3 c = vec3(0.0);\n"
		"    for (int i = -1; i <= 1; i++) {\n"
		"        float w = (i == 0) ? 1.0 : pair;\n"
		"        vec2 q = uv + go * float(i);\n"
		"        c += w * ((1.0 - 2.0 * wo) * dots(q, lod)\n"
		"            + wo * (dots(q - over, lod) + dots(q + over, lod)));\n"
		"    }\n"
		"    return pow(c / (1.0 + 2.0 * pair), vec3(1.1));\n"
		"}\n"
		// the light scattered some 11 dots wide around: nine taps, each made light on its own (the
		// levels of u_glow are means of coded values: a coarse one is dark where black meets white).
		// Their square is turned by a third, so they fall on nine rows and columns, not three, and
		// a thin line has no bands beside it
		"vec3 scattered(vec2 uv) {\n"
		"    vec2 d = 4.1 / vec2(textureSize(u_sharp, 0));\n"
		"    vec3 c = vec3(0.0);\n"
		"    for (int y = -1; y <= 1; y++) {\n"
		"        for (int x = -1; x <= 1; x++) {\n"
		"            float w = ((x == 0) ? 0.4 : 0.3) * ((y == 0) ? 0.4 : 0.3);\n"
		"            vec3 t = textureLod(u_glow, uv + d * vec2(float(3 * x - y), float(x + 3 * y)), 1.0).rgb;\n"
		"            c += w * t * t;\n"
		"        }\n"
		"    }\n"
		"    return pow(c, vec3(1.1));\n"
		"}\n"
		"void main() {\n"
		"    vec2 px = max(max(u_pic.xy - gl_FragCoord.xy, gl_FragCoord.xy - u_pic.xy - u_pic.zw), vec2(0.0));\n"
		"    float away = max(px.x, px.y);\n"
		// how much of the pixel is the screen's: all or none along the straight edges,
		// which lie between pixels, the distance to the arc in a round corner
		"    float cover = (away <= 0.0) ? 1.0 : 0.0;\n"
		"    if (u_rad > 0.0) {\n"
		"        vec2 q = abs(gl_FragCoord.xy - u_pic.xy - 0.5 * u_pic.zw) - (0.5 * u_pic.zw - u_rad);\n"
		"        if ((q.x > 0.0) && (q.y > 0.0)) cover = inside(length(q) - u_rad);\n"
		"    }\n"
		// a cabinet's glass: the opening's shape, the rim's width in; nothing shows past it
		"    float glassIn = 1.0;\n"
		"    if ((u_only == 0) && (u_bezel != 0)) {\n"
		"        vec2 gh = 0.5 * u_glass.zw;\n"
		"        glassIn = inside(box(bend(gl_FragCoord.xy - u_glass.xy - gh, gh), gh, u_glassR));\n"
		"    }\n"
		// (cover is in the picture's light already: the look's shader multiplied by it)
		"    float shown = min(cover, glassIn);\n"
		// (an overlay's pixel all its picture, or all the screen with none of it over: as it is)
		"    if ((u_only == 0) && (u_overlay != 0)) {\n"
		"        vec4 fo = texelFetch(u_face, ivec2(gl_FragCoord.xy), 0);\n"
		"        if (fo.a >= 0.999) {\n"
		"            fragColor = vec4(enc(lin(fo.rgb / fo.a) * u_backLit), 1.0);\n"
		"            return;\n"
		"        }\n"
		"        if ((shown > 0.999) && (fo.a == 0.0)) {\n"
		"            fragColor = vec4(texelFetch(u_seen, ivec2(gl_FragCoord.xy), 0).rgb, 1.0);\n"
		"            return;\n"
		"        }\n"
		"    }\n"
		"    if ((u_only == 0) && (shown > 0.999) && (u_overlay == 0)) {\n"
		"        fragColor = vec4(texelFetch(u_seen, ivec2(gl_FragCoord.xy), 0).rgb, 1.0);\n"
		"        return;\n"
		"    }\n"
		"    vec2 room_lo = max(u_pic.xy - u_room.xy, vec2(1.0));\n"
		"    vec2 room_hi = max(u_room.xy + u_room.zw - u_pic.xy - u_pic.zw, vec2(1.0));\n"
		"    vec2 out_lo = (u_pic.xy - gl_FragCoord.xy) / room_lo;\n"
		"    vec2 out_hi = (gl_FragCoord.xy - u_pic.xy - u_pic.zw) / room_hi;\n"
		"    vec2 d = max(max(out_lo, out_hi), vec2(0.0));\n"
		"    float f = clamp(max(d.x, d.y), 0.0, 1.0);\n"
		"    float t = smoothstep(0.0, max(u_ramp, 1.0), away);\n"
		"    float k = mix(1.0, u_dim, t);\n"
		"    if (u_only != 0) {\n"
		"        fragColor = vec4(vec3(k * (1.0 - u_fade * f)), 1.0);\n"
		"        return;\n"
		"    }\n"
		"    vec3 c = vec3(0.0);\n"
		"    if (u_fill == 1) {\n"
		"        vec2 p = (gl_FragCoord.xy - u_pic.xy) / u_pic.zw;\n"
		"        if (u_stretch > 0.0) {\n"
		"            vec2 lo = max(-p, vec2(0.0));\n"
		"            vec2 hi = max(p - 1.0, vec2(0.0));\n"
		"            p += lo - log(1.0 + u_stretch * lo) / u_stretch;\n"
		"            p -= hi - log(1.0 + u_stretch * hi) / u_stretch;\n"
		"        }\n"
		"        c = texture(u_src, p).rgb;\n"
		"        if (u_cover.z > 0.0) {\n"
		"            vec2 q = (gl_FragCoord.xy - u_cover.xy) / u_cover.zw;\n"
		"            vec3 b = texture(u_src, u_paper.xy + q * u_paper.zw).rgb;\n"
		"            c = mix(c, b, t);\n"
		"        }\n"
		"        c *= k * (1.0 - u_fade * f);\n"
		"    } else if (u_fill == 2) {\n"
		"        c = texelFetch(u_seen, ivec2(gl_FragCoord.xy), 0).rgb;\n"
		"    }\n"
		"    if (u_bezel == 0) {\n"
		// on the arc the shader left the picture's share of the pixel's light and black
		// for the rest: the rest is the fill's, added as light
		"        if (cover > 0.0) {\n"
		"            vec3 pic = texelFetch(u_seen, ivec2(gl_FragCoord.xy), 0).rgb;\n"
		"            c = enc(lin(pic) + (1.0 - cover) * lin(c));\n"
		"        }\n"
		"        fragColor = vec4(c, 1.0);\n"
		"        return;\n"
		"    }\n"
		// The cabinet, from the back to the front, as light: its shadow on what is
		// behind, the face, the slope with the picture in it, the black ring, the glass
		"    vec3 col = lin(c);\n"
		"    vec3 glow = vec3(0.0);\n"
		"    vec4 ft = texelFetch(u_face, ivec2(gl_FragCoord.xy), 0);\n"
		// (a backdrop in the fill's place: it is behind the cabinet, rows from the top)
		"    if (u_back != 0) {\n"
		"        vec2 bq = (gl_FragCoord.xy - u_backAt.xy) / u_backAt.zw;\n"
		"        vec4 bt = texture(u_backTex, vec2(bq.x, 1.0 - bq.y));\n"
		"        col = lin(bt.rgb);\n"
		// (the hexagons' channels (alpha) glow faintly)
		"        if (u_backHex.x > 0.0) col += u_hexLight * (0.0425 * bt.a);\n"
		"        col *= u_backLit;\n"
		// (carbon under a clear coat: a broad band of light across it, from the top left)
		"        vec2 sp = gl_FragCoord.xy / u_view;\n"
		"        float st = sp.x * 0.8 + (1.0 - sp.y) * 0.6 - 0.55;\n"
		"        col *= mix(1.0, 0.55 + 0.9 * exp(-st * st / 0.08), u_backSheen);\n"
		// (the hexagons: lit from the top left; the light running in the channels its own, not dimmed)
		"        if (u_backHex.x > 0.0) {\n"
		"            col *= 0.75 + 0.5 * clamp(1.1 - (sp.x * 0.6 + (1.0 - sp.y) * 0.8), 0.0, 1.0);\n"
		"            if ((u_backRun != 0) && (bt.a > 0.004) && (ft.a < 1.0))\n"
		"                glow = 0.5 * bt.a * hexRun(vec2(bq.x, 1.0 - bq.y) * u_backHex, u_backTime, u_hexLight, u_backRun == 2);\n"
		"        }\n"
		"    }\n"
		// An overlay: what is behind it, the screen in its glass (black where the look cut its
		// corners), and its picture over all of them, dimmed as the backdrop in a dark room
		"    if (u_overlay != 0) {\n"
		"        col = (col + glow) * (1.0 - glassIn);\n"
		"        if (shown > 0.0) col += lin(texelFetch(u_seen, ivec2(gl_FragCoord.xy), 0).rgb) * (shown / cover);\n"
		"        if (ft.a > 0.0) col = mix(col, lin(ft.rgb / ft.a) * u_backLit, ft.a);\n"
		"        fragColor = vec4(enc(col), 1.0);\n"
		"        return;\n"
		"    }\n"
		"    vec2 hg = 0.5 * u_glass.zw;\n"
		"    vec2 pc = gl_FragCoord.xy - u_glass.xy - hg;\n"
		// (a point about the glass's middle, as the picture's texture counts it)
		"    vec2 toPic = u_glass.xy + hg - u_pic.xy;\n"
		"    vec2 po = gl_FragCoord.xy - u_outer.xy - 0.5 * u_outer.zw;\n"
		"    float sdc = box(po, 0.5 * u_outer.zw, u_outerEdge.x);\n"
		// (cut corners: past the cut's line too; the rows go up, the top ones first)
		"    vec2 cut = (po.y > 0.0) ? u_cham.xy : u_cham.zw;\n"
		"    if (cut.x > 0.0) sdc = max(sdc, dot(abs(po) - 0.5 * u_outer.zw + vec2(0.0, cut.y), normalize(cut.yx)));\n"
		"    float sh = clamp(1.0 - sdc / u_outerEdge.y, 0.0, 1.0);\n"
		"    col = col * (1.0 - 0.65 * sh * sh) + glow;\n"
		// The slope lies between two round-cornered edges, the opening's and its own outer
		// one. Across it (along: 0 at the opening, 1 at the outer edge) the corner's
		// centre moves from the one's to the other's (qn: this point from that centre):
		// past it both ways the two faces turn into each other, short of it a point
		// belongs to its side's face. So the faces meet over the corner as the edges do.
		// (the opening bends with the glass, the slope's outer edge stays straight)
		"    vec2 pcW = bend(pc, hg);\n"
		"    float dIn = box(pcW, hg + u_bz.x, u_bz.z);\n"
		// (a slope wider on some sides: its outer edge's box that much bigger, its middle moved)
		"    vec2 oc = 0.5 * vec2(u_sides.y - u_sides.x, u_sides.z - u_sides.w);\n"
		"    vec2 oh = hg + u_bz.x + u_bz.y + 0.5 * vec2(u_sides.x + u_sides.y, u_sides.z + u_sides.w);\n"
		"    float dOut = box(pc - oc, oh, u_bz.w);\n"
		"    float along = clamp(dIn / max(dIn - dOut, 0.001), 0.0, 1.0);\n"
		"    vec2 qn = mix(abs(pcW) - (hg + u_bz.x - u_bz.z), abs(pc - oc) - (oh - u_bz.w), along);\n"
		// Each of the slope's four faces is a mirror of its own, set along its edge of the
		// glass: a side face shows the picture across it at the same height, the top and
		// the bottom one at the same place across - where the glass is bent, along the
		// bent edge. Where two faces meet they run into each other, blurred.
		// The picture's light, three ways (u_glow has mipmaps): as that mirror shows
		// it, sharper by the glass; spread wide; and the whole picture's mean
		"    vec2 qm = abs(pcW) - hg;\n"
		// (which face: by the corner the slope turns about here - its centre and radius go
		// from the opening's to the outer edge's across it, so the faces run into each
		// other over the arc that is there, wide where the radius is; over a pixel at
		// the least, for a corner that is sharp)
		// (short of that centre both ways the nearer side is the face: the two are
		// measured from where the further one is 0)
		"    vec2 qa = max(qn - min(max(qn.x, qn.y), 0.0) + 1.0, vec2(0.0));\n"
		"    float sideFace = (qa.x * qa.x) / max(dot(qa, qa), 0.0001);\n"
		"    float soft = 1.0 - abs(2.0 * sideFace - 1.0);\n"
		"    vec2 sg = vec2((pc.x < 0.0) ? -1.0 : 1.0, (pc.y < 0.0) ? -1.0 : 1.0);\n"
		"    vec2 past = max(qm - u_bz.x, vec2(0.0));\n"
		// A face shows the picture straight on, as its continuation - a side face at the
		// same height, the top and the bottom at the same place across; no perspective
		// (the user's 1084S, and his word). Past the picture's end it shows none of it:
		// no edge row drawn out
		// (not to black there: the next face's own light comes round the corner)
		"    float fade = max(0.7 * u_bz.y, 2.0);\n"
		"    float seeS = seen(abs(pcW.y) - hg.y, fade);\n"
		"    float seeT = seen(abs(pcW.x) - hg.x, fade);\n"
		"    vec2 inS = vec2(sg.x * (hg.x - past.x * 1.8), clamp(pcW.y, -hg.y, hg.y));\n"
		"    vec2 inT = vec2(clamp(pcW.x, -hg.x, hg.x), sg.y * (hg.y - past.y * 1.8));\n"
		// The mirror's blur, as a real 1084S has it: the edges softer with the distance from the
		// glass (s, in dots), and more and more of the light a haze, scattered wide. The haze
		// fades a stripe evenly: a wide blur alone eats it into a wedge. u_blur: 1 as the 1084S,
		// 0 a mirror. u_glow has some 4 dots of blur of its own. A corner takes the wider of its
		// blur and this one, not both: that would be nearly the whole picture's mean
		"    float s = max(0.7 + 3.3 * u_blur * along, u_least);\n"
		"    float haze = 1.0 - pow(1.0 - 0.85 * along, u_blur);\n"
		"    float lod = max(0.5 * log2(max(s * s - 16.0, 1.0)), 2.0 * soft);\n"
		// Over a round corner the mirror turns with the slope: a point looks in from the
		// glass's corner its own way, between the two faces' (on a face: that face's).
		// It shows what the faces show where the turn starts, or the corner is a streak
		// (sideFace may come out a hair past 1: no root of what is under 0)
		"    float face = clamp(sideFace, 0.0, 1.0);\n"
		"    vec2 way = sqrt(vec2(face, 1.0 - face));\n"
		"    vec2 inD = sg * (min(abs(pcW), hg) - 1.8 * mix(past.y, past.x, face) * way);\n"
		"    float seeD = seen(mix(u_bz.x - u_bz.z, u_bz.x + u_bz.y - u_bz.w, along), fade);\n"
		"    float see = mix(mix(seeT, seeS, sideFace), seeD, soft);\n"
		"    vec2 at = (unbend(inD, hg) + toPic) / u_pic.zw;\n"
		// Under 4 dots of blur: the sharp copy's, up to 2.4, with the blurred one's 4 mixed in for
		// the rest (w: by the variance, 10.24 = 4 * 4 - 2.4 * 2.4); a corner is the blurred copy's
		"    vec3 direct = vec3(0.0);\n"
		"    if ((u_reflect > 0.0) && (dOut < 0.5) && (dIn > -0.5)) {\n"
		"        float n = min(s, 2.4);\n"
		"        float w = max(soft * soft * (3.0 - 2.0 * soft), clamp((s * s - n * n) / 10.24, 0.0, 1.0));\n"
		// (past the picture, a glass wider than it: no sharp streaks of its edge dots)
		"        vec2 gone = (abs(at - 0.5) - 0.5) * vec2(textureSize(u_sharp, 0));\n"
		"        w = max(w, clamp(0.5 * max(gone.x, gone.y), 0.0, 1.0));\n"
		"        if (w > 0.0) direct = lin(textureLod(u_glow, at, lod).rgb);\n"
		"        if (w < 0.98) direct = mix(crisp(at, n, sideFace > 0.5), direct, w);\n"
		"        if (haze > 0.0) direct = mix(direct, scattered(at), haze);\n"
		"    }\n"
		"    direct *= see;\n"
		"    vec3 spread = mix(lin(textureLod(u_glow, (unbend(vec2(inT.x, sg.y * hg.y), hg) + toPic) / u_pic.zw, 4.0).rgb),\n"
		"        lin(textureLod(u_glow, (unbend(vec2(sg.x * hg.x, inS.y), hg) + toPic) / u_pic.zw, 4.0).rgb), sideFace);\n"
		"    vec3 mean = lin(textureLod(u_glow, vec2(0.5), 16.0).rgb);\n"
		"    float crease = 1.0 - 0.15 * soft;\n"
		// plastic is not even: a grain that stays where it is
		"    float grain = 1.0 + 0.05 * (fract(sin(dot(floor(gl_FragCoord.xy), vec2(12.9898, 78.233))) * 43758.5453) - 0.5);\n"
		"    if (ft.a > 0.0) {\n"
		"        vec3 fl = lin(ft.rgb / ft.a) * grain;\n"
		"        float far = max(dOut, 0.0);\n"
		"        fl += fl * u_reflect * (1.5 * spread * exp(-far / (0.10 * u_pic.w)) + 0.4 * mean);\n"
		"        col = mix(col, fl, ft.a);\n"
		"    }\n"
		"    float cs = inside(dOut);\n"
		"    if (cs > 0.0) {\n"
		"        float side = mix((pc.x > 0.0) ? u_shade.w : u_shade.y, (pc.y > 0.0) ? u_shade.x : u_shade.z, 1.0 - sideFace);\n"
		"        vec3 base = u_slopeCol * side * grain;\n"
		// the lip by the opening catches the most
		"        float lip = 1.0 - smoothstep(0.0, 0.18, along);\n"
		"        vec3 sl = base * (1.0 + u_reflect * (2.0 * spread + 0.8 * mean))\n"
		"            + u_reflect * crease * direct * (0.55 - 0.35 * along + 0.35 * lip)\n"
		"            + u_reflect * 0.10 * spread;\n"
		// The round edge into the face, over u_edge: lit from the top left, in shadow away from
		// it; it faces the viewer, so the picture only lights its plastic, not mirrored in it
		"        if (u_edge > 0.0) {\n"
		"            float turn = smoothstep(-u_edge, 0.0, dOut);\n"
		"            vec2 inward = -sg * way;\n"
		"            float lit = dot(inward, vec2(-0.7071, 0.7071));\n"
		"            float crest = 4.0 * turn * (1.0 - turn);\n"
		"            vec3 over = mix(sl, col, turn);\n"
		"            over += crest * crest * (max(lit, 0.0) * (0.03 + 0.3 * col) + u_reflect * 0.6 * (1.0 - turn) * spread * over);\n"
		"            over *= 1.0 - 0.45 * crest * max(-lit, 0.0);\n"
		"            sl = over;\n"
		"        }\n"
		"        col = mix(col, sl, cs);\n"
		"    }\n"
		// in the opening: the picture, the fill behind it in a wider glass, black for the rim
		// (each by its share of the pixel, once: no dark line where no rim is)
		"    col *= 1.0 - inside(dIn);\n"
		"    if (u_inside != 0) col += (glassIn - shown) * lin(c);\n"
		// (the shader cut its own round corners and left their share; the glass's edge is cut here)
		"    if (shown > 0.0) col += lin(texelFetch(u_seen, ivec2(gl_FragCoord.xy), 0).rgb) * (shown / cover);\n"
		"    fragColor = vec4(enc(col), 1.0);\n"
		"}\n";
}

// aroundDrawBody()'s textures, by unit
const int AROUND_TEX = 7;
const char* const aroundTex[AROUND_TEX] = {"u_seen", "u_src", "u_face", "u_glow", "u_backTex", "u_sharp", "u_half"};

} // anonymous namespace

QVector<QRect> fill_bars(const QRect& pic, const QSize& view, const QRect* clip) {
	const int px = pic.x();
	const int py = pic.y();
	const int pw = pic.width();
	const int ph = pic.height();
	const int vw = view.width();
	const int vh = view.height();
	QVector<QRect> bars;
	bars << QRect(0, 0, px, vh) << QRect(px + pw, 0, vw - px - pw, vh)
		<< QRect(px, 0, pw, py) << QRect(px, py + ph, pw, vh - py - ph);
	if (clip) for (QRect& b : bars) b &= *clip;
	return bars;
}

void fill_letterbox(const QSize& pic, const QRect& room, bool up, GLfloat cover[4], GLfloat paper[4]) {
	const Video* vid = conf.zx->vid;
	const int pw = pic.width();
	const int ph = pic.height();
	cover[0] = cover[1] = cover[2] = cover[3] = 0;
	paper[0] = paper[1] = 0;
	paper[2] = paper[3] = 1;
	if ((conf.vid.sideFill != SFILL_LETTERBOX) || (vid->vsze.x <= 0) || (vid->vsze.y <= 0) || (pw <= 0) || (ph <= 0)) return;
	QRect scr = vid_paper(vid) & QRect(0, 0, vid->vsze.x, vid->vsze.y);
	if (scr.isEmpty()) scr = QRect(0, 0, vid->vsze.x, vid->vsze.y);
	paper[0] = GLfloat(scr.x()) / vid->vsze.x;
	paper[1] = GLfloat(up ? (vid->vsze.y - scr.y() - scr.height()) : scr.y()) / vid->vsze.y;
	paper[2] = GLfloat(scr.width()) / vid->vsze.x;
	paper[3] = GLfloat(scr.height()) / vid->vsze.y;
	const double sw = paper[2] * pw;
	const double sh = paper[3] * ph;
	const double k = std::max(room.width() / sw, room.height() / sh);
	cover[2] = GLfloat(sw * k);
	cover[3] = GLfloat(sh * k);
	cover[0] = GLfloat(room.x() + (room.width() - sw * k) / 2);
	cover[1] = GLfloat(room.y() + (room.height() - sh * k) / 2);
}

// a context made (again): nothing of the old one's is there to delete
void MainWin::initAround() {
	aroundDraw.forget();
	aroundState = 0;
	seen = xSoftTex();
	aroundSoft = xSoftTex();
	bezelSoft = xSoftTex();
	bezelSharp = xSoftTex();
	faceTex = 0;
	faceKey.clear();
	backTex = 0;
	backKey.clear();
	aroundOk = false;
}

// programToo: the window is closing; otherwise only the textures go (the stage is not drawing)
void MainWin::dropAround(bool programToo) {
	if (programToo) aroundDraw.destroy();
	dropTex(faceTex, faceKey);
	dropTex(backTex, backKey);
	chain.softDrop(seen);
	chain.softDrop(aroundSoft);
	chain.softDrop(bezelSoft);
	chain.softDrop(bezelSharp);
	backPicKey.clear();
	backPic = QImage();
	aroundOk = false;
	if (programToo) aroundState = 0;
}

// the program, from the cache or compiled, the first time it is to draw
bool MainWin::aroundPrograms() {
	if (aroundState) return aroundState > 0;
	aroundState = -1;
	chain.builtin(aroundDraw, xshd_compose(xshd_full_vertex()), xshd_compose(aroundDrawBody()));
	if (aroundDraw.ready()) aroundState = 1;
	return aroundState > 0;
}

// The texture the picture is drawn into, the window's size: the picture stands in it
// where it stands in the window, so a shader sees the numbers it sees there.
bool MainWin::seenTarget(const QSize& view) {
	if (seen.levels.empty()) seen.levels.resize(1);
	xSoftTex::Level& l = seen.levels[0];
	const bool ok = chain.softLevel(l, view, GL_RGBA8);
	glBindFramebuffer(GL_FRAMEBUFFER, glw->defaultFramebufferObject());
	glBindTexture(GL_TEXTURE_2D, 0);
	if (!ok) {
		// (its names go with it: nothing is kept that seen.tex does not tell of)
		xlog(XLG_GL, XLL_WARN, "side fill: the picture's framebuffer is incomplete");
		chain.softDrop(seen);
		return false;
	}
	seen.tex = l.tex;
	return true;
}

// The cabinet's skin read when the choice changes, and what it takes beside the picture
// told to the fit; true: that changed, and the picture's place with it. Called before
// the picture is placed (updateWindow, fillPreview, a paint's top).
// No cabinet, and no room for one, with an old one-pass shader file (it keeps the fill it
// had), with a skin that is not there or does not read - the config keeps its name - or
// when the program that draws it did not build.
bool MainWin::bezelSync() {
	const bool old = (!conf.vid.shader.empty() && chain.legacyFile()) || (aroundState < 0);
	const QString name = old ? QString() : QString::fromStdString(conf.vid.bezel);
	const int serial = bezel_skins_serial();
	const int tried = bezel_overlay_try_serial();
	const QString key = QString("%1|%2|%3|%4|%5|%6").arg(name).arg(conf.vid.bezelDepth).arg(conf.vid.bezelInside ? 1 : 0).arg(conf.vid.bezelRing)
		.arg(serial).arg(tried);
	if (key == bezelKey) return false;
	bezelKey = key;
	QRect place;
	if ((name == bezelName) && (serial == bezelSerial) && bezelSkin.overlay() && bezel_overlay_tried(name, &place)) {
		// a place tried on: only its rectangle moves, the skin is not read again
		bezelTried = tried;
		bezelSkin.placeScreen(place);
	} else if ((name != bezelName) || (serial != bezelSerial) || (tried != bezelTried)) {
		// (an overlay added, placed or removed, its tries over: read again)
		bezelName = name;
		bezelSerial = serial;
		bezelTried = tried;
		bezelSkin = xBezelSkin();
		QString err;
		if (!name.isEmpty() && !bezelSkin.load(name, &err)) {
			xlog(XLG_GL, XLL_WARN, "%s", err.toLocal8Bit().constData());
			bezelSkin = xBezelSkin();
		}
		faceKey.clear();
	}
	bezelOn = !bezelSkin.name.isEmpty();
	if (!overlayOn()) {
		// (none on: its picture is not kept)
		overlayScaled = QImage();
		overlayScaledKey.clear();
		bezel_overlay_forget();
	}
	vid_set_bezel_overlay(overlayOn());
	vid_set_bezel_glass(bezelOn ? bezelSkin.glassAspect : 0.0);
	if (!bezelOn) {
		vid_set_bezel_margins(0, 0, 0, 0);
	} else if (overlayOn()) {
		// its picture round the screen's rectangle, the glass of that rectangle's shape
		const QRect& r = bezelSkin.overlayScreen;
		const QSize sz = bezelSkin.overlayImage.size();
		const double h = r.height();
		vid_set_bezel_margins(r.x() / h, (sz.width() - r.x() - r.width()) / h, r.y() / h, (sz.height() - r.y() - r.height()) / h);
	} else {
		// rim, slope (as bezel_geom draws it), face, a little behind; its feet below - none of the last two with Full width
		double side[4];
		for (int i = 0; i < 4; i++)
			side[i] = (conf.vid.bezelRing + conf.vid.bezelDepth * bezelSkin.slopeK[i]) / 10.0 + (conf.vid.bezelInside ? 0.0 : 1.5);
		const double foot = conf.vid.bezelInside ? 0.0 : bezelSkin.foot;
		vid_set_bezel_margins((side[0] + bezelSkin.faceLeft) / 100.0, (side[1] + bezelSkin.faceRight) / 100.0,
			(side[2] + bezelSkin.faceTop) / 100.0, (side[3] + bezelSkin.faceBottom + foot) / 100.0);
	}
	return true;
}

// The cabinet's glass, device pixels from the bottom left: the picture's place, or what the
// cabinet's margins leave of the window when the side fill goes inside it
// (conf.vid.bezelInside) - wider than the picture, or a part of a dot short of it - or the
// glass of a skin's shape, a picture's top and bottom past it (a skin's glassAspect)
QRect MainWin::glassRect(const QRect& pic) {
	if (!bezelOn || (std::fabs(widgetDpr(this) - drawDpr) > 1e-9)) return pic;
	const QRect g(drawGX, drawGY, drawGW, drawGH);
	if (!vid_bezel_inside()) return ((drawGH < drawPH) && pic.contains(g)) ? g : pic;
	// (the picture is over the glass by a dot and a logical pixel at the most: else it is not its glass)
	const int over = int(std::ceil(pic.height() / double(std::max(conf.zx->vid->vsze.y, 1)) + drawDpr)) + 1;
	return g.adjusted(-over, -over, over, over).contains(pic) ? g : pic;
}

// How far in from the picture's edge the slope's mirror looks, in dots: what the glass hides
// of the picture, the glass's bend, the mirror's step over the widest slope, the filter's reach.
// By aroundDrawBody()'s step, 1.8 pixels a pixel of the slope: 1.8 here is that, 1.4 half the
// glass's bend and 1.8 of that half (0.5 * (1 + 1.8))
int MainWin::mirrorDepth(const QRect& pic) {
	const QRect glass = glassRect(pic);
	const QPointF bend = glassBend(pic.height());
	const xBezelGeom& g = bezelGeom;
	const Video* vid = conf.zx->vid;
	const double x = std::max({glass.left() - pic.left(), pic.right() - glass.right(), 0}) + 1.4 * glass.width() * std::fabs(bend.x())
		+ 1.8 * (g.ring + g.slope + std::max(g.extra[0], g.extra[1]));
	const double y = std::max({glass.top() - pic.top(), pic.bottom() - glass.bottom(), 0}) + 1.4 * glass.height() * std::fabs(bend.y())
		+ 1.8 * (g.ring + g.slope + std::max(g.extra[2], g.extra[3]));
	return 5 + int(std::max(x * vid->vsze.x / std::max(pic.width(), 1), y * vid->vsze.y / std::max(pic.height(), 1)));
}

// The cabinet's face as a texture the window's size, drawn again when the window, the
// glass's place, the skin or its width changed.
void MainWin::bezelFace(const QRect& pic, const QSize& view) {
	// a skin's tally lamp lit while a video records; not when the window itself is recorded, as the signs
	const bool onAir = bezelSkin.onAir && vrec_wants_frames();
	const QRect glass = glassRect(pic);
	// (the look's own round corners are the glass's while the glass is not wider than the picture)
	const double rad = pic.contains(glass) ? glassRadius(pic) : 0.0;
	if (overlayOn()) {
		overlayFace(glass, rad, view);
		return;
	}
	const double unit = ((std::fabs(widgetDpr(this) - drawDpr) < 1e-9) && (drawUnit > 0.0)) ? drawUnit : pic.height() / 100.0;
	bezelGeom = bezel_geom(bezelSkin, glass, unit, rad, conf.vid.bezelRing, conf.vid.bezelDepth, conf.vid.bezelGlass, conf.vid.bezelSlope);
	bezelGeom.outerRad = conf.vid.bezelCorner / 10.0 * unit;		// the user's, not the skin's
	if (conf.vid.bezelInside) {
		// the cabinet is the whole window: nothing shows past it, whatever a pixel's rounding leaves
		bezelGeom.outer = bezelGeom.outer.united(QRectF(0, 0, view.width(), view.height()));
		bezelGeom.outerRad = 0;
		bezelGeom.flush = true;
	}
	const QString key = QString("%1|%2,%3,%4,%5|%6x%7|%8|%9|%10|%11").arg(bezelSkin.name).arg(glass.x()).arg(glass.y())
		.arg(glass.width()).arg(glass.height()).arg(view.width()).arg(view.height()).arg(conf.vid.bezelDepth).arg(rad).arg(unit)
		.arg(conf.vid.bezelInside ? 1 : 0) + QString("|%1|%2|%3|%4").arg(conf.vid.bezelCorner).arg(conf.vid.bezelGlass).arg(conf.vid.bezelSlope).arg(conf.vid.bezelRing)
		+ bezelSkin.face1().name()		// (a face in the window's color follows the style)
		+ (conf.vid.bezelDark ? "|dark" : "") + (onAir ? "|air" : "");
	if (faceTex && (key == faceKey)) return;
	putTex(faceTex, bezel_face(bezelSkin, bezelGeom, unit, view, conf.vid.bezelDark, onAir), GL_CLAMP_TO_EDGE);
	faceKey = key;
}

// An overlay's picture as the face: scaled so its screen's rectangle is the glass, at whole
// pixels - one resampling, the screen's edges on the glass's (a picture wider than the
// rectangle's shape: by the height, the rectangle in the glass's middle)
void MainWin::overlayFace(const QRect& glass, double rad, const QSize& view) {
	bezelGeom = xBezelGeom();
	bezelGeom.glassRad = rad;
	const QImage& png = bezelSkin.overlayImage;
	const QRect& r = bezelSkin.overlayScreen;
	const QString key = QString("overlay|%1|%2|%3,%4,%5,%6|%7,%8,%9,%10|%11x%12").arg(bezelSkin.name).arg(png.cacheKey())
		.arg(r.x()).arg(r.y()).arg(r.width()).arg(r.height()).arg(glass.x()).arg(glass.y()).arg(glass.width()).arg(glass.height())
		.arg(view.width()).arg(view.height()) + (bezelSkin.overlayCut ? "|cut" : "");
	if (faceTex && (key == faceKey)) return;
	const double ky = glass.height() / double(r.height());
	// (the glass is the rectangle's shape to a pixel's rounding: its width too)
	const bool shape = std::fabs(glass.width() - r.width() * ky) <= 2.0;
	const double kx = shape ? glass.width() / double(r.width()) : ky;
	// made that size by averaging (a 4K picture in a small window), then where its rectangle
	// lands on the glass, rounded; QPainter's rows go down
	const QSize fit(std::max(1, int(std::lround(png.width() * kx))), std::max(1, int(std::lround(png.height() * ky))));
	const double fx = fit.width() / double(png.width());
	const double fy = fit.height() / double(png.height());
	const double left = shape ? glass.x() : glass.x() + (glass.width() - r.width() * fx) / 2.0;
	const QPoint at(int(std::lround(left - r.x() * fx)), int(std::lround(view.height() - glass.y() - glass.height() - r.y() * fy)));
	// Only the part of it the window shows (and a window's pixel round it, for the averaging)
	// is made that size: a picture far bigger than the window - a small hole, a big zoom - is
	// never resampled whole. Its columns and rows as they are in the whole one so scaled
	const int mx = 1 + int(std::ceil(1.0 / fx));
	const int my = 1 + int(std::ceil(1.0 / fy));
	const QRect part = QRect(QPoint(int(std::floor(-at.x() / fx)) - mx, int(std::floor(-at.y() / fy)) - my),
		QPoint(int(std::ceil((view.width() - at.x()) / fx)) + mx, int(std::ceil((view.height() - at.y()) / fy)) + my)).intersected(png.rect());
	const int x0 = int(std::lround(part.x() * fx));
	const int y0 = int(std::lround(part.y() * fy));
	const QSize psz(std::max(1, int(std::lround((part.x() + part.width()) * fx)) - x0), std::max(1, int(std::lround((part.y() + part.height()) * fy)) - y0));
	const QString sized = QString("%1|%2,%3,%4,%5|%6x%7").arg(png.cacheKey()).arg(part.x()).arg(part.y()).arg(part.width()).arg(part.height())
		.arg(psz.width()).arg(psz.height());
	if (part.isEmpty()) {
		overlayScaled = QImage();
		overlayScaledKey.clear();
	} else if (sized != overlayScaledKey) {
		const QImage cut = (part == png.rect()) ? png : png.copy(part);
		const QImage sc = (psz == cut.size()) ? cut : cut.scaled(psz, Qt::IgnoreAspectRatio, Qt::SmoothTransformation);
		// (rows up, as the texture's)
#if QT_VERSION >= QT_VERSION_CHECK(6, 9, 0)
		overlayScaled = sc.flipped(Qt::Vertical);
#else
		overlayScaled = sc.mirrored();
#endif
		overlayScaledKey = sized;
	}
	QImage img(view, QImage::Format_RGBA8888_Premultiplied);
	img.fill(Qt::transparent);
	{
		QPainter p(&img);
		// (rows up: a place down from the top is the window's height less it)
		if (!overlayScaled.isNull()) p.drawImage(QPoint(at.x() + x0, view.height() - at.y() - y0 - psz.height()), overlayScaled);
		if (bezelSkin.overlayCut) {
			// no hole in it there: the screen shows through all the same
			p.setCompositionMode(QPainter::CompositionMode_Clear);
			p.fillRect(QRectF(at.x() + r.x() * fx, view.height() - at.y() - (r.y() + r.height()) * fy, r.width() * fx, r.height() * fy), Qt::transparent);
		}
	}
	putTex(faceTex, img, GL_CLAMP_TO_EDGE);
	faceKey = key;
}

void MainWin::dropTex(GLuint& tex, QString& key) {
	if (tex) glDeleteTextures(1, &tex);
	tex = 0;
	key.clear();
}

// an RGBA8888 picture into it, made if it is not there yet; its pixels as they are (nearest)
void MainWin::putTex(GLuint& tex, const QImage& img, GLint wrap) {
	if (!tex) glGenTextures(1, &tex);
	glBindTexture(GL_TEXTURE_2D, tex);
	glTexParameteri(GL_TEXTURE_2D, GL_TEXTURE_MAG_FILTER, GL_NEAREST);
	glTexParameteri(GL_TEXTURE_2D, GL_TEXTURE_MIN_FILTER, GL_NEAREST);
	glTexParameteri(GL_TEXTURE_2D, GL_TEXTURE_WRAP_S, wrap);
	glTexParameteri(GL_TEXTURE_2D, GL_TEXTURE_WRAP_T, wrap);
	glPixelStorei(GL_UNPACK_ALIGNMENT, 4);
	glTexImage2D(GL_TEXTURE_2D, 0, GL_RGBA8, img.width(), img.height(), 0, GL_RGBA, GL_UNSIGNED_BYTE, img.constBits());
	glBindTexture(GL_TEXTURE_2D, 0);
}

// behind the cabinet: carbon (cells 1/135 of the height), the hexagons or a picture; carbon if not there
void MainWin::bezelBackdrop(const QSize& view) {
	const int back = conf.vid.bezelBackdrop;
	if ((back <= BEZEL_BACK_NONE) || (back >= BEZEL_BACK_COUNT) || vid_bezel_inside()) {
		dropTex(backTex, backKey);
		return;
	}
	backRainbow = (back == BEZEL_BACK_HEX_RAINBOW);
	backRun = backRainbow || (back == BEZEL_BACK_HEX_LIT);
	const bool hex = backRun || (back == BEZEL_BACK_HEX);
	const QColor color = bezelSkin.backdrop();
	const int cell = std::max(3, int(std::lround(view.height() / 135.0)));
	const int serial = bezel_backdrop_serial();
	// (the user's file looked for again when the window or the skin changes, else a second on)
	const QString want = QString("%1|%2|%3x%4|%5|%6").arg(bezelSkin.name, color.name()).arg(view.width()).arg(view.height()).arg(back)
		.arg(serial);
	if (backTex && (want == backWant) && !backLook.hasExpired(1000)) return;
	backWant = want;
	backLook.start();
	const QString file = (back == BEZEL_BACK_PICTURE) ? bezelSkin.backdropFile() : QString();
	const QDateTime time = file.isEmpty() ? QDateTime() : QFileInfo(file).lastModified();
	// a picture by the file (a copy keeps its time: the picks counted too) and the window, the
	// hexagons by the height, the carbon by its cell
	const QString picKey = QString("%1|%2|%3").arg(file, time.toString(Qt::ISODateWithMs)).arg(serial);
	const QString key = hex ? QString("hex|%1").arg(view.height())
		: file.isEmpty() ? QString("carbon|%1|%2").arg(color.name()).arg(cell)
		: QString("%1|%2x%3").arg(picKey).arg(view.width()).arg(view.height());
	if (backTex && (key == backKey)) return;
	QImage img;
	backSheen = false;
	backHex = false;
	if (hex) {
		img = bezel_hex_tile(view.height());
		if (img.isNull()) {
			xlog(XLG_GL, XLL_WARN, "bezel: the hexagons backdrop is not there");
		} else {
			backAt = QRectF(0, 0, img.width(), img.height());
			backHex = true;
		}
	}
	if (!file.isEmpty()) {
		if (picKey != backPicKey) {
			backPicKey = picKey;
			// (one too big to hold is not read)
			QImageReader rd(file);
			const QSize sz = rd.size();
			backPic = (sz.isValid() && (double(sz.width()) * sz.height() <= BEZEL_PIC_MOST)) ? rd.read() : QImage();
		}
		if (backPic.isNull()) {
			xlog(XLG_GL, XLL_WARN, "bezel: the backdrop %s does not read", file.toLocal8Bit().constData());
		} else {
			// its middle that covers the window, then scaled to it
			const double k = std::max(view.width() / double(backPic.width()), view.height() / double(backPic.height()));
			const int w = std::max(1, std::min(backPic.width(), int(std::lround(view.width() / k))));
			const int h = std::max(1, std::min(backPic.height(), int(std::lround(view.height() / k))));
			img = backPic.copy((backPic.width() - w) / 2, (backPic.height() - h) / 2, w, h)
				.scaled(view, Qt::IgnoreAspectRatio, Qt::SmoothTransformation);
			backAt = QRectF(0, 0, view.width(), view.height());
		}
	}
	if (img.isNull()) {
		img = bezel_carbon(color, cell);
		backAt = QRectF(0, 0, img.width(), img.height());
		backSheen = true;
	}
	putTex(backTex, img.convertToFormat(QImage::Format_RGBA8888), GL_REPEAT);
	backKey = key;
}

// aroundDraw's uniforms; the program is in use.
// fill: 0 black, 1 the fill's own (Mirror, Letterbox), 2 what u_seen holds there (Stretched Edges)
void MainWin::aroundUniforms(const QRect& pic, const QSize& view, bool only, int fill, bool bezel) {
	const int pw = pic.width();
	const int ph = pic.height();
	const int vw = view.width();
	const int vh = view.height();
	for (int i = 0; i < AROUND_TEX; i++) glUniform1i(aroundDraw.loc(aroundTex[i]), i);
	glUniform4f(aroundDraw.loc("u_pic"), GLfloat(pic.x()), GLfloat(pic.y()), GLfloat(pw), GLfloat(ph));
	glUniform2f(aroundDraw.loc("u_view"), GLfloat(vw), GLfloat(vh));
	// the room the fill is in: the window, or the cabinet's glass when it goes inside
	const QRect glass = glassRect(pic);		// the picture's own place with no cabinet
	const bool inside = !pic.contains(glass);	// wider than the picture somewhere: the fill shows in it
	const QRect room = inside ? glass : QRect(0, 0, vw, vh);
	glUniform4f(aroundDraw.loc("u_room"), GLfloat(room.x()), GLfloat(room.y()), GLfloat(room.width()), GLfloat(room.height()));
	glUniform4f(aroundDraw.loc("u_glass"), GLfloat(glass.x()), GLfloat(glass.y()), GLfloat(glass.width()), GLfloat(glass.height()));
	glUniform1i(aroundDraw.loc("u_inside"), inside ? 1 : 0);
	glUniform1f(aroundDraw.loc("u_dim"), GLfloat(conf.vid.fillDim / 100.0));
	glUniform1f(aroundDraw.loc("u_fade"), GLfloat(conf.vid.fillFade / 100.0));
	// a dot is pw / vsze.x pixels across, and as many down
	const Video* vid = conf.zx->vid;
	glUniform1f(aroundDraw.loc("u_ramp"), GLfloat(conf.vid.fillEdge * pw / (double)std::max(vid->vsze.x, 1)));
	// 100 %: k = 10, the far edge of a bar a third of the picture wide drawn out 4 times
	const bool mirror = (conf.vid.sideFill == SFILL_MIRROR);
	glUniform1f(aroundDraw.loc("u_stretch"), GLfloat(mirror ? conf.vid.fillStretch * 0.1 : 0.0));
	// (the small texture's rows go up, the frame's down)
	GLfloat cover[4];
	GLfloat paper[4];
	fill_letterbox(pic.size(), room, true, cover, paper);
	glUniform4f(aroundDraw.loc("u_cover"), cover[0], cover[1], cover[2], cover[3]);
	glUniform4f(aroundDraw.loc("u_paper"), paper[0], paper[1], paper[2], paper[3]);
	glUniform1i(aroundDraw.loc("u_only"), only ? 1 : 0);
	glUniform1f(aroundDraw.loc("u_rad"), GLfloat(only ? 0.0 : glassRadius(pic)));
	glUniform1i(aroundDraw.loc("u_fill"), fill);
	glUniform1i(aroundDraw.loc("u_bezel"), bezel ? 1 : 0);
	glUniform1i(aroundDraw.loc("u_overlay"), (bezel && overlayOn()) ? 1 : 0);
	if (!bezel) return;
	const xBezelGeom& g = bezelGeom;
	// the mirror steps 1.8 pixels a pixel: at x1 that skips dots, so the least blur is wider there
	glUniform1f(aroundDraw.loc("u_least"), GLfloat(0.9 * std::min(vid->vsze.x, pw) / std::max(pw, 1)));
	// (50: as a real 1084S)
	glUniform1f(aroundDraw.loc("u_blur"), GLfloat(conf.vid.bezelBlur / 50.0));
	glUniform4f(aroundDraw.loc("u_bz"), GLfloat(g.ring), GLfloat(g.slope), GLfloat(g.openRad), GLfloat(g.slopeRad));
	glUniform1f(aroundDraw.loc("u_glassR"), GLfloat(g.glassRad));
	glUniform4f(aroundDraw.loc("u_outer"), GLfloat(g.outer.x()), GLfloat(g.outer.y()), GLfloat(g.outer.width()), GLfloat(g.outer.height()));
	glUniform2f(aroundDraw.loc("u_outerEdge"), GLfloat(g.outerRad), GLfloat(g.shadow));
	const double* cm = g.cham;
	glUniform4f(aroundDraw.loc("u_cham"), GLfloat(g.flush ? 0 : cm[0]), GLfloat(cm[1]), GLfloat(cm[2]), GLfloat(cm[3]));
	// the skin's colors are coded, the shader adds light
	// (in a dark room the slope has as little of the room's light as the face)
	const QColor sc = bezelSkin.slope();
	const double lit = conf.vid.bezelDark ? BEZEL_DARK_LIGHT : 1.0;
	glUniform3f(aroundDraw.loc("u_slopeCol"), GLfloat(std::pow(sc.redF(), 2.2) * lit), GLfloat(std::pow(sc.greenF(), 2.2) * lit),
		GLfloat(std::pow(sc.blueF(), 2.2) * lit));
	// the slope wider than its narrowest side, by side: left, right, top, bottom
	glUniform4f(aroundDraw.loc("u_sides"), GLfloat(g.extra[0]), GLfloat(g.extra[1]), GLfloat(g.extra[2]), GLfloat(g.extra[3]));
	glUniform4f(aroundDraw.loc("u_shade"), GLfloat(bezelSkin.shadeTop), GLfloat(bezelSkin.shadeSide), GLfloat(bezelSkin.shadeBottom),
		GLfloat((bezelSkin.shadeRight >= 0) ? bezelSkin.shadeRight : bezelSkin.shadeSide));
	glUniform1f(aroundDraw.loc("u_reflect"), GLfloat(conf.vid.bezelReflect / 100.0));
	glUniform1f(aroundDraw.loc("u_edge"), GLfloat(g.edge));
	glUniform1i(aroundDraw.loc("u_back"), (backTex && !inside) ? 1 : 0);
	glUniform4f(aroundDraw.loc("u_backAt"), GLfloat(backAt.x()), GLfloat(backAt.y()), GLfloat(backAt.width()), GLfloat(backAt.height()));
	glUniform1f(aroundDraw.loc("u_backLit"), GLfloat(lit));
	glUniform1f(aroundDraw.loc("u_backSheen"), backSheen ? 1.0f : 0.0f);
	// the hexagons' lattice in a tile, in cells' radii (0: not hexagons); their light, its time
	const GLfloat hexW = GLfloat(BEZEL_HEX_CELLS * 1.7320508);
	glUniform2f(aroundDraw.loc("u_backHex"), backHex ? hexW : 0.0f, backHex ? GLfloat(3 * BEZEL_HEX_ROWS) : 0.0f);
	// (beside lights of all colors the channels are gray)
	const QColor light = backRainbow ? QColor(110, 110, 110) : bezel_light_color(conf.vid.bezelLight);
	glUniform3f(aroundDraw.loc("u_hexLight"), GLfloat(std::pow(light.redF(), 2.2)), GLfloat(std::pow(light.greenF(), 2.2)),
		GLfloat(std::pow(light.blueF(), 2.2)));
	glUniform1i(aroundDraw.loc("u_backRun"), !(backHex && backRun) ? 0 : backRainbow ? 2 : 1);
	glUniform1f(aroundDraw.loc("u_backTime"), GLfloat(backClock));
	const QPointF bend = glassBend(ph);
	glUniform2f(aroundDraw.loc("u_bend"), GLfloat(bend.x()), GLfloat(bend.y()));
}

// A bent screen, across and down: the look's CURVE, CURVEX, CURVEY, eased in from 2.5 to 3.5
// pixels a dot. ph: the picture's height, pixels
QPointF MainWin::glassBend(int ph) {
	const float curve = chain.drawnParam("CURVE");
	if ((curve <= 0.0f) || (chainFrame.dots.height() <= 0)) return QPointF();
	const double t = qBound(0.0, ph / double(chainFrame.dots.height()) - 2.5, 1.0);
	const double k = curve * t * t * (3.0 - 2.0 * t);
	return QPointF(k * chain.drawnParam("CURVEX", 1.0f), k * chain.drawnParam("CURVEY", 1.0f));
}

// The radius of the screen's round corners, pixels: a chain's parameter named CORNER is
// that as a share of the picture's shorter side, and its last pass has cut them by it.
// Stretched Edges is drawn on past the picture, with no corners of its own.
double MainWin::glassRadius(const QRect& pic) {
	if (conf.vid.sideFill == SFILL_EDGES) return 0.0;
	return chain.drawnParam("CORNER") * std::min(pic.width(), pic.height());
}

// Brightness and Fade multiplied into the bars drawn already (Stretched Edges)
void MainWin::aroundDim(const QRect* clip) {
	if ((conf.vid.fillDim >= 100) && (conf.vid.fillFade <= 0)) return;
	const QRect pic = chainFrame.pic;
	const QSize view = chainFrame.view;
	glViewport(0, 0, view.width(), view.height());
	glUseProgram(aroundDraw.id());
	aroundUniforms(pic, view, true, 0, false);
	vao.bind();
	glEnable(GL_BLEND);
	glBlendFunc(GL_ZERO, GL_SRC_COLOR);
	glEnable(GL_SCISSOR_TEST);
	for (const QRect& bar : fill_bars(pic, view, clip)) {
		if (bar.isEmpty()) continue;
		glScissor(bar.x(), bar.y(), bar.width(), bar.height());
		glDrawArrays(GL_TRIANGLE_STRIP, 0, 4);
	}
	glDisable(GL_BLEND);
	if (clip) {
		glScissor(clip->x(), clip->y(), clip->width(), clip->height());
	} else {
		glDisable(GL_SCISSOR_TEST);
	}
	vao.release();
	glUseProgram(0);
}

// Stretched Edges into what is bound: the picture and its bars by the look's own shader,
// Brightness and Fade multiplied in. clip: as aroundPaint's; more: the fill's timed
// segment is left open for what the caller draws after
void MainWin::aroundEdges(const QRect* clip, bool more) {
	const QRect pic = chainFrame.pic;
	const QSize view = chainFrame.view;
	const int blk = qBound(0, conf.vid.fillBlur, SFILL_BLUR_MAX);
	if (blk <= 0) {
		// the picture and the bars are one draw (and no blurred copies are kept for it)
		if (!clip) chain.softRelease();
		drawPicture(true);
		chain.segBegin(xShaderChain::SEG_FILL);
	} else {
		// the same quad twice, so the pattern has no seam: the picture as it is,
		// the bars from the shader's textures blurred
		glEnable(GL_SCISSOR_TEST);
		QVector<QRect> cut;
		cut << (clip ? (pic & *clip) : pic);
		drawPicture(true, false, &cut);
		chain.segBegin(xShaderChain::SEG_FILL);
		if (!clip) chain.softInputs(chainFrame, blk);
		cut = fill_bars(pic, view, clip);
		drawPicture(true, true, &cut);
		if (clip) {
			glScissor(clip->x(), clip->y(), clip->width(), clip->height());
		} else {
			glDisable(GL_SCISSOR_TEST);
		}
	}
	aroundDim(clip);
	if (!more) chain.segEnd();
}

// a light runs behind the cabinet of the last paint
bool MainWin::backLightOn() const {
	return bezelOn && aroundOk && backTex && backHex && backRun;
}

// the running light on by the time between paints, a hold not counted (wrapped: a float's step)
void MainWin::backStep() {
	if (backHold >= 0) {
		backClock = backHold;
	} else if (backLightOn()) {
		const qint64 ns = backTick.isValid() ? backTick.nsecsElapsed() : 0;
		backTick.start();
		backClock = std::fmod(backClock + std::min<qint64>(ns, 100000000) / 1e9, 4096.0);
	} else {
		backTick.invalidate();
	}
}

// (a pause, a rewind and the file menu paint as often as x1 does)
bool MainWin::backLightDue() const {
	return (conf.emu.speed < 1.0) && !conf.emu.pause && !conf.emu.fast && backLightOn() && (backHold < 0)
		&& !rewind_active() && !bootmenu_on();
}

// Slow motion, each frame painted as it comes: too few for the light, so it is painted between
// them too, as often as at x1. Counted from the frame: the last is a whole step before the next one
void MainWin::backPlan() {
	backTmr.stop();
	if (!backLightDue()) return;
	const double step = conf.zx->vid->nsPerFrame;
	const double gone = paceClockNs() - backFrom;
	const int turn = int(std::lround(gone / step)) + 1;	// a late one is left out
	if (turn >= int(std::lround(1.0 / conf.emu.speed))) return;
	backTmr.start(std::max(0, int(std::lround((turn * step - gone) / 1e6))));
}

void MainWin::backPresent() {
	if (!backLightDue()) return;
	const QWindow* win = frame->windowHandle();
	// (a new size or look waits for the next frame, and so does the light)
	if (win && win->isExposed() && !refit && !chain.pending()) {
		backOwed = true;
		paintNow();
		backOwed = false;
	}
	backPlan();
}

// The last frame again with the light moved on: its look is not run, so no afterglow or mix goes on
void MainWin::backPaint() {
	QPainter pnt(glw->canvas());
	pnt.beginNativePainting();
	backStep();
	const QRect all(QPoint(0, 0), chainFrame.view);
	aroundPaint(&all);
	glFlush();
	pnt.endNativePainting();
	paintTop(pnt, true);
}

// The picture and what is around it. clip: drawn again from what the paint left - a part of the
// window the caller has scissored to (the slot under REC), or all of it, no scissor (backPaint)
void MainWin::aroundPaint(const QRect* clip) {
	const QRect pic = chainFrame.pic;
	const QSize view = chainFrame.view;
	if (!chainFrame.cur.tex || pic.isEmpty() || view.isEmpty()) return;
	const bool bezel = bezelOn;
	// (an overlay reflects nothing)
	const bool reflects = bezel && !overlayOn() && (conf.vid.bezelReflect > 0);
	const bool edges = (conf.vid.sideFill == SFILL_EDGES);
	const bool own = (conf.vid.sideFill == SFILL_MIRROR) || (conf.vid.sideFill == SFILL_LETTERBOX);
	if (edges && !bezel) {
		// nothing lies over the screen and its bars: straight into the window
		// (...and what another fill or a cabinet kept goes)
		if (!clip && (seen.tex || faceTex || backTex)) dropAround(false);
		aroundEdges(clip, false);
		aroundOk = true;
		return;
	}
	if (!clip) {
		aroundOk = false;
		if (!seenTarget(view)) {
			drawPicture();		// no target: the picture alone, as with no fill
			return;
		}
		// what this fill and this cabinet do not use goes: the other fill's small
		// copy, Stretched Edges' blurred ones, a cabinet's face and its light
		if (!edges) chain.softRelease();
		if (!own) chain.softDrop(aroundSoft);
		if (!reflects) {
			chain.softDrop(bezelSoft);
			chain.softDrop(bezelSharp);
		}
		if (!bezel) {
			dropTex(faceTex, faceKey);
			dropTex(backTex, backKey);
		}
		glBindFramebuffer(GL_FRAMEBUFFER, seen.levels[0].fbo);
		if (edges) aroundEdges(nullptr, true);
		else drawPicture();
		glBindFramebuffer(GL_FRAMEBUFFER, glw->defaultFramebufferObject());
		chain.segBegin(xShaderChain::SEG_FILL);
		const Video* vid = conf.zx->vid;
		const QRect from = pic & QRect(QPoint(0, 0), view);
		aroundOk = true;
		if (own) {
			// the blur is 2 texels: 2 * dots a texel
			const int per = qBound(SFILL_BLUR_LOW, conf.vid.fillBlur, SFILL_BLUR_MAX);
			const QSize sz((vid->vsze.x + per - 1) / per, (vid->vsze.y + per - 1) / per);
			const GLint wrap = (conf.vid.sideFill == SFILL_MIRROR) ? GL_MIRRORED_REPEAT : GL_CLAMP_TO_EDGE;
			aroundOk = chain.soften(aroundSoft, seen.tex, from, sz, GL_RGBA8, wrap, 2.2f, xShaderChain::SOFT_BLUR);
		}
		if (bezel && aroundOk) {
			bezelFace(pic, view);		// first: it sets bezelGeom, which mirrorDepth() reads
			if (reflects) {
				// the reflection's own copy: the fill's follows the fill's Blur
				const QSize sz((vid->vsze.x + 1) / 2, (vid->vsze.y + 1) / 2);
				const QSize dots(vid->vsze.x, vid->vsze.y);
				const int rim = mirrorDepth(pic);
				// sharp by the glass, and the blurred one out of it: the big picture is read once
				aroundOk = chain.soften(bezelSharp, seen.tex, from, dots, GL_RGBA8, GL_CLAMP_TO_EDGE, 2.2f, xShaderChain::SOFT_SHRINK, rim)
					&& chain.soften(bezelSoft, bezelSharp.tex, QRect(QPoint(0, 0), bezelSharp.size), sz, GL_RGBA8, GL_CLAMP_TO_EDGE, 2.2f, xShaderChain::SOFT_KEEP);
				if (aroundOk) {
					// wider and wider copies of it, down to the whole picture's mean
					glBindTexture(GL_TEXTURE_2D, bezelSoft.tex);
					glTexParameteri(GL_TEXTURE_2D, GL_TEXTURE_MIN_FILTER, GL_LINEAR_MIPMAP_LINEAR);
					glGenerateMipmap(GL_TEXTURE_2D);
					glBindTexture(GL_TEXTURE_2D, 0);
				}
			}
			bezelBackdrop(view);
		}
		backStep();
	}
	if (!aroundOk) {
		// the picture is in its texture, not in the window: put there by the old way
		chain.segEnd();
		drawPicture();
		return;
	}
	glDisable(GL_BLEND);
	glViewport(0, 0, view.width(), view.height());
	glUseProgram(aroundDraw.id());
	aroundUniforms(pic, view, false, own ? 1 : (edges ? 2 : 0), bezel);
	// (by aroundTex; where one is not there the picture stands in: what is read of it does not count)
	const GLuint tex[AROUND_TEX] = {seen.tex, own ? aroundSoft.tex : 0, bezel ? faceTex : 0, bezelSoft.tex, bezel ? backTex : 0,
		bezelSharp.tex, bezelSoft.plain};
	for (int i = AROUND_TEX - 1; i >= 0; i--) {
		glActiveTexture(GL_TEXTURE0 + i);
		glBindTexture(GL_TEXTURE_2D, tex[i] ? tex[i] : seen.tex);
	}
	vao.bind();
	glDrawArrays(GL_TRIANGLE_STRIP, 0, 4);
	vao.release();
	for (int i = AROUND_TEX - 1; i >= 0; i--) {
		glActiveTexture(GL_TEXTURE0 + i);
		glBindTexture(GL_TEXTURE_2D, 0);
	}
	glUseProgram(0);
	chain.segEnd();
}
