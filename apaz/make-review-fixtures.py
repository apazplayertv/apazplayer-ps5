# SPDX-License-Identifier: GPL-3.0-or-later
# Abstract local artwork for screenshot review only; never included in the app.
from pathlib import Path
from PIL import Image, ImageDraw
import math
out=Path(__file__).resolve().parent.parent/'opengl-ui/build/snapshots/cinema-fixtures'
out.mkdir(parents=True,exist_ok=True)
for i in range(8):
    im=Image.new('RGB',(480,720));pix=im.load()
    colors=[(25,91,119),(98,54,86),(80,107,71),(47,65,116),(128,72,48),(32,107,112),(84,68,126),(117,76,53)]
    a=colors[i]
    for y in range(720):
        for x in range(480):
            glow=max(0,1-math.hypot((x-330)/480,(y-210)/550))**3
            pix[x,y]=tuple(int(min(255,c*(1-y/950)+glow*(150-c*.3))) for c in a)
    d=ImageDraw.Draw(im);d.ellipse((295,140,365,210),fill=(221,204,165))
    d.polygon([(0,530),(95,280+i*12),(215,495),(320,365),(480,520),(480,720),(0,720)],fill=(19+i*2,37,47))
    d.polygon([(0,615),(145,478),(290,600),(414,452),(480,546),(480,720),(0,720)],fill=(9,20,29))
    for j in range(14):
        y=610+j*8;d.line((0,y,480,y),fill=(21+j,42+j,48+j),width=2)
    im.save(out/f'poster-{i}.png')
print(out)
