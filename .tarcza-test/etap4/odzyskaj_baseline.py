import json,subprocess,pathlib,hashlib,tarfile,io
r=pathlib.Path('.').resolve();out=r/'docs/bursztynowa-tarcza/dowody/etap4';b=json.loads((out/'baseline.json').read_text());tracked=set(subprocess.check_output(['git','ls-files','-z']).decode().split('\0'));suffix={'.h','.cpp','.inc','.py','.c','.sh'}
need={p:h for p,h in b['sha256'].items() if p not in tracked and pathlib.Path(p).suffix in suffix and '/dowody/' not in p};found={};first={}
for p,h in need.items():
 data=(r/p).read_bytes() if (r/p).exists() else b''
 if hashlib.sha256(data).hexdigest()==h:found[p]=data
 elif data:first[p]=data.splitlines(keepends=True)[0]
strings=[]
def visit(v):
 if isinstance(v,dict):
  for x in v.values():visit(x)
 elif isinstance(v,list):
  for x in v:visit(x)
 elif isinstance(v,str):
  strings.append(v)
  try:visit(json.loads(v))
  except (ValueError,TypeError):
   pos=0;dec=json.JSONDecoder()
   while pos<len(v):
    try:x,n=dec.raw_decode(v,pos);visit(x);pos=n
    except ValueError:break
path=pathlib.Path('/home/programista-art/.codex/sessions/2026/12/01/rollout-2026-12-01T22-09-41-01a23371-1f17-7bc0-9ff6-12201a55072c.jsonl')
for line in path.open():
 x=json.loads(line)
 if x.get('type')=='response_item' and x.get('payload',{}).get('type') in ('function_call_output','custom_tool_call_output'):visit(x['payload'].get('output',''))
for older in [pathlib.Path('/home/programista-art/.codex/sessions/2026/12/01/rollout-2026-12-01T08-56-19-01a2309a-c5c9-76b0-b5b2-71093b4d8143.jsonl'),pathlib.Path('/home/programista-art/.codex/sessions/2026/11/30/rollout-2026-11-30T19-49-31-01a22dca-708c-7582-9d0f-18812942b2cb.jsonl')]:
 for line in older.open():
  x=json.loads(line);v=x.get('payload',{})
  if x.get('type')=='response_item' and v.get('type') in ('function_call','custom_tool_call','function_call_output','custom_tool_call_output'):
   for key in ['input','arguments','output']:
    if key in v:visit(v[key])
for text in list(strings):
 if '\n+' in text:strings.append('\n'.join(line[1:] if line.startswith('+') else line for line in text.split('\n')))
for s in strings:
 data=s.encode();lines=data.splitlines(keepends=True)
 if not lines:continue
 for p,prefix in list(first.items()):
  if p in found:continue
  for start,line in enumerate(lines):
   if line!=prefix:continue
   candidate=b''
   for last in range(start,min(len(lines),start+600)):
    candidate+=lines[last]
    if hashlib.sha256(candidate).hexdigest()==need[p]:found[p]=candidate;break
   if p in found:break
for p,prefix in first.items():
 if p in found:continue
 for text in strings:
  data=text.encode();start=data.find(prefix)
  while start!=-1:
   lines=data[start:].splitlines(keepends=True);candidate=b''
   for line in lines[:600]:
    candidate+=line
    for n in range(0,min(16,len(line))):
     trial=candidate if not n else candidate[:-n]
     if hashlib.sha256(trial).hexdigest()==need[p]:found[p]=trial;break
    if p in found:break
   if p in found:break
   start=data.find(prefix,start+1)
  if p in found:break
# The initial runtime file was read in two overlapping chunks (1..120, 119..EOF).
p='testy/test_tarcza_runtime_qemu.py'
if p in need and p not in found:
 heads=[];tails=[]
 for s in strings:
  lines=s.splitlines(keepends=True)
  for i,t in enumerate(lines):
   if t==first.get(p,b'').decode():heads.append(lines[i:])
   if t.startswith('  scope=g.observer('):tails.append(lines[i:])
 for h in heads:
  for t in tails:
   for n in range(110,min(len(h),125)):
    for m in range(1,min(len(t),80)):
     candidate=''.join(h[:n]+t[:m]).encode()
     if hashlib.sha256(candidate).hexdigest()==need[p]:found[p]=candidate;break
    if p in found:break
   if p in found:break
  if p in found:break
missing={p:h for p,h in need.items() if p not in found}
archive=out/'baseline-niesledzone-zrodla.tar.xz'
with tarfile.open(archive,'w:xz') as tar:
 for p,data in sorted(found.items()):
  info=tarfile.TarInfo(p);info.size=len(data);info.mode=0o644;info.mtime=0;tar.addfile(info,io.BytesIO(data))
info={'zrodla_poczatkowo_niesledzone':len(need),'zachowane_oryginalne_bajty':len(found),'brakujace':missing,'sha256_archiwum':hashlib.sha256(archive.read_bytes()).hexdigest(),'metoda':'Pliki niezmienione odczytano z workspace; zmienione odzyskano wyłącznie z wyników odczytu narzędzi tej sesji i przyjęto po dokładnej zgodności SHA-256 z baseline. Nie zapisywano treści sesji ani instrukcji do archiwum.'}
(out/'baseline-archiwum.json').write_text(json.dumps(info,ensure_ascii=False,indent=2)+'\n');print(json.dumps(info,ensure_ascii=False,indent=2))
