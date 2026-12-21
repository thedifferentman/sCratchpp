"""Interleave one width and one height selector in a nearest-sampled PNG."""
import numpy as np
from PIL import Image

from build import OUT, build, chart, floor, op, setv, size, stamp

K = 15

def page(src,xs,ys):
    canvas=np.zeros((K*max(ys),K*max(xs),4),np.uint8)
    def address(sizes):
        index=np.zeros(K*max(sizes),int)
        for j,n in enumerate(sizes):
            start=(max(sizes)-n)//2*K+j
            index[start:start+K*n:K]=1+(2*np.arange(n)+1)*32//n
        return index
    ix,iy=address(xs),address(ys)
    image=np.pad(np.asarray(src),((1,0),(1,0),(0,0)))
    canvas[:]=image[iy[:,None],ix]
    return Image.fromarray(canvas)

def program(method,im):
    step=int(method[4:])
    samples=list(range(32,257,step))
    groups=[samples[i:i+K] for i in range(0,len(samples),K)]
    assets=[page(im,xs,ys) for ys in groups for xs in groups]
    code=[setv(axis,floor(op(op(axis,'-',32-step/2),'/',step))) for axis in ['w','h']]
    if len(groups)==1:
        page_id=2
    else:
        page_id=op(op(2,'+',floor(op('w','/',K))),'+',op(len(groups),'*',floor(op('h','/',K))))
    def delta(axis):
        j=op(axis,'%',K) if len(groups)>1 else axis
        return op(op((K-1)//2,'-',j),'/',K)
    code += ['looks_switchcostumeto COSTUME='+str(page_id)+';',
             size(op(200/K,'/','q')),stamp(op('cx','+',delta('w')),op('cy','-',delta('h')))]
    return assets,code

if __name__=='__main__':
    OUT.mkdir(exist_ok=True,parents=True)
    im=chart()
    (OUT/'chart.bin').write_bytes(im.tobytes())
    for name in ['grid16','grid8']:
        build(name,im,program)
