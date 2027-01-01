import os
HERE=os.path.dirname(os.path.abspath(__file__))
REPO=os.path.abspath(os.path.join(HERE,"..",".."))
import re, json, yaml, glob
A=os.environ.get('ARKE','../arke')+'/crates/app'
SP=A+'/src/workspace/settings_panel'
reg=open(SP+'/registry.rs').read()
start=reg.index('pub(super) static ROWS')
lines=reg.split('\n')
base=reg[:start].count('\n')
body=reg[start:]
# split rows
rows=[]
for m in re.finditer(r'Row::new\(', body):
    i=m.start()
    # find end: next 'Row::new(' or '];'
    nxt=body.find('Row::new(', i+5)
    end=body.find('\n];', i)
    e=min(x for x in [nxt,end] if x>0)
    txt=body[i:e]
    line=base+body[:i].count('\n')+1
    hdr=re.search(r'\(P::(\w+),\s*G::(\w+),\s*(\d+)\),\s*"([^"]+)",\s*([\w:."]+),\s*([\w:]+),?\s*\)',txt,re.S)
    if not hdr: print('??',line,txt[:200]); continue
    page,group,order,key,title,draw=hdr.groups()
    r=dict(line=line,page=page,group=group,order=int(order),key=key,title=title.strip('"'),draw=draw,
           sub='.sub()' in txt, windows='.windows()' in txt,
           when=re.findall(r'\.when\(([^\n]*)',txt))
    h=re.search(r'holds\((on_off|plain|private|user_data)!\(\s*(\w+)',txt)
    r['holds']=(h.group(1),h.group(2)) if h else (('value','custom') if 'Holds::Value' in txt else None)
    r['words']=re.findall(r'"([^"]+)"',re.search(r'\.words\(&\[(.*?)\]\)',txt,re.S).group(1)) if '.words(' in txt else []
    rows.append(r)
# locale
loc={}
for f in glob.glob(A+'/locales/*.yml'):
    d=yaml.safe_load(open(f))
    for k,v in d.items():
        if isinstance(v,dict): loc[k]=(v.get('zh-CN'),v.get('en'))
def fnbody(mod,fn):
    p=SP+'/'+mod+'.rs'
    try: s=open(p).read()
    except: return None,None
    m=re.search(r'fn '+fn+r'\b',s)
    if not m: return None,None
    i=m.start(); ln=s[:i].count('\n')+1
    j=s.find('\n}\n',i)
    return s[i:j], (mod+'.rs',ln)
for r in rows:
    mod,fn=r['draw'].split('::') if '::' in r['draw'] else ('?',r['draw'])
    b,ref=fnbody(mod,fn)
    r['drawref']=ref
    keys=re.findall(r't!\(\s*"([^"]+)"',b or '')
    r['tkeys']=keys
    r['zh']=loc.get(r['title'],(None,None))
json.dump(dict(rows=rows,loc=loc),open(os.path.join(HERE,'rows.json'),'w'),ensure_ascii=False,indent=0)
for r in rows: print(r['line'],r['page'],r['group'],r['key'],r['holds'],r['zh'][0],'|',r['drawref'],r['tkeys'][:6], 'W' if r['windows'] else '', r['when'])
print(len(rows))
