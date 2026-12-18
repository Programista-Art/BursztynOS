#!/usr/bin/env python3
"""Inspect a final ISO (or extracted directory). Never emit secret values.
Requires xorriso/file and mtools for ISO/EFI extraction and file typing.
JSON is the audit baseline. EFI members use container.img!/member paths.
Third-party GRUB relocatable modules require symbol tables: explicit path exception.
"""
import argparse, hashlib, json, pathlib, re, struct, subprocess, sys, tempfile

sys.path.insert(0, str(pathlib.Path(__file__).resolve().parent))
import galeria_skaner

def sha(data): return hashlib.sha256(data).hexdigest()
def run(*args): return subprocess.check_output(args, stderr=subprocess.DEVNULL).decode('utf-8','replace')
SECRET = {
 'private-key': rb'-----BEGIN (?:RSA |EC |OPENSSH |DSA |ENCRYPTED )?PRIVATE KEY-----[\r\n]+[A-Za-z0-9+/=\r\n]{40,}-----END (?:RSA |EC |OPENSSH |DSA |ENCRYPTED )?PRIVATE KEY-----',
 'github-token': rb'\b(?:gh[pousr]_[A-Za-z0-9]{36,255}|github_pat_[A-Za-z0-9_]{60,255})\b',
 'aws-access-key': rb'\b(?:AKIA|ASIA)[A-Z0-9]{16}\b',
 'credential-url': rb'[a-zA-Z]+://[^\s/:]{1,80}:[^\s/@]{1,100}@',
}
PATH = re.compile(rb'(?:/(?:home|workspace|build|src|tmp|mnt)/[^\s\x00]{1,240}|[A-Za-z]:[\\/]Users[\\/][^\s\x00]{1,240})')
SOURCE = re.compile(rb'\b[A-Za-z_][A-Za-z0-9_./-]{2,}\.(?:cpp|hpp|asm|c|h|S)\b')
PUBLIC_SOURCE_ALLOWLIST = {b'extronic16B_unicode.h'}
DIAG = (b'[ABS MAP]', b'[VINPUT FORENSIC]', b'BURSZTYNDIAGABSMAP', b'BURSZTYNDIAGVIRTIOINPUTFORENSIC')
BAD_SUFFIX = {'.o','.obj','.a','.map','.sym','.pdb','.debug','.dSYM','.gcda','.gcno','.log','.bak','.tmp','.cpp','.hpp','.c','.h','.asm','.S','.py','.su','.d'}
BAD_DIR = {'tests','debug','tmp','logs','symbols','build','.bsf-test','.virtiotest','.wm-test','.husarz-test','.git','.release-private','.release-audit'}
GRUB_RUNTIME_OBJECTS = {'boot/grub/i386-pc/efiemu32.o','boot/grub/i386-pc/efiemu64.o'}

