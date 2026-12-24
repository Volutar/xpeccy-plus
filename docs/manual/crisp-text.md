# Crisp Text

```{index} Crisp Text; how it works, small text; how it works, half-dots
```

**Crisp Text** draws the small text of e-zines and programs again, with sharper letters.
This page explains where the sharper letters come from, how Xpeccy+ finds the text on the
screen without knowing the program, and why it can still make mistakes. The switch itself
is described in [Crisp Text](view.md#crisp-text).

![NextZXOS's welcome page: above the line as the machine draws it, below it with Crisp Text](images/crisp-text-next.png)

## Why small text looks rough

The Spectrum's screen is 256 dots wide. A font 8 dots wide fits 32 letters on a line. To fit
64, 51 or 42 letters, programs use fonts only 4, 5 or 6 dots wide, and one of those dots is
the gap between letters. That leaves three to five dots for a letter: too few for a slanted
stroke or a round side. A "v" looks like a "u", and "m" and "w" turn into blocks.

The picture in the window has two pixels across for every dot, because the hi-res modes of
some machines need them. Crisp Text uses them. It draws each letter again on these
half-dots, in the same space, so slanted strokes and round sides come back. The text stays
where it was, with the same letters on a line.

![Close up: above, the machine's letters; below, the same letters on half-dots](images/crisp-text-close.png)

## Letters drawn by hand

For every letter of every font it knows, Xpeccy+ has a twin: the same letter drawn by hand
at twice the width. A twin keeps the look of its font: its weight, its height and its
quirks. A bold font stays bold, and a handwritten one stays handwritten. So far that is
about 15,500 letters: some 6,750 of 4 dot fonts, 1,400 of 5 dot fonts and 7,300 of 6 dot
fonts.

The fonts were collected from the screens of real programs, more than 250 of them:

- **In English** - the e-zines AlchNews, Subliminal Extacy, EMULATE! and YS2, Tasman's
  Tasword and Tascalc, and NextZXOS on the ZX Spectrum Next.
- **In Russian** - e-zines and newspapers such as Adventurer, Body, Born Dead, Buzz,
  Deja Vu, Inferno, Insanity, Optron, Psychoz, Spectrofon, ZX-Format and ZX-Pilot.
- **In Czech and Polish** - X-Magazine and Hooy.
- **Programs** - the TASM, Alasm and GENS assemblers, iS-DOS, Perfect Commander, the
  Independent Faraon Text Editor and the intros of cracked games.

No font is copied into Xpeccy+. A letter is known by a short fingerprint of its dots, a
hash, and only the fingerprints and the twins come with it.

## Finding the text

Crisp Text does not look for the program's font in its memory. It looks at the picture
only, the way a reader does. That gives a better result, for several reasons:

- **The picture is the same for every program.** Programs print text in many ways: with
  their own routines, from a font packed or built on the fly, or as part of a picture.
  Spectrofon's title pages, for example, are pictures with no font in memory at all.
  However the text got there, the dots on the screen are what all of them have in common.
- **What is drawn again is exactly what is shown.** Memory can hold several fonts, or a
  font no longer in use, and nothing in it says which bytes are a font. The picture leaves
  nothing to guess.
- **Nothing has to be set up per program.** The same reading works on every machine and in
  every program, a game's text page or an e-zine alike.

It reads the picture like this:

- **Cells.** The screen is cut into cells as wide as a letter (4, 5 or 6 dots) and 8 lines
  high, and each cell's fingerprint is looked up. Text does not have to sit on the
  Spectrum's 8 by 8 grid: a row can start at any line, and its letters at any column.
- **Whole rows only.** A row is drawn again only when Xpeccy+ knows the letters in it. Only
  a few unknown cells side by side are allowed, such as those under a mouse pointer. A
  picture whose dots happen to match a letter here and there is left alone, because the
  rest of it does not match.
- **Rows in pieces.** A status line laid out field by field, two columns of a menu, or a
  font whose wide letters move the text on by a dot: such a row is read piece by piece,
  each piece at its own column.
- **Letters over two cells.** Some fonts draw a wide letter into the next cell, such as
  "ы", "ю" or "m". Rules for such pairs draw the pair as one letter.
- **The same dots, another letter.** A shape can be "И" in one font and "N" in another.
  Xpeccy+ looks at which fonts the other letters on the screen belong to, and whether the
  word around it is Latin or Cyrillic.

![The Browser of NextZXOS close up: above as the machine draws it, below with Crisp Text](images/crisp-text-browser.png)

Pictures, the stripes of logos and text in fonts Xpeccy+ does not know stay as the machine
draws them. So do the lines of frames and tables, so that they still meet the rows above
and below. Every letter keeps the colors of its place on the screen.

On the ZX Spectrum Next, only the ULA screen and the tilemap are read: layer 2, LoRes and
sprites are left alone. On TSConf, so are its tiles and sprites.

## Mistakes

```{index} Crisp Text; mistakes
```

Crisp Text recognizes text only by how it looks, so mistakes are quite possible. A part of
a picture or a sprite that looks like a row of letters can be drawn as letters. A letter of
a font Xpeccy+ does not know can take the shape of another font's letter with the same
dots. A row read one dot off can come out half a dot wider. Such mistakes are rare in text
and more likely in games, where the picture changes all the time.

So turn Crisp Text on to read: e-zines, newspapers, documents, file managers, assemblers.
Turn it off to play (Alt+C does both).

## What it costs

Only the picture in the window changes: the machine and the program never see it. The text
is drawn again only when the screen changes, after the machine has finished the frame, so
the machine does not wait for it. A screenshot and a video recording show the text as the
window does.
