#!/usr/bin/env python3
"""Actual C++ contract tests, GCC13 + vendored crypto, hermetic host-only keys."""
from pathlib import Path
import subprocess,sys,importlib.util,json,hashlib,os,argparse
ROOT=Path(__file__).resolve().parents[1]
ap=argparse.ArgumentParser();ap.add_argument('--build-only',action='store_true');args=ap.parse_args()
OUT=ROOT/'.tarcza-test/etap5b2';OUT.mkdir(parents=True,exist_ok=True)
EVID=ROOT/'docs/bursztynowa-tarcza/dowody/etap5b2';EVID.mkdir(parents=True,exist_ok=True)
def run(cmd,**kwargs):
 return subprocess.run([str(x) for x in cmd],cwd=ROOT,check=True,env=dict(os.environ,ASAN_OPTIONS='detect_leaks=1:halt_on_error=1',UBSAN_OPTIONS='halt_on_error=1'),**kwargs)
ref=ROOT/'docs/bursztynowa-tarcza/referencja-etap5b1/kontrakt.py'
run([sys.executable,ref,'--out',OUT/'history'],stdout=(EVID/'referencja44.txt').open('w'))
old=ROOT/'docs/bursztynowa-tarcza/dowody/etap5b1/wektory'
# Wektory niezalezne od buildu: bajt w bajt. husarz-current-build.bin opisuje obrazy biezacego buildu (README 5B.1) - nizej.
CURRENT='husarz-current-build.bin'
for p in old.glob('*.bin'):
 if p.name!=CURRENT:assert (OUT/'history'/p.name).read_bytes()==p.read_bytes(),p.name
spec=importlib.util.spec_from_file_location('reference5b1',ref);m=importlib.util.module_from_spec(spec);spec.loader.exec_module(m)
from cryptography.hazmat.primitives import hashes, serialization
from cryptography.hazmat.primitives.asymmetric import padding
key=serialization.load_pem_private_key((ROOT/'narzedzia/aktualizacje/klucz-testowy-prywatny.pem').read_bytes(),None)
# Dokument biezacego buildu: historyczny wektor pozostaje przypiety (SHA-256 i release z wynik.json, podpis), a swiezy musi
# byc rowny bajt w bajt dokumentowi historycznemu, w ktorym zmieniono WYLACZNIE size/SHA obrazow, policzone tu z plikow.
pinned=json.loads((old/'wynik.json').read_text())['fixtures']['husarz-current-build'];hist=(old/CURRENT).read_bytes();hd=m.decode(hist)
assert (len(hist),hashlib.sha256(hist).hexdigest(),hd['release'].hex())==(pinned['bytes'],pinned['sha256'],pinned['release_id']),CURRENT
key.public_key().verify(hd['signature'],m.DS+hd['body'],padding.PKCS1v15(),hashes.SHA256())
images=[(ROOT/n).read_bytes() for n in ('przegladarka.bin','husarz_worker.bin')];assert len(hd['entries'])==len(images)
current=[dict(e,size=len(i),sha=hashlib.sha256(i).digest()) for e,i in zip(hd['entries'],images)]
want=m.build(key,hd['publisher'],hd['product'],current,sequence=hd['sequence'],epoch=hd['epoch'],channel=hd['channel'])
assert (OUT/'history'/CURRENT).read_bytes()==want,CURRENT
for n,e,c in zip(('przegladarka.bin','husarz_worker.bin'),hd['entries'],current):print(n,'identyczny z obrazem 5B.1' if e['sha']==c['sha'] else 'inny niz obraz 5B.1',c['size'],c['sha'].hex())
base=m.decode((old/'husarz-synthetic.bin').read_bytes());pub=base['publisher'];prod=base['product'];kid=base['key'];entries=base['entries']
for e in entries:e['role']=0
fixtures={'valid':(old/'husarz-synthetic.bin').read_bytes(),'maximum':(old/'maximum.bin').read_bytes(),'real':(old/'husarz-current-build.bin').read_bytes(),
 'next':m.build(key,pub,prod,entries,sequence=2),'channel':m.build(key,pub,prod,entries,channel=2),
 'role':m.build(key,pub,prod,[dict(entries[0],role=1),entries[1]]),'wrong-product':m.build(key,pub,bytes([4])*32,entries)}
for name,blob in fixtures.items():(OUT/(name+'.bin')).write_bytes(blob)
# Cross-protocol signature misuse fixtures (host-only, test key only).
valid_body=fixtures['valid'][:-256]
v2_synth=b'BUR\x02'+bytes(range(256))
ota_manifest=b'wersjaformatu=1\nwersjasystemu=1.0.0\nminimalnawersja=0.1.0\nplik=bursztyn-1.0.0.akt\nrozmiar=1\nsumasha256='+b'0'*64+b'\nkanal=stabilny\n'
cross_proto={
 'sig-no-domain':valid_body+key.sign(valid_body,padding.PKCS1v15(),hashes.SHA256()),
 'sig-release-domain':valid_body+key.sign(m.DR+valid_body,padding.PKCS1v15(),hashes.SHA256()),
 'sig-bur-release':valid_body+key.sign(v2_synth,padding.PKCS1v15(),hashes.SHA256()),
 'sig-ota-manifest':valid_body+key.sign(ota_manifest,padding.PKCS1v15(),hashes.SHA256()),
}
for name,blob in cross_proto.items():(OUT/(name+'.bin')).write_bytes(blob)
def arr(data):return '{'+','.join(str(x) for x in data)+'}'
head='#pragma once\n#include <stdint.h>\n'
head+='inline constexpr uint8_t expected_key[32]='+arr(kid)+';\n'
for name,blob in fixtures.items():
 doc=m.decode(blob)
 for suffix,value in [('release',doc['release']),('preimage',hashlib.sha256(m.DS+doc['body']).digest())]:head+='inline constexpr uint8_t expected_'+name.replace('-','_')+'_'+suffix+'[32]='+arr(value)+';\n'