def elf(data):
 if not data.startswith(b'\x7fELF'): return None
 if data[5] != 1 or data[4] not in (1,2): return {'unsupported': True}
 wide=data[4]==2
 h=struct.unpack_from('<16sHHIQQQIHHHHHH' if wide else '<16sHHIIIIIHHHHHH',data)
 off, entsz, count, names=h[6],h[11],h[12],h[13]
 sections=[struct.unpack_from('<IIQQQQIIQQ' if wide else '<IIIIIIIIII',data,off+i*entsz) for i in range(count)]
 st=sections[names]; strings=data[st[4]:st[4]+st[5]]
 result=[]
 for s in sections:
  name=strings[s[0]:].split(b'\0',1)[0].decode('ascii','replace')
  result.append(dict(name=name,type=s[1],flags=s[2],size=s[5],offset=s[4],entries=s[5]//s[9] if s[9] else 0))
 return {'type':h[1], 'sections':result,'symbols':sum(s['entries'] for s in result if s['type'] in (2,11)), 'debug_bytes':sum(s['size'] for s in result if s['name'].startswith(('.debug','.zdebug','.stab')))}

def pe(data):
 """Read COFF symbols and the PE debug directory, including stripped EFI files."""
 if not data.startswith(b'MZ'): return None
 off=struct.unpack_from('<I',data,0x3c)[0]
 if data[off:off+4] != b'PE\0\0': raise ValueError('invalid PE signature')
 symoff, symbols=struct.unpack_from('<II',data,off+12)
 opt=off+24
 magic=struct.unpack_from('<H',data,opt)[0]
 if magic not in (0x10b,0x20b): raise ValueError('unsupported PE optional header')
 base=opt+(112 if magic==0x20b else 96)
 count=struct.unpack_from('<I',data,base-4)[0]
 debug_rva, debug_size=struct.unpack_from('<II',data,base+6*8) if count>6 else (0,0)
 return dict(symbols=symbols,symbol_offset=symoff,debug_rva=debug_rva,debug_bytes=debug_size)

def brb_gallery_identity(artifact):
 """Tożsamość galerii w podstawowej przestrzeni wyłącznie lokalnego ISO BRB."""
 from brb.waliduj_iso_brb import Blad, deskryptory, drzewo_iso, u32
 if not artifact.is_file() or artifact.name != 'BursztynOS-BRB-Live-DEV.iso':
  raise ValueError('Tryb BRB wymaga lokalnej nazwy ISO')
 data=artifact.read_bytes()
 try:
  pvds=[d for t, _, d in deskryptory(data) if t==1]
  if len(pvds)!=1 or pvds[0][40:72].decode('ascii').rstrip()!='BURSZTYN_BRB_DEV':
   raise ValueError('Tryb BRB wymaga etykiety deweloperskiej ISO')
  root=pvds[0][156:190]
  tree=drzewo_iso(data,u32(root,2),u32(root,10))
 except Blad as exc:
  raise ValueError('Niepoprawne drzewo ISO BRB') from exc
 names=[path.upper() for path, _ in tree]
 if len(names)!=len(set(names)):
  raise ValueError('Niejednoznaczne nazwy w podstawowej przestrzeni ISO BRB')
 gallery={}
 for path, entry in tree:
  if path.upper()!='/BOOT/ZDJECIA.PAK':continue
  start=entry['lba']*2048
  end=start+entry['rozmiar']
  if path!='/BOOT/ZDJECIA.PAK' or entry['katalog'] or end>len(data):
   raise ValueError('Niejednoznaczna galeria w podstawowej przestrzeni ISO BRB')
  gallery[path[1:]]=sha(data[start:end])
 return gallery

def inspect(root, scan_efi=True, *, brb_gallery=None):
 inventory=[]; findings=[]; baselines=[]
 paths_to_scan=sorted(root.rglob('*'))
 gallery_ok=False
 if brb_gallery is not None:
  aliases=[p.relative_to(root).as_posix() for p in paths_to_scan
           if p.relative_to(root).as_posix().lower()=='boot/zdjecia.pak']
  gallery_ok=(aliases==list(brb_gallery)
              and all((root/path).is_file() and not (root/path).is_symlink() for path in aliases))
  if not gallery_ok:
   findings.append(dict(path='BOOT/ZDJECIA.PAK',kind='gallery-path-ambiguous'))
 for p in paths_to_scan:
  rel=p.relative_to(root).as_posix()
  if p.is_symlink():
   findings.append(dict(path=rel,kind='symlink'));continue
  if not p.is_file():continue
  data=p.read_bytes(); typ=run('file','-b',str(p)).strip()
  try: e=elf(data); portable=pe(data)
  except (struct.error, IndexError, ValueError):
   findings.append(dict(path=rel,kind='malformed-executable'))
   e=None; portable=None
  inventory.append(dict(path=rel,size=len(data),sha256=sha(data),type=typ,magic=data[:16].hex(),executable=bool(e or data.startswith((b'MZ',b'BUR\0',b'BUR\x02'))),compression=next((x for x in ('gzip','XZ','bzip2','compressed') if x in typ),None)))
  def issue(kind,**kw):findings.append(dict(path=rel,kind=kind,**kw))
  if (p.suffix in BAD_SUFFIX and rel not in GRUB_RUNTIME_OBJECTS) or BAD_DIR.intersection(pathlib.PurePosixPath(rel).parts):issue('development-file')
  # Kontener galerii BZP3 (boot/zdjecia.pak): naglowek, tabela i nazwy oraz segmenty metadanych zdjec sa skanowane
  # jak kazdy tekst; dane pikseli sa walidowane wg formatu zdjecia (galeria_skaner.py), nie skanowane jako tekst.
  # Niepoprawny kontener lub wpis => finding + skan SUROWYCH bajtow (nic nie jest pomijane po cichu).
  blobs=[(None,data)]
  legacy_gallery=brb_gallery is None and rel=='boot/zdjecia.pak' and data[:4]==b'BZP3'
  brb_candidate=brb_gallery is not None and gallery_ok and rel in brb_gallery
  brb_verified=brb_candidate and sha(data)==brb_gallery[rel]
  if brb_candidate and not brb_verified:issue('gallery-identity-mismatch')
  if legacy_gallery or brb_verified:
   regions,problems,entry_count=galeria_skaner.skanuj(data)
   if regions is None:
    for _,why in problems:issue('gallery-container-invalid',reason=why)
   else:
    for entry,why in problems:issue('gallery-entry-invalid',entry=entry,reason=why)
    blobs=regions
    inventory[-1]['gallery']=dict(container='BZP3',scanned_regions=len(regions),scanned_bytes=sum(len(b) for _,b in regions),entries=entry_count)
  paths=[]
  for label,blob in blobs:
   def at(kind,**kw):
    if label:kw['region']=label
    issue(kind,**kw)
   for category,pattern in SECRET.items():
    for m in re.finditer(pattern,blob):at('secret-pattern',category=category,offset=m.start(),fingerprint=sha(m.group())[:16])
   for m in PATH.finditer(blob):
    paths.append(dict(offset=m.start(),value=m.group().decode('utf-8','replace')))
    # No raw suspect strings in reports; paths are represented by fingerprints.
    at('source-path',offset=m.start(),fingerprint=sha(m.group())[:16])
  if e:
   if e.get('unsupported'):issue('unsupported-elf')
   else:
    parts=pathlib.PurePosixPath(rel).parts
    grub_module=(e['type']==1 and len(parts)==4 and parts[:2]==('boot','grub') and parts[2] in ('i386-pc','x86_64-efi') and (p.suffix=='.mod' or rel in GRUB_RUNTIME_OBJECTS))
    for s in e['sections']:
     if s['name'].startswith(('.debug','.zdebug','.stab')) or s['name'] in ('.line','.gnu_debuglink','.gnu_debugdata'):issue('debug-section',section=s['name'],size=s['size'])
     if s['type'] in (2,11) and not grub_module:issue('symbol-table',section=s['name'],count=s['entries'])
  if portable:
   if portable['symbols']:issue('symbol-table',section='COFF',count=portable['symbols'])
   if portable['debug_bytes']:issue('debug-section',section='PE debug directory',size=portable['debug_bytes'])
  scan_data=b'\n'.join(blob for _,blob in blobs)
  for marker in DIAG:
   if marker in scan_data:issue('diagnostic-marker',marker=marker.decode())
  ss=re.findall(rb'[\x20-\x7e]{4,}',scan_data)
  src_ext=sum(bool(any(m.group() not in PUBLIC_SOURCE_ALLOWLIST for m in SOURCE.finditer(s))) for s in ss)
  baselines.append(dict(path=rel,strings=len(ss),source_extensions=src_ext,paths=len(paths),likely_identifiers=sum(bool(re.search(rb'_Z\w+|\b\w+::\w+|\b(?:scheduler|paging|syscall|virtio|BursztynUI|Husarz|PZB|BWS)\w*',s)) for s in ss),debug_test_assert=sum(bool(re.search(rb'\b(?:DEBUG|TEST|ASSERT)\b',s)) for s in ss),private_repo=sum(b'/Burstzyn/BursztynOS' in s for s in ss),elf=e,pe=portable))
 # GRUB's EFI boot filesystem is a second shipped filesystem. Scanning only
 # its raw bytes misses file names, symbol tables and other member metadata.
 if scan_efi:
  for p in sorted(root.rglob('efi.img')):
   if not p.is_file() or p.is_symlink(): continue
   prefix=p.relative_to(root).as_posix()+'!/'
   with tempfile.TemporaryDirectory(prefix='bursztyn-efi-') as td:
    try:
     subprocess.run(['mcopy','-s','-i',str(p.resolve()),'::*',td],
                    check=True,stdout=subprocess.DEVNULL,stderr=subprocess.DEVNULL,
                    timeout=60)
     nested=inspect(pathlib.Path(td),scan_efi=False,brb_gallery={} if brb_gallery is not None else None)
     if not nested['inventory']:
      findings.append(dict(path=prefix,kind='empty-efi-filesystem'))
     for key, target in [('inventory',inventory),('findings',findings),
                         ('string_baseline',baselines)]:
      for item in nested[key]:
       item['path']=prefix+item['path']; target.append(item)
    except (OSError,subprocess.SubprocessError):
     findings.append(dict(path=prefix,kind='efi-extraction-failed'))
 return dict(inventory=inventory,findings=findings,string_baseline=baselines)

def main():
 ap=argparse.ArgumentParser(description=__doc__);ap.add_argument('artifact',type=pathlib.Path);ap.add_argument('--output',type=pathlib.Path,required=True);ap.add_argument('--report-only',action='store_true');ap.add_argument('--brb-dev-iso9660',action='store_true',help='Wyłącznie lokalne ISO BRB: zweryfikowana galeria w podstawowej przestrzeni ISO 9660');a=ap.parse_args()
 if not a.artifact.exists(): ap.error('artifact does not exist')
 brb_gallery=None
 if a.brb_dev_iso9660:
  if a.report_only:ap.error('Tryb BRB wymaga rygorystycznego kodu wyjścia')
  try:brb_gallery=brb_gallery_identity(a.artifact)
  except (OSError,ValueError,struct.error) as exc:ap.error(str(exc))
 with tempfile.TemporaryDirectory(prefix='bursztyn-release-') as td:
  root=a.artifact
  if root.is_file():
   dest=pathlib.Path(td)/'iso'
   if root.suffix.lower()=='.iso':run('xorriso','-osirrox','on','-indev',str(root),'-extract','/',str(dest))
   else:dest.mkdir(parents=True,exist_ok=True);(dest/root.name).write_bytes(root.read_bytes())
   root=dest
  result=inspect(root,brb_gallery=brb_gallery)
  if not result['inventory']: result['findings'].append(dict(path='.',kind='empty-artifact'))
  result['artifact_sha256']=sha(a.artifact.read_bytes()) if a.artifact.is_file() else None
  a.output.parent.mkdir(parents=True,exist_ok=True);a.output.write_text(json.dumps(result,indent=2)+'\n')
  print(f"Release audit: {len(result['inventory'])} files, {len(result['findings'])} findings; {a.output}")
  return 0 if a.report_only or not result['findings'] else 1
if __name__=='__main__':raise SystemExit(main())
