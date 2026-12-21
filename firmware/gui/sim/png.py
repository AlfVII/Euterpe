"""Pasa las capturas PPM del simulador a PNG (al doble, como se ve en un movil) y hace una hoja con todas."""
import glob, os, sys
from PIL import Image, ImageDraw

d = sys.argv[1]
imgs = []
for p in sorted(glob.glob(os.path.join(d, '*.ppm'))):
    im = Image.open(p).convert('RGB').resize((480, 640), Image.NEAREST)
    im.save(p[:-4] + '.png')
    os.remove(p)
    imgs.append((os.path.basename(p)[:-4], im))
cols = 3
rows = (len(imgs) + cols - 1) // cols
sheet = Image.new('RGB', (cols * 500 + 20, rows * 680 + 20), (40, 40, 44))
dr = ImageDraw.Draw(sheet)
for i, (name, im) in enumerate(imgs):
    x, y = 20 + (i % cols) * 500, 20 + (i // cols) * 680
    sheet.paste(im, (x, y + 24))
    dr.text((x, y + 4), name, fill=(220, 220, 220))
sheet.save(os.path.join(d, 'hoja.png'))
print('  %d capturas + hoja.png' % len(imgs))