(OUT/'expected.h').write_text(head)
(OUT/'modulus.bin').write_bytes(key.public_key().public_numbers().n.to_bytes(256,'big'))
# Full-result independent expected values, including actual properties, channel and revision.
(EVID/'wektory-nowe.json').write_text(json.dumps({name:dict(bytes=len(blob),sha256=hashlib.sha256(blob).hexdigest(),release=m.decode(blob)['release'].hex(),channel=m.decode(blob)['channel'],epoch=m.decode(blob)['epoch'],sequence=m.decode(blob)['sequence'],actual_architecture=62,actual_abi=1,trust_revision=37) for name,blob in fixtures.items()},indent=2)+'\n')
incs=['-I.','-Ijadro/fs','-Ijadro/bws','-I'+str(OUT),'-Itesty/tozsamosc_produktu','-Ibiblioteki/mbedtls/include','-DMBEDTLS_CONFIG_FILE="host_config.h"']
flags=['-O1','-g','-fno-pie','-fno-omit-frame-pointer','-fsanitize=address,undefined','-ffunction-sections','-fdata-sections']
objs=[]
for name in ['rsa','rsa_internal','bignum','sha256','md','oid','platform_util','constant_time']:
 obj=OUT/(name+'.o');run(['gcc-13','-std=c99',*flags,*incs,'-include','limits.h','-c','biblioteki/mbedtls/library/'+name+'.c','-o',obj]);objs.append(obj)
wrap=['mbedtls_sha256_starts_ret','mbedtls_sha256_update_ret','mbedtls_sha256_finish_ret','mbedtls_rsa_import_raw','mbedtls_rsa_complete','mbedtls_rsa_check_pubkey','mbedtls_rsa_rsassa_pkcs1_v15_verify']
cpp=['g++-13','-std=c++17',*flags,*incs,'-no-pie']
link=[*objs,*['-Wl,--wrap='+x for x in wrap],'-Wl,--gc-sections']
cmd=[*cpp,'testy/tozsamosc_produktu/host.cpp','testy/tozsamosc_produktu/hooks.cpp','jadro/fs/tozsamosc_produktu.cpp',*link,'-o',OUT/'host']
run(cmd)
(OUT/'build.json').write_text(json.dumps(dict(cpp=cpp,link=[str(x) for x in link],command=[str(x) for x in cmd]),indent=2)+'\n')
if not args.build_only:
 run([OUT/'host',OUT])
 (EVID/'benchmark-sanitized.json').write_bytes((OUT/'benchmark.json').read_bytes())
 # Optimized (-O2, non-sanitized) host benchmark with identical allocation tracking.
 o2_flags=['-O2','-g','-fno-pie','-ffunction-sections','-fdata-sections']
 o2_objs=[]
 for name in ['rsa','rsa_internal','bignum','sha256','md','oid','platform_util','constant_time']:
  obj=OUT/(name+'-o2.o');run(['gcc-13','-std=c99',*o2_flags,*incs,'-include','limits.h','-c','biblioteki/mbedtls/library/'+name+'.c','-o',obj]);o2_objs.append(obj)
 o2_link=[*o2_objs,*['-Wl,--wrap='+x for x in wrap],'-Wl,--gc-sections']
 run(['g++-13','-std=c++17',*o2_flags,*incs,'-no-pie','-DBENCH_ENV_LABEL="host GCC13 -O2 (non-sanitized), not guest or hardware"','-DBENCH_OUT_NAME="benchmark-o2.json"','testy/tozsamosc_produktu/host.cpp','testy/tozsamosc_produktu/hooks.cpp','jadro/fs/tozsamosc_produktu.cpp',*o2_link,'-o',OUT/'host-o2'])
 run([OUT/'host-o2',OUT])
 (EVID/'benchmark-o2.json').write_bytes((OUT/'benchmark-o2.json').read_bytes())
 sys.path.insert(0,str(ROOT/'testy/tozsamosc_produktu'))
 from oracle import resolve
 results=json.loads((OUT/'full-results.json').read_text());expected={}
 for name,actual_result in results.items():
  blob=fixtures[name];doc=m.decode(blob);e=doc['entries'][0]
  sc={(doc['publisher'],doc['product'],doc['key'],entry['component']) for entry in doc['entries']}
  actual=(1,e['size'],e['sha'],e['fmt'],62,1)
  expected[name]=resolve(m,blob,actual,{kid:key.public_key()},sc,37)
  assert actual_result==expected[name],(name,actual_result,expected[name])
  try:resolve(m,blob,(*actual[:-1],2),{kid:key.public_key()},sc,37)
  except AssertionError:pass
  else:raise AssertionError('oracle accepted actual ABI mismatch')
 (EVID/'pelne-wyniki-oracle.json').write_text(json.dumps(expected,indent=2)+'\n')
 print('PASS: independent full-result oracle, channel/ABI/revision + every authoritative field')
