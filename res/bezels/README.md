# The bezel

A monitor's cabinet drawn around the picture (View > Display > Bezel, Options > Video).
By the glass - a black rim and a slope with the picture's reflection in it - the window's
own shader draws; the cabinet's face is drawn from a skin, at the window's pixels, so it is
sharp at any size.

- `frame.json` - Frame: the slope and a narrow dark frame round it, nothing else.
- `frame-theme.json` - Themed Frame: the same in the window's own color, of the style
  chosen in Options > Appearance.
- `dark.json`, `light.json` - Dark Monitor and Beige Monitor: a cabinet of no make with a dark insert round
  the screen, the Xpeccy+ name plate, a speaker grille and a power lamp.
- `pvm.json` - Sony PVM: the broadcast monitor (the PVM-14M4U), its deep tunnel, controls
  and handles.
- `1084.json` - Commodore 1084: the beige monitor, its insert, the niche of its knobs with
  the door off, and tilt foot.
- `tv.json` - Philips TV: a black CRT TV of the 2000s with its jacks and buttons.
- `serif-font.ttf` - the serif some makers' names are lettered in: Liberation Serif Bold
  2.1.5 (SIL Open Font License 1.1) cut down to ASCII and renamed, by `tools/bezel_font.py`.

Each cabinet keeps its own settings: picked, it comes with the values its skin says suit it
(`settings`), and what the user changes while it is on is kept for it, over those, in
`bezels/values.conf` of the configuration folder. The Display look stays the user's own.

A file of the same name in `bezels/` of the configuration folder is read in place of the
built-in one; any other `.json` there is one more cabinet in the list, by its `title`.

## A skin

Plain JSON. Lengths are hundredths of the glass's height, so a cabinet grows with the
picture; colors are `"#rrggbb"` (`"#aarrggbb"` with its opacity), or two of them in an
array - the first runs into the second downwards; a shape's may have more, evenly apart. The face's and the slope's color may be `"theme"`: the window's color
in the style chosen in Options > Appearance, the slope a good deal darker.

```
{
	"title": "Dark Monitor",
	"order": 3,
	"slope": {"color": "#121212", "top": 0.5, "side": 1.0, "bottom": 2.0},
	"face": {"left": 9, "right": 9, "top": 7, "bottom": 17,
		"color": ["#35342f", "#262523"], "shadow": 5, "bevel": 0.3,
		"insert": {"width": 3.0, "gap": 0.7, "color": ["#232322", "#1b1b1a"]}},
	"shapes": [ ... ]
}
```

- `title` - the name in the lists; `order` - its place there: the lower the earlier
  (the built-in ones have 1 to 8), left out - after them, by file name; a file that
  stands in for a built-in one keeps that one's place.
