# Cut Liberation Serif Bold down to ASCII for the bezel skins' serif lettering and rename it (OFL).
# usage: python tools/bezel_font.py <LiberationSerif-Bold.ttf of liberation-fonts-ttf-2.1.5> res/bezels/serif-font.ttf
# needs fonttools (pip install fonttools); the same input gives the same bytes
import sys
from fontTools.ttLib import TTFont
from fontTools import subset

src, out = sys.argv[1], sys.argv[2]
font = TTFont(src, recalcTimestamp=False)
opt = subset.Options()
opt.layout_features = []
opt.drop_tables += ["GSUB", "GPOS", "GDEF", "FFTM"]
opt.hinting = False         # drawn as outlines at any size, never hinted
opt.legacy_kern = True
opt.name_IDs = ["*"]
opt.notdef_outline = True
sub = subset.Subsetter(opt)
sub.populate(unicodes=list(range(0x20, 0x7F)))
sub.subset(font)

# OFL: a Modified Version may not use the Reserved Font Names (Liberation, Tinos)
fam, full, ps = "Xpeccy Bezel Serif", "Xpeccy Bezel Serif Bold", "XpeccyBezelSerif-Bold"
name = font["name"]
for rec in list(name.names):
    if rec.nameID in (16, 17, 18, 21, 22, 25):
        name.removeNames(nameID=rec.nameID)
for pid, eid, lid in ((3, 1, 0x409), (1, 0, 0)):
    name.setName(fam, 1, pid, eid, lid)
    name.setName("Bold", 2, pid, eid, lid)
    name.setName(full + "; derived from Liberation Serif Bold 2.1.5", 3, pid, eid, lid)
    name.setName(full, 4, pid, eid, lid)
    name.setName(ps, 6, pid, eid, lid)
    name.setName("Liberation Serif Bold 2.1.5, cut down to ASCII and renamed for the "
                 "Xpeccy+ bezel skins", 10, pid, eid, lid)
# the timestamps stay the release's, so the same input gives the same bytes
font.save(out, reorderTables=True)
print(out)
