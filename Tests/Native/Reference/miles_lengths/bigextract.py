# bigextract.py OUTDIR PREFIX BIG... : extracts .wav/.mp3 entries as OUTDIR/PREFIX_<archive>/<path with / >
import sys,struct,os
out,prefix=sys.argv[1],sys.argv[2]
count=0
for p in sys.argv[3:]:
    f=open(p,'rb'); h=f.read(16); n=struct.unpack('>I',h[8:12])[0]
    es=[]
    for i in range(n):
        off,size=struct.unpack('>II',f.read(8)); name=b''
        while True:
            c=f.read(1)
            if c==b'\0': break
            name+=c
        es.append((name.decode('latin1'),off,size))
    arch=os.path.basename(p).rsplit('.',1)[0]
    for name,off,size in es:
        if not name.lower().endswith(('.wav','.mp3')): continue
        rel=name.replace('\\','/')
        dst=os.path.join(out,prefix+'_'+arch,rel)
        os.makedirs(os.path.dirname(dst),exist_ok=True)
        f.seek(off)
        with open(dst,'wb') as g: g.write(f.read(size))
        count+=1
print(count)
