# Tracker manual images from the panel preview. Run from the repo root after `node tools/tracker/preview_panel.mjs`:
#   python tools/tracker/readme_images.py build/preview/panel.png docs/images/tracker res/fonts/HankenGrotesk-Medium.ttf
# Needs Pillow. Region boxes are in panel mm (see tools/tracker/layout.json); update them if the layout moves.
import json, sys
from PIL import Image, ImageDraw, ImageFont
src, outdir, font = sys.argv[1], sys.argv[2], sys.argv[3]
L = json.load(open('tools/tracker/layout.json'))
im = Image.open(src).convert('RGB')
W, H = im.size
S = W / L['W']  # px per mm
def mm(x): return round(x * S)
BG = (198, 198, 198)  # platinum

def save(img, name, width=1400):
    img.resize((width, round(img.size[1] * width / img.size[0])), Image.LANCZOS).save(outdir + '/' + name, optimize=True)

# 1. plain panel
save(im, 'panel.png')

# 2. annotated panel: (number, area, box x0 y0 x1 y1 in mm, colour, badge position in mm)
top, low = L['HDR_Y'] - 2.6, L['TR_LABEL_Y'] - 2.0
rows_bottom = L['LANE_Y0'] + 5 * L['LANE_DY'] + 6.2
tr_bottom = L['TR_Y'] + 5.6
regions = [
  ('1', (3.6, top, 42.4, rows_bottom), '#1f8f4e'),
  ('2', (44.4, top, 105.2, rows_bottom), '#1784b8'),
  ('3', (105.8, top, 184.8, rows_bottom), '#d9700f'),
  ('4', (185.4, top, 211.8, rows_bottom), '#7a4fc4'),
  ('5', (4.0, low, 47.8, tr_bottom), '#a88700'),
  ('6', (48.6, low, 127.4, tr_bottom), '#c2308f'),
  ('7', (129.0, L['TRD_Y0'] - 1.0, L['TRD_X1'] + 1.0, L['TRD_Y0'] + L['TRD_H'] + 1.0), '#1f8f4e'),
]
ov = Image.new('RGBA', im.size, (0, 0, 0, 0))
d = ImageDraw.Draw(ov)
f = ImageFont.truetype(font, mm(3.4))
for n, (x0, y0, x1, y1), col in regions:
    d.rounded_rectangle((mm(x0), mm(y0), mm(x1), mm(y1)), radius=mm(1.2), outline=col, width=mm(0.5))
for n, (x0, y0, x1, y1), col in regions:
    # badges on the top edge for the lane areas, on the bottom edge for the transport row
    cx, cy, r = mm((x0 + x1) / 2), mm(y0 if int(n) <= 4 else y1), mm(2.2)
    d.ellipse((cx - r - mm(0.4), cy - r - mm(0.4), cx + r + mm(0.4), cy + r + mm(0.4)), fill='#ffffff')
    d.ellipse((cx - r, cy - r, cx + r, cy + r), fill=col)
    d.text((cx, cy), n, font=f, fill='#ffffff', anchor='mm')
save(Image.alpha_composite(im.convert('RGBA'), ov).convert('RGB'), 'panel-annotated.png')

# 3. one lane with the header row
save(im.crop((0, mm(L['HDR_Y'] - 2.8), W, mm(L['LANE_Y0'] + 6.2))), 'lane.png')

# 4. tempo, transport and screen
save(im.crop((0, mm(L['TR_LABEL_Y'] - 3.6), W, mm(L['TR_Y'] + 6.4))), 'transport.png')
print('ok', W, H)
