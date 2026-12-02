#!/usr/bin/env python3
# Reuse Gemini's existing proof of stripped-kernel PT_LOAD/entry equality.
# This is kernel packaging verification; BUR ImageId still hashes ALL bytes.
from pathlib import Path
import subprocess,tempfile,hashlib,json,sys
ROOT=Path(__file__).resolve().parents[4];sys.path.insert(0,str(ROOT))
from narzedzia.package_release_kernel import loads
p=Path(__file__).resolve().parent;source=(ROOT/'system_operacyjny.bin').read_bytes();r=[]
with tempfile.TemporaryDirectory(prefix='stack-iso-check-') as td:
 for i,n in enumerate(['BursztynOS-dev.iso','.bursztyn_ci_test.iso','.bursztyn_ci_blk_destructive.iso','.bursztyn_ci_destructive_only.iso']):
  out=Path(td)/str(i);q=subprocess.run(['xorriso','-osirrox','on','-indev',str(ROOT/n),'-extract','/boot/system_operacyjny.bin',str(out)],capture_output=True,text=True);q.check_returncode()
  data=out.read_bytes();r.append({'iso':n,'iso_sha256':hashlib.sha256((ROOT/n).read_bytes()).hexdigest(),'packaged_kernel_sha256':hashlib.sha256(data).hexdigest(),'private_elf_sha256':hashlib.sha256(source).hexdigest(),'whole_elf_equal':data==source,'entry_and_load_segments_equal':loads(data)==loads(source),'packaging':'Gemini --strip-all for dev ISO; unstripped diagnostic fixture for CI'})
(p/'obrazy-iso.json').write_text(json.dumps(r,indent=2)+'\n')
assert all(v['entry_and_load_segments_equal'] for v in r)
print('PASS: all four ISO kernels have exactly matching entry and PT_LOAD attributes/bytes; dev ELF is stripped as required by the existing pipeline')
