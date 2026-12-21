"""Dense two-page experimental basis for 16..20 physical pixels."""
import sys, json, zipfile, subprocess, shutil
from pathlib import Path
import numpy as np
from PIL import Image, ImageDraw, ImageFont
from physical_em import DEMO,OUT,WALL
from polar import FONT
HERE=OUT/'basis'
K=167
N=18
CHARS=list(dict.fromkeys([c for c,*_ in WALL]+[chr(i) for start,end in ((0x3400,0x4dc0),(0x4e00,0xa000)) for i in range(start,end)]))
assert len(CHARS)==27584

def vector(chars,p,cell,s=10):
    f=ImageFont.truetype(str(FONT),round(s*p),layout_engine=ImageFont.Layout.BASIC)
    a=np.zeros((len(chars),cell,cell),np.uint8)
    h=cell*s//2+12
    for j,c in enumerate(chars):
        m=Image.new('L',(2*h,2*h))
        ImageDraw.Draw(m).text((h-round(.5*p*s),h+round(.38*p*s)),c,font=f,anchor='ls',fill=255)
        v=np.asarray(m)[12:-12,12:-12]
        assert v.sum()==np.asarray(m).sum(),(c,p,m.getbbox())
        a[j]=v.reshape(cell,s,cell,s).mean((1,3)).round()
    return a

def save(a,tag):
    n=a.shape[-1]
    tile=np.zeros((K*K,n,n),np.uint8)
    tile[:len(a)]=a
    pic=Image.fromarray(tile.reshape(K,K,n,n).transpose(2,0,3,1).reshape(n*K,n*K))
    pic.putpalette([18,62,68]*256)
    pic.save(HERE/(tag+'.png'),transparency=bytes(range(256)))
    (HERE/(tag+'.bin')).write_bytes(a.tobytes())

if __name__=='__main__':
    HERE.mkdir(exist_ok=True)
    for arg in sys.argv[1:]:
        if arg=='sample':
            np.save(HERE/'ref.npy',np.stack([vector(CHARS[:960],i/10,22) for i in range(160,201)]))
        else:
            p=int(arg)
            save(vector(CHARS,p,p+1),'native'+arg)