- `glassAspect` - the glass's shape, width by height: 4:3 if left out, as a tube's (the
  Commodore 1084's is 1.35, as measured); 0 - the picture's own. A narrower picture fills its
  width, its top and bottom border under the frame - never the screen itself.
- `ringCorner` - the radius of the black rim's outer corners, in units: a rim printed on
  the glass, its corners near square however wide it is. Left out: round the glass's.
- `settings` - the sliders' values that suit it, in units (Reflection and Blur in %): `depth`,
  `ring` (Black rim), `glass`, `slope` (Slope corners), `corner` (Cabinet corners),
  `reflect`, `blur`; `backdrop` - the Backdrop list: "none", "carbon", "hexagons", "hexagons-lit"
  (with the running light), "hexagons-rainbow" or "picture"; false is "none", true "picture" if
  there is one, else "carbon"; `light` - the color of the hexagons' light, "#rrggbb". Left out:
  the defaults (no backdrop, a red light).
- `backdrop` - what Backdrop draws behind the cabinet: Carbon fiber in its `color`
  ("theme": the window's, darker); Your picture - bezels/backdrop.png, .jpg or .jpeg of the
  config (the one picked in the Bezel settings), without one its `image` (a file of the
  config's bezels/), without that the carbon.
- `slope` - its plastic's `color`, and how light its `top`, `side` and `bottom` faces are,
  times that color (the top one faces down and is the darkest); `right` - the right side's,
  where it is not as the left (`side`). Its width and the radii of
  its corners are the user's: Depth, Glass corners and Slope corners. So is the black rim
  between the picture and the slope: Black rim. `widths` - `[left, right, top, bottom]`,
  how wide it is on each side, times Depth (all 1 if left out; 0.5 to 4): Depth is the
  width of the narrowest.
- `face` - how far the cabinet goes past the slope on each side (`left`, `right`, `top`,
  `bottom`), its `color`, the `shadow` it casts on what is behind it and a `bevel`: a lit
  line along its top and left edge, a dark one opposite. The radius of its corners is the
  user's too: Cabinet corners. `edge` - how round the edge is where the slope
  starts: over that width the slope turns into the face and catches light (0.9 if left
  out; 0: sharp). `foot` - room under the cabinet for what stands below it, as feet (shapes
  with a positive `y` from a bottom corner). `chamfer` - `[across, down]` (or four:
  the bottom ones after): the cabinet's corners cut off that far, not round. `grain` - how strong the plastic's speckle is
  (0.03 to 0.06 is plenty), `grainSize` - how big a speck is (0.08 if left out, a pixel at
  the least); `sheen` - broad diagonal bands of light across it, that strong.
- `face.insert` - a frame of another plastic round the slope, `width` wide (or
  `[left, right, top, bottom]`), flush with the face, a channel `gap` wide between the
  two; `radius` - its outer corners' (left out: by its width). Left out: none.
- `shapes` - what stands on the face, drawn in this order.

A shape is measured `from` a corner of the cabinet - `"top-left"` (the default),
`"top-right"`, `"bottom-left"`, `"bottom-right"` - or from the middle of its `"top"` or
`"bottom"` edge, with `x` to the right and `y` down, so a shape by the right edge has a
negative `x`, one at the bottom a negative `y`. A picture of another shape makes the
cabinet wider or narrower: what stands by a corner stays by it, what is centred stays
centred. Its `type`:

- `"rect"` (the default) - `x`, `y`, `w`, `h`, `radius`, `color`; `radius` may be
  `[top, bottom]`: its top and bottom corners apart (holes too, cut to them).
- `"ellipse"` - in the rectangle `x`, `y`, `w`, `h`.
- `"poly"` - `points`: `[[x, y], ...]`; with a `radius` it grows by that much and its
  corners are round.
- `"text"` - `text`, with `x`, `y` the left end of its baseline, `h` the height of its
  capitals, `slant` (how far it leans right, of its height), `wide` (its letters that much
  wider) and `spacing` between letters; `"align": "center"` - `x` is its middle. The font
  is the keyboards' (`res/vkbd/keys-font.ttf`): Latin letters, figures, signs;
  `"font": "serif"` - the serif above. `{version}` in it is the program's version.
- `"grille"` - a lattice over a dark opening `x`, `y`, `w`, `h`: bars `bar` wide, `pitch`
  apart, across and then down over them; `color` is the opening's.
- `"holes"` - a perforated sheet `x`, `y`, `w`, `h`: round holes `bar` wide, `pitch` apart,
  in rows (`stagger: true` - every other row half a pitch along, the holes in triangles);
  `color` is the holes', `color2` the sheet's (where the holes are too small to draw, the
  two mixed).
- `"path"` - SVG path data `d` (M L H V C S Q T A Z, absolute and relative), its box
  `view` (`[x, y, w, h]`) fitted into `x`, `y`, `w`, `h`; without a `view` its numbers are
  units from `x`, `y`. Sharp at any size: a maker's mark.
- `"image"` - a PNG `file` of `bezels/` in the configuration folder (a name, no folders),
  fitted into `x`, `y`, `w`, `h`: art of your own, a sticker.

Any shape may have `repeat` - `[n, dx, dy]`: drawn n times, each (dx, dy) on from the one
before; `clip: true` - painted on the cabinet only, cut at its outline: light or shade
laid over it; and `"when": "recording"` - drawn only while a video records, as a tally
lamp (not when the recording's source is Screen; any other `when` hides the shape). A rect,
ellipse, poly, text or path may have:

- `relief` - raised that much, lit from the top left with a shadow to the bottom right;
  below 0 it is pressed in;
- `stroke` - an outline that wide instead of a fill (then no relief, shine, knurl, glow or
  lit; a `drop` only with `tube`);
- `across: true` - its colors run left to right, not down; `radial: true` - out from a point
  up left of its middle, as on a dome;
- `shine` - a gloss over its upper half, that strong (0 to 1);
- `drop` - a soft shadow that far below it, on what is behind;
- `tube: true` (with `stroke`) - a round bar bent along its outline, its colors from the
  rim in to the lit crest, as a handle;
- `knurl` (an ellipse) - that many grooves round its rim, as on a knob;
- `glow` - a lamp: a halo that far round it, the brighter in a dark room;
- `lit` - lit from behind, as a label over a lamp: in a dark room it keeps that much of its
  own light (0 to 1).

A rect, ellipse, grille or holes may have `inset` - `[left, right]`: as wide as the
cabinet but for that much at its sides (its `x` and `w` unused); and, from a top corner,
`downTo` - its bottom that far above the cabinet's, however tall that is (its `h` unused).

**Dark room** (the settings' tick) shows any cabinet in a dim warm light, its lamps glowing.

## An overlay

A skin may be a picture of the user's own laid over the screen instead of a cabinet: a PNG
of the config's `bezels/` and the screen's rectangle in its pixels, `[x, y, w, h]`.
View > Display > Bezel > Add Overlay... writes one (the picture copied in beside it, the
rectangle found as the clear region round its middle) and places it.

```
{
	"title": "My Frame",
	"overlay": {"image": "my-frame.png", "screen": [330, 90, 1260, 945]}
}
```

The picture is drawn over the screen, alpha blended; its clear parts, and magenta
(`#ff00ff`, and colors within 16 of it on each channel), are seen through. It is scaled so
the rectangle is the glass, which has the rectangle's shape: a narrower picture fills its
width, the top and bottom of its border under the picture - never the screen. A picture
wider than the rectangle's shape fits its height, its sides under the picture. A rectangle
more opaque than clear (a picture with no hole) is cut clear, so the screen shows. Of
`settings` only `backdrop` applies; the cabinet's keys (`slope`, `face`, `shapes`...) are not
read. Of the user's settings, Zoom, Dark room and Backdrop apply. `title` and `order` as for
any skin.
