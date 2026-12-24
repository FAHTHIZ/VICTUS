"""MIMIC review renderer: per-pixel z-buffer, smooth shading. See README.md.

python3 render.py '{"dir": "/tmp/rv", "names": ["a", "b"], "out": "sheet.png",
                    "views": ["front", "side", "three", "back"], "crop": [[x0, y0], [x1, y1]], "W": 260, "H": 520,
                    "cut_x": 0.0}'
"cut_x" drops every triangle with a vertex at x > cut_x: a sagittal section (view it "side").
"""
import numpy as np, sys, matplotlib
matplotlib.use("Agg"); import matplotlib.pyplot as plt
def load(path):
    b=open(path,"rb").read(); nv,ni=np.frombuffer(b[:8],np.uint32)
    P=np.frombuffer(b[8:8+12*nv],np.float32).reshape(-1,3).astype(np.float64); I=np.frombuffer(b[8+12*nv:],np.uint32).reshape(-1,3)
    # Weld UV-seam duplicates (identical positions) so shading is smooth across seams, as the
    # engine's normals are.
    U,inv=np.unique(P,axis=0,return_inverse=True); I=inv.reshape(-1)[I]
    # Per-triangle colour from NAME.parts (written next to NAME.bin); skin is light grey.
    C=np.tile([0.92,0.92,0.92,1.0],(len(I),1))
    import os
    pp=path[:-4]+".parts"
    if os.path.exists(pp):
        for line in open(pp):
            f=line.split()
            if len(f)==7 and f[0]!="skin": C[int(f[1])//3:(int(f[1])+int(f[2]))//3]=[float(x) for x in f[3:]]
    return U,I,C
def raster(P,I,view,W=260,H=520,crop=None,C=None):
    if C is None: C=np.tile([0.92,0.92,0.92,1.0],(len(I),1))
    if view=="front": X,Y,Z=P[:,0],P[:,1],P[:,2]
    elif view=="side": X,Y,Z=-P[:,2],P[:,1],P[:,0]
    elif view=="three":  # three-quarter: 35 degrees towards the body's left
        ca,sa=np.cos(np.radians(35)),np.sin(np.radians(35)); X,Y,Z=P[:,0]*ca-P[:,2]*sa,P[:,1],P[:,0]*sa+P[:,2]*ca
    elif view.startswith("below"):  # from in front and below, tilted up N degrees ("below60"; default 60)
        A=np.radians(float(view[5:] or 60)); ca,sa=np.cos(A),np.sin(A)
        X,Y,Z=P[:,0],P[:,1]*ca+P[:,2]*sa,-P[:,1]*sa+P[:,2]*ca
    else: X,Y,Z=-P[:,0],P[:,1],-P[:,2]
    lo=np.array([-0.55,0.0]); hi=np.array([0.55,2.0])
    if crop: lo,hi=np.array(crop[0]),np.array(crop[1])
    s=min(W/(hi[0]-lo[0]),H/(hi[1]-lo[1])); xs=(X-lo[0])*s; ys=(hi[1]-Y)*s
    img=np.ones((H,W,3)); zb=np.full((H,W),-1e9)
    a,b,c=I[:,0],I[:,1],I[:,2]
    V=np.stack([X,Y,Z],1); n=np.cross(V[b]-V[a],V[c]-V[a]); n/=np.linalg.norm(n,axis=1,keepdims=True)+1e-12
    L=np.array([0.3,0.5,0.8]); L/=np.linalg.norm(L)
    vn=np.zeros_like(V); 
    for k in (a,b,c): np.add.at(vn,k,n*np.linalg.norm(np.cross(V[b]-V[a],V[c]-V[a]),axis=1,keepdims=True))
    vn/=np.linalg.norm(vn,axis=1,keepdims=True)+1e-12; vs=np.clip(vn@L,0,1)*0.75+0.2
    for t in range(len(a)):
        if n[t,2]<=0 or C[t,3]<0.5: continue  # back faces; transparent parts (cornea) are not drawn
        px=np.array([xs[a[t]],xs[b[t]],xs[c[t]]]); py=np.array([ys[a[t]],ys[b[t]],ys[c[t]]])
        x0,x1=int(max(0,np.floor(px.min()))),int(min(W-1,np.ceil(px.max()))); y0,y1=int(max(0,np.floor(py.min()))),int(min(H-1,np.ceil(py.max())))
        if x1<x0 or y1<y0: continue
        gx,gy=np.meshgrid(np.arange(x0,x1+1)+0.5,np.arange(y0,y1+1)+0.5)
        d=(py[1]-py[2])*(px[0]-px[2])+(px[2]-px[1])*(py[0]-py[2])
        if abs(d)<1e-12: continue
        w0=((py[1]-py[2])*(gx-px[2])+(px[2]-px[1])*(gy-py[2]))/d; w1=((py[2]-py[0])*(gx-px[2])+(px[0]-px[2])*(gy-py[2]))/d; w2=1-w0-w1
        m=(w0>=-1e-6)&(w1>=-1e-6)&(w2>=-1e-6)
        z=w0*Z[a[t]]+w1*Z[b[t]]+w2*Z[c[t]]; zr=zb[y0:y1+1,x0:x1+1]; m&=z>zr
        zr[m]=z[m]; img[y0:y1+1,x0:x1+1][m]=(w0*vs[a[t]]+w1*vs[b[t]]+w2*vs[c[t]])[m][:,None]*C[t,:3][None,:]
    return img
def cut(P,I,C,x):
    keep=(P[I][:,:,0]<=x).all(1); return I[keep],C[keep]
def sheet(names,out,views=("front","side"),crop=None,W=260,H=520,dir=".",cut_x=None):
    fig,ax=plt.subplots(1,len(names)*len(views),figsize=(len(names)*len(views)*W/100,H/100+0.4))
    ax=np.atleast_1d(ax); k=0
    for nm in names:
        P,I,C=load(f"{dir}/{nm}.bin")
        if cut_x is not None: I,C=cut(P,I,C,cut_x)
        for v in views:
            ax[k].imshow(np.clip(raster(P,I,v,W,H,crop,C),0,1)); ax[k].set_title(f"{nm} {v}",fontsize=8); ax[k].axis("off"); k+=1
    plt.tight_layout(); plt.savefig(out,dpi=100); plt.close()
if __name__=="__main__":
    import json; cfg=json.loads(sys.argv[1]); sheet(cfg["names"],cfg["out"],tuple(cfg.get("views",["front","side"])),cfg.get("crop"),cfg.get("W",260),cfg.get("H",520),cfg.get("dir","."),cfg.get("cut_x"))
