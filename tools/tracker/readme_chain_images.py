# README images for chaining, from three panel previews. Run from the repo root:
#   for u in 0 1 2; do node tools/tracker/preview_panel.mjs --unit=$u --out=build/preview/unit$u.png; done
#   python tools/tracker/readme_chain_images.py build/preview docs/images/tracker res/fonts/HankenGrotesk-Medium.ttf
# Needs Pillow. Region boxes are in panel mm (see tools/tracker/layout.json); update them if the layout moves.
import sys
from PIL import Image, ImageDraw, ImageFont
src, outdir, font = sys.argv[1], sys.argv[2], sys.argv[3]
units = [Image.open('%s/unit%d.png' % (src, u)).convert('RGB') for u in range(3)]
W, H = units[0].size
S = W / 213.36  # px per mm
def mm(x): return round(x * S)
BG = (11, 20, 38)
INK = '#dcebf2'
DIM = '#8b9db3'
CAPTIONS = ['Unit 1: lanes 1-6 (leads the chain)', 'Unit 2: lanes 7-12', 'Unit 3: lanes 13-18']

def save(im, name, width):
    im.resize((width, round(im.size[1] * width / im.size[0])), Image.LANCZOS).save(outdir + '/' + name, optimize=True)

def captioned_row(tiles, captions, cap_h, size, gap=0):
    w = sum(t.size[0] for t in tiles) + gap * (len(tiles) - 1)
    out = Image.new('RGB', (w, tiles[0].size[1] + cap_h), BG)
    d = ImageDraw.Draw(out)
    f = ImageFont.truetype(font, size)
    x = 0
    for t, c in zip(tiles, captions):
        out.paste(t, (x, cap_h))
        d.text((x + t.size[0] / 2, cap_h / 2), c, font=f, fill=INK, anchor='mm')
        x += t.size[0] + gap
    return out

# 1. three units touching, as in a rack row
save(captioned_row(units, CAPTIONS, mm(9), mm(5)), 'chain.png', 1600)

# 2. lane numbers and titles: the left of each unit
crops = [u.crop((0, 0, mm(76), mm(105))) for u in units]
save(captioned_row(crops, CAPTIONS, mm(8), mm(3.6), gap=mm(3)), 'chain-lanes.png', 1400)

# 3. transport: the leader above a linked unit, with callouts on the linked one
strip = lambda u: u.crop((0, mm(105), W, H))
lead, link = strip(units[0]), strip(units[1])
cap = mm(7)
out = Image.new('RGB', (W, 2 * (lead.size[1] + cap) + mm(12)), BG)
d = ImageDraw.Draw(out)
f = ImageFont.truetype(font, mm(3.6))
fs = ImageFont.truetype(font, mm(3.0))
d.text((mm(4), cap / 2), 'Unit 1 (leader): its tempo, clock, SYNC and Loop run the whole chain', font=f, fill=INK, anchor='lm')
out.paste(lead, (0, cap))
y2 = cap + lead.size[1] + cap
d.text((mm(4), y2 - cap / 2), 'Unit 2 (linked)', font=f, fill=INK, anchor='lm')
out.paste(link, (0, y2))
ov = Image.new('RGBA', out.size, (0, 0, 0, 0))
o = ImageDraw.Draw(ov)
callouts = [
    ((3.5, 106.5, 48.5, 126.8), '#f5e14a', 'Shaded: ignored, follows unit 1'),
    ((49.5, 106.5, 128.0, 126.8), '#ff52d9', 'Play, reset and seek control the whole chain'),
    ((129.5, 106.5, 210.5, 124.5), '#9ee4aa', 'Same position; shows which lanes this unit has'),
]
for (x0, y0, x1, y1), col, text in callouts:
    top = y2 + mm(y0 - 105)
    o.rounded_rectangle((mm(x0), top, mm(x1), y2 + mm(y1 - 105)), radius=mm(1.2), outline=col, width=mm(0.5))
    o.text(((mm(x0) + mm(x1)) / 2, y2 + mm(y1 - 105) + mm(4.5)), text, font=fs, fill=col, anchor='mm')
out = Image.alpha_composite(out.convert('RGBA'), ov).convert('RGB')
save(out, 'chain-transport.png', 1400)
print('ok')
