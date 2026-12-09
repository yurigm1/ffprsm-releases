import os, sys, re, UnityPy
src="/work/ff5/p1/Data/StreamingAssets/aa/Switch"
out="/work/ff5/extracted_text"; os.makedirs(out, exist_ok=True)
files=["master_assets_all.bundle","message_switch_assets_all.bundle","common_message_assets_all.bundle","battleextradata_assets_all.bundle"]
names=[]
for f in files:
    p=os.path.join(src,f)
    if not os.path.exists(p): print("missing",f); continue
    env=UnityPy.load(p)
    n=0
    for obj in env.objects:
        if obj.type.name=="TextAsset":
            d=obj.read()
            name=d.m_Name or "unnamed"
            data=d.m_Script
            b=data.encode("utf-8","surrogateescape") if isinstance(data,str) else bytes(data)
            sub=os.path.join(out,f.replace("_assets_all.bundle","")); os.makedirs(sub,exist_ok=True)
            with open(os.path.join(sub,name+".txt"),"wb") as o: o.write(b)
            names.append((f,name,len(b))); n+=1
    print(f,"TextAssets:",n,"objects:",len(env.objects))
print("total",len(names))
