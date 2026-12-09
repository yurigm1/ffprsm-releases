# usage: python3 -I master_export.py <N>   -> docs/kb/data/ff<N>_master.tsv (from ~/nsp_work/ff<N>/extracted_text)
import csv, io, re, sys, os
N=sys.argv[1]; base=os.path.expanduser(f"~/nsp_work/ff{N}/extracted_text/")
def rd(p): return open(base+p,encoding="utf-8-sig",newline="").read()
def table(p): return {r["id"]:r for r in csv.DictReader(io.StringIO(rd(p)))}
msg={}
for line in rd("message_switch/system_en.txt").splitlines():
    if "\t" in line: k,v=line.split("\t",1); msg[k]=v
clean=lambda s: re.sub(r"<[^>]+>","",s or "").strip()
w,a,it=table("master/weapon.txt"),table("master/armor.txt"),table("master/item.txt")
kind={"1":"item","2":"weapon","3":"armor"}
out=os.path.join(os.path.dirname(os.path.abspath(__file__)),"..","..","data",f"ff{N}_master.tsv")
cols=["id","kind","name","description","attack","defense","accuracy","weight","evasion","type_value","name_key"]
with open(out,"w",encoding="utf-8",newline="") as f:
    wr=csv.writer(f,delimiter="\t"); wr.writerow(cols)
    for r in csv.DictReader(io.StringIO(rd("master/content.txt"))):
        if r["type_id"] not in kind: continue
        t={"1":it,"2":w,"3":a}[r["type_id"]].get(r["type_value"],{})
        d=clean(msg.get(r["mes_id_description"],"")) if r["mes_id_description"]!="None" else ""
        wr.writerow([r["id"],kind[r["type_id"]],clean(msg.get(r["mes_id_name"],"")),d,t.get("attack",""),t.get("defense",""),t.get("accuracy_rate",""),t.get("weight",""),t.get("evasion_rate",""),r["type_value"],r["mes_id_name"]])
print("wrote",os.path.normpath(out))
