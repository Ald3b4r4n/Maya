# Maya - draws the app icon (Android mipmaps, Windows .ico). Usage: python tools/make_icon.py <repo>
import math, sys
from PIL import Image, ImageDraw, ImageFilter
S=1024
def tile():
    img=Image.new('RGBA',(S,S),(0,0,0,0))
    # diagonal gradient violet -> blue
    grad=Image.new('RGBA',(S,S))
    px=grad.load()
    c0=(156,96,255); c1=(52,120,255)
    for y in range(S):
        for x in range(S):
            t=(x+y)/(2*S)
            px[x,y]=tuple(int(c0[i]+(c1[i]-c0[i])*t) for i in range(3))+(255,)
    mask=Image.new('L',(S,S),0)
    ImageDraw.Draw(mask).rounded_rectangle([0,0,S-1,S-1],radius=int(S*0.22),fill=255)
    img.paste(grad,(0,0),mask)
    d=ImageDraw.Draw(img,'RGBA')
    # top sheen
    sheen=Image.new('RGBA',(S,S),(0,0,0,0))
    ImageDraw.Draw(sheen).rounded_rectangle([int(S*.07),int(S*.05),int(S*.93),int(S*.46)],radius=int(S*.18),fill=(255,255,255,34))
    img=Image.alpha_composite(img,sheen)
    d=ImageDraw.Draw(img,'RGBA')
    c=(S/2,S/2)
    rx,ry,w=S*.40,S*.13,int(S*.05)
    layer=Image.new('RGBA',(S,S),(0,0,0,0))
    ImageDraw.Draw(layer).ellipse([c[0]-rx,c[1]-ry,c[0]+rx,c[1]+ry],outline=(255,255,255,255),width=w)
    top=Image.new('L',(S,S),0); ImageDraw.Draw(top).rectangle([0,0,S,S/2],fill=120)
    bot=Image.new('L',(S,S),0); ImageDraw.Draw(bot).rectangle([0,S/2,S,S],fill=240)
    def half(m):
        from PIL import ImageChops
        h=Image.new('RGBA',(S,S),(255,255,255,255))
        h.putalpha(ImageChops.multiply(layer.getchannel('A'),m))
        return h.rotate(24,resample=Image.BICUBIC,center=c)
    img=Image.alpha_composite(img,half(top))
    d=ImageDraw.Draw(img,'RGBA')
    r=S*.21
    d.ellipse([c[0]-r,c[1]-r,c[0]+r,c[1]+r],fill=(255,255,255,250))
    r2=S*.08
    d.ellipse([c[0]-S*.05-r2,c[1]-S*.05-r2,c[0]-S*.05+r2,c[1]-S*.05+r2],fill=(206,220,255,255))
    img=Image.alpha_composite(img,half(bot))
    return img
img=tile()
out=sys.argv[1]
for name,size in [('mdpi',48),('hdpi',72),('xhdpi',96),('xxhdpi',144),('xxxhdpi',192)]:
    img.resize((size,size),Image.LANCZOS).save(f'{out}/android/app/src/main/res/mipmap-{name}/ic_launcher.png')
img.resize((256,256),Image.LANCZOS).save(f'{out}/src/frontend/res/maya.ico',sizes=[(16,16),(24,24),(32,32),(48,48),(64,64),(128,128),(256,256)])
