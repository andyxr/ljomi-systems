# Tracker manual images for chaining, from three panel previews. Run from the repo root:
#   for u in 0 1 2; do node tools/tracker/preview_panel.mjs --unit=$u --out=build/preview/unit$u.png; done
#   python tools/tracker/readme_chain_images.py build/preview docs/images/tracker res/fonts/HankenGrotesk-Medium.ttf
# Needs Pillow. Region boxes are in panel mm (see tools/tracker/layout.json); update them if the layout moves.
import json, sys
from PIL import Image, ImageDraw, ImageFont
src, outdir, font = sys.argv[1], sys.argv[2], sys.argv[3]
L = json.load(open('tools/tracker/layout.json'))
units = [Image.open('%s/unit%d.png' % (src, u)).convert('RGB') for u in range(3)]
W, H = units[0].size
S = W / L['W']  # px per mm
def mm(x): return round(x * S)
BG = (198, 198, 198)  # platinum
INK = '#24445a'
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

# 2. titles and lane numbers: the title bar and first lanes of each unit (the title is centred, so keep the left 3/5)
crops = [u.crop((0, 0, mm(136), mm(L['LANE_Y0'] + 2 * L['LANE_DY'] + 6.5))) for u in units]
save(captioned_row(crops, CAPTIONS, mm(8), mm(4.2), gap=mm(3)), 'chain-lanes.png', 1400)

# 3. transport: the leader above a linked unit, with callouts on the linked one
y_top, y_bot = L['TR_LABEL_Y'] - 3.6, L['TR_Y'] + 6.4
strip = lambda u: u.crop((0, mm(y_top), W, mm(y_bot)))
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
lo, hi = L['TR_LABEL_Y'] - 2.0, L['TR_Y'] + 5.6
callouts = [
    ((4.0, lo, 47.8, hi), '#a88700', 'Shaded: ignored, follows unit 1'),
    ((48.6, lo, 127.4, hi), '#c2308f', 'Play, reset and seek control the whole chain'),
    ((129.0, L['TRD_Y0'] - 1.0, L['TRD_X1'] + 1.0, L['TRD_Y0'] + L['TRD_H'] + 1.0), '#1f8f4e', 'Same position; shows which lanes this unit has'),
]
for (x0, y0, x1, y1), col, text in callouts:
    o.rounded_rectangle((mm(x0), y2 + mm(y0 - y_top), mm(x1), y2 + mm(y1 - y_top)), radius=mm(1.2), outline=col, width=mm(0.5))
    o.text(((mm(x0) + mm(x1)) / 2, y2 + mm(y_bot - y_top) + mm(4.5)), text, font=fs, fill=col, anchor='mm')
out = Image.alpha_composite(out.convert('RGBA'), ov).convert('RGB')
save(out, 'chain-transport.png', 1400)
print('ok')
