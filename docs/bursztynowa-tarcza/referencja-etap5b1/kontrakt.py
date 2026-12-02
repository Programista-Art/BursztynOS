#!/usr/bin/env python3
"""HOST-ONLY: propozycja 5B.1, nie parser jadra ani narzedzie wydania.
Uzywa jawnego historycznego klucza TESTOWEGO. Nie wolno go zaufac w systemie.
"""
from pathlib import Path
import argparse, hashlib, json, random, struct, time
from cryptography.hazmat.primitives import hashes, serialization
from cryptography.hazmat.primitives.asymmetric import padding
from cryptography.exceptions import InvalidSignature
ROOT = Path(__file__).resolve().parents[3]
DS = b'BURSZTYN:APP-IDENTITY:1'.ljust(32, b'\0')
DR = b'BURSZTYN:APP-RELEASE:1'.ljust(32, b'\0')
DK = b'BURSZTYN:APP-KEY:1'.ljust(32, b'\0')
MAGIC = b'BSTAID01'
MAX_IMAGE = 128 * 1024 * 1024
class Reject(Exception):
    pass

def need(condition, reason):
    if not condition:
        raise Reject(reason)

def key_id(public):
    n = public.public_numbers()
    need(n.e == 65537 and n.n.bit_length() == 2048 and n.n & 1, 'KEY_PROFILE')
    return hashlib.sha256(DK + struct.pack('<HH', 1, 1) +
                          n.n.to_bytes(256, 'big') + b'\x01\x00\x01').digest()

def decode(blob):
    # W rzeczywistym C/C++ najpierw sprawdzenie dostepnosci bufora, potem te granice.
    need(640 <= len(blob) <= 2560, 'LENGTH')
    need(blob[:8] == MAGIC, 'MAGIC')
    version, header, total, stride, count, sig, digest, keyfmt, siglen, flags = \
        struct.unpack_from('<HHIHHHHHHI', blob, 8)
    need(version == 1, 'VERSION')
    need(header == 256 and stride == 128 and 1 <= count <= 16, 'LAYOUT')
    need(total == len(blob) == 256 + 128 * count + 256, 'LENGTH')
    need((sig, digest, keyfmt, siglen, flags) == (1, 1, 1, 256, 0), 'PROFILE')
    pub, prod, kid = blob[32:64], blob[64:96], blob[96:128]
    need(any(pub) and any(prod) and any(kid), 'ZERO_ID')
    epoch, sequence, channel, arch = struct.unpack_from('<QQII', blob, 128)
    need(sequence != 0 and channel <= 2 and arch == 0x3e, 'RELEASE')
    need(blob[152:256] == bytes(104), 'RESERVED')
    entries = []
    for i in range(count):
        offset = 256 + i * 128
        component = blob[offset:offset+16]
        fmt, arch, abi, digest, size = struct.unpack_from('<HHHHQ', blob, offset+16)
        sha = blob[offset+32:offset+64]
        role, = struct.unpack_from('<I', blob, offset+64)
        need(any(component) and (not entries or entries[-1]['component'] < component), 'ORDER')
        need(fmt in (1, 2) and arch == 0x3e and abi == 1 and digest == 1, 'IMAGE_PROFILE')
        need((60 if fmt == 1 else 160) <= size <= MAX_IMAGE, 'IMAGE_SIZE')
        need(role <= 1, 'ROLE_HINT')
        need(blob[offset+68:offset+128] == bytes(60), 'RESERVED')
        need(not any(e['size'] == size and e['sha'] == sha for e in entries), 'DUPLICATE_IMAGE')
        entries.append(dict(component=component, fmt=fmt, size=size, sha=sha, role=role))
    body = blob[:-256]
    return dict(publisher=pub, product=prod, key=kid, epoch=epoch, sequence=sequence,
                channel=channel, entries=entries, body=body, signature=blob[-256:],
                release=hashlib.sha256(DR+body).digest())

def resolve(blob, image, trust, *, crypto_failure=False):
    need(image is not None, 'IMAGE_UNAVAILABLE')
    if blob is None:
        return {'status': 'NO_METADATA', 'role_granted': 0}
    doc = decode(blob)
    # Jawny pin (publisher, product, key) i domkniety zbior komponentow.
    pin = trust.get((doc['publisher'], doc['product'], doc['key']))
    need(pin is not None, 'UNAUTHORIZED_KEY')
    need(key_id(pin['public']) == doc['key'], 'TRUST_CONFIG')
    need(all(e['component'] in pin['components'] for e in doc['entries']), 'UNAUTHORIZED_COMPONENT')
    need(not crypto_failure, 'CRYPTO_FAILURE')
    try:
        pin['public'].verify(doc['signature'], DS+doc['body'], padding.PKCS1v15(), hashes.SHA256())
    except InvalidSignature:
        raise Reject('SIGNATURE')
    size, sha, fmt = image
    matches = [e for e in doc['entries'] if e['size'] == size and e['sha'] == sha and e['fmt'] == fmt]
    need(len(matches) == 1, 'IMAGE_MISMATCH')
    return dict(status='AUTHENTICATED', publisher=doc['publisher'], product=doc['product'],
                key=doc['key'], release=doc['release'], epoch=doc['epoch'], sequence=doc['sequence'],
                component=matches[0]['component'], declared_role=matches[0]['role'], role_granted=0)

def resolve_set(blobs, image, trust):
    # Dokladne duplikaty dokumentow nie tworza nowego kandydata. Bledy pozostaja widoczne.
    need(len(blobs) <= 4, 'CANDIDATE_LIMIT')
    candidates = []; errors = []
    for blob in dict.fromkeys(blobs):
        try:
            r = resolve(blob, image, trust)
            if r['status'] == 'AUTHENTICATED':
                candidates.append(r)
        except Reject as e:
            errors.append(str(e))
    need(len(candidates) <= 1, 'AMBIGUOUS')
    return candidates, errors

def build(private, publisher, product, entries, sequence=1, epoch=0, channel=0):
    count = len(entries); body = bytearray(256 + 128 * count)
    body[:8] = MAGIC
    struct.pack_into('<HHIHHHHHHI', body, 8, 1, 256, len(body)+256, 128, count, 1, 1, 1, 256, 0)
    body[32:64] = publisher; body[64:96] = product; body[96:128] = key_id(private.public_key())
    struct.pack_into('<QQII', body, 128, epoch, sequence, channel, 0x3e)
    for i, e in enumerate(sorted(entries, key=lambda e: e['component'])):
        p = 256 + 128*i; body[p:p+16] = e['component']
        struct.pack_into('<HHHHQ', body, p+16, e['fmt'], 0x3e, 1, 1, e['size'])
        body[p+32:p+64] = e['sha']; struct.pack_into('<I', body, p+64, e.get('role', 0))
    return bytes(body) + private.sign(DS+body, padding.PKCS1v15(), hashes.SHA256())

def main():
    ap = argparse.ArgumentParser(description=__doc__); ap.add_argument('--out', type=Path, required=True)
    args = ap.parse_args(); out = args.out; out.mkdir(parents=True, exist_ok=True)
    private = serialization.load_pem_private_key((ROOT/'narzedzia/aktualizacje/klucz-testowy-prywatny.pem').read_bytes(), None)
    pub = hashlib.sha256(b'TEST ONLY publisher').digest(); prod = hashlib.sha256(b'TEST ONLY Husarz product').digest()
    first = (1).to_bytes(16, 'big'); second = (2).to_bytes(16, 'big')
    # Syntetyczne obrazy do testow kontraktu. Nie dowodza poprawnosci loadera BUR.
    v1 = b'BUR\0' + bytes(range(128)); v2 = b'BUR\x02' + bytes(range(256))
    def entry(component, image, fmt, role=0):
        return dict(component=component, fmt=fmt, size=len(image), sha=hashlib.sha256(image).digest(), role=role)
    a = entry(first, v2, 2); b = entry(second, v1, 1)
    kid = key_id(private.public_key())
    trust = {(pub, prod, kid): dict(public=private.public_key(), components={first, second})}
    image = (a['size'], a['sha'], a['fmt']); doc = build(private, pub, prod, [a,b])
    tests = []
    def case(name, function, expected):
        try:
            result = function(); actual = result.get('status', 'OK') if isinstance(result, dict) else 'OK'
        except Reject as e:
            actual = str(e)
        assert actual == expected, (name, actual, expected)
        tests.append(dict(name=name, expected=expected, actual=actual, status='PASS'))
    def modified(offset, data, resign=False):
        blob = bytearray(doc); blob[offset:offset+len(data)] = data
        if resign:
            blob[-256:] = private.sign(DS+blob[:-256], padding.PKCS1v15(), hashes.SHA256())
        return bytes(blob)
    case('01_valid_main', lambda: resolve(doc, image, trust), 'AUTHENTICATED')
    case('02_valid_worker_independent_image', lambda: resolve(doc, (b['size'],b['sha'],1), trust), 'AUTHENTICATED')
    case('03_wrong_executable_size', lambda: resolve(doc, (len(v2)+1,a['sha'],2),trust), 'IMAGE_MISMATCH')
    case('04_wrong_executable_digest', lambda: resolve(doc,(len(v2),bytes(32),2),trust), 'IMAGE_MISMATCH')
    case('05_wrong_publisher_even_signed', lambda: resolve(modified(32,bytes([7])*32,True),image,trust), 'UNAUTHORIZED_KEY')
    case('06_wrong_product_even_signed', lambda: resolve(modified(64,bytes([8])*32,True),image,trust), 'UNAUTHORIZED_KEY')
    case('07_unknown_key', lambda: resolve(modified(96,bytes([9])*32,True),image,trust), 'UNAUTHORIZED_KEY')
    generic_sig = private.sign(doc[:-256],padding.PKCS1v15(),hashes.SHA256())
    case('08_generic_release_signature_reuse', lambda: resolve(doc[:-256]+generic_sig,image,trust), 'SIGNATURE')
    role_doc = build(private,pub,prod,[dict(a,role=1),b])
    case('09_declared_tarcza_role_never_granted', lambda: {'status':'PASS' if resolve(role_doc,image,trust)['role_granted']==0 else 'FAIL'}, 'PASS')
    case('10_duplicate_component', lambda: resolve(modified(384,first,True),image,trust), 'ORDER')
    case('11_duplicate_image', lambda: resolve(build(private,pub,prod,[a,dict(a,component=second)]),image,trust), 'DUPLICATE_IMAGE')
    case('12_unsupported_version', lambda: resolve(modified(8,b'\x02\0'),image,trust), 'VERSION')
    case('13_malformed_total', lambda: resolve(modified(12,struct.pack('<I',0xffffffff)),image,trust), 'LENGTH')
    case('14_count_overflow', lambda: resolve(modified(18,b'\xff\xff'),image,trust), 'LAYOUT')
    case('15_image_size_overflow', lambda: resolve(modified(280,bytes([255])*8,True),image,trust), 'IMAGE_SIZE')
    case('16_truncated_signature', lambda: resolve(doc[:-1],image,trust), 'LENGTH')
    case('17_trailing_byte', lambda: resolve(doc+b'\0',image,trust), 'LENGTH')
    case('18_signature_substitution', lambda: resolve(doc[:-256]+bytes(256),image,trust), 'SIGNATURE')
    wrong_domain = private.sign(DR+doc[:-256],padding.PKCS1v15(),hashes.SHA256())
    case('19_cross_protocol_signature',lambda:resolve(doc[:-256]+wrong_domain,image,trust),'SIGNATURE')
    case('20_missing_metadata_unsigned',lambda:resolve(None,image,trust),'NO_METADATA')
    case('21_header_reserved',lambda:resolve(modified(152,b'\x01',True),image,trust),'RESERVED')
    case('22_entry_reserved',lambda:resolve(modified(324,b'\x01',True),image,trust),'RESERVED')
    case('23_unknown_algorithm',lambda:resolve(modified(20,b'\x02\0',True),image,trust),'PROFILE')
    case('24_unknown_critical_flags',lambda:resolve(modified(28,b'\x01',True),image,trust),'PROFILE')
    case('25_image_hash_failure',lambda:resolve(doc,None,trust),'IMAGE_UNAVAILABLE')
    case('26_crypto_failure',lambda:resolve(doc,image,trust,crypto_failure=True),'CRYPTO_FAILURE')
    case('27_unenrolled_self_signature',lambda:resolve(doc,image,{}),'UNAUTHORIZED_KEY')
    case('28_unauthorized_component',lambda:resolve(doc,image,{(pub,prod,kid):dict(public=private.public_key(),components={first})}),'UNAUTHORIZED_COMPONENT')
    next_doc = build(private,pub,prod,[a,b],sequence=2)
    case('29_next_release',lambda:resolve(next_doc,image,trust),'AUTHENTICATED')
    case('30_old_release_still_crypto_valid_no_antirollback',lambda:resolve(doc,image,trust),'AUTHENTICATED')
    assert decode(doc)['release'] != decode(next_doc)['release']
    other = bytes([5])*32; trust2 = dict(trust); trust2[(pub,other,kid)]=trust[(pub,prod,kid)]
    other_doc = build(private,pub,other,[a,b])
    case('31_two_products_same_publisher',lambda:resolve(other_doc,image,trust2),'AUTHENTICATED')
    case('32_ambiguous_two_authenticated_products',lambda:resolve_set([doc,other_doc],image,trust2),'AMBIGUOUS')
    case('33_identical_document_deduplicated',lambda:resolve_set([doc,doc],image,trust),'OK')
    case('34_distinct_release_same_image_is_ambiguous',lambda:resolve_set([doc,next_doc],image,trust),'AMBIGUOUS')
    case('35_candidate_limit',lambda:resolve_set([doc]*5,image,trust),'CANDIDATE_LIMIT')
    case('36_unknown_role',lambda:resolve(modified(320,struct.pack('<I',2),True),image,trust),'ROLE_HINT')
    case('37_wrong_bur_format',lambda:resolve(doc,(a['size'],a['sha'],1),trust),'IMAGE_MISMATCH')
    case('38_zero_product',lambda:resolve(modified(64,bytes(32),True),image,trust),'ZERO_ID')
    case('39_sequence_zero',lambda:resolve(modified(136,bytes(8),True),image,trust),'RELEASE')
    bur_signature=private.sign(v2,padding.PKCS1v15(),hashes.SHA256())
    case('42_actual_bur_release_signature_reused',lambda:resolve(doc[:-256]+bur_signature,image,trust),'SIGNATURE')
    ota=b'versjaformatu=1\nwersjasystemu=1.0.0\nminimalnawersja=0.1.0\nplik=bursztyn-1.0.0.akt\nrozmiar=1\nsumasha256='+b'0'*64+b'\nkanal=stabilny\n'
    ota_signature=private.sign(ota,padding.PKCS1v15(),hashes.SHA256())
    case('43_ota_signature_reused',lambda:resolve(doc[:-256]+ota_signature,image,trust),'SIGNATURE')
    wrong_public=serialization.load_pem_public_key((ROOT/'narzedzia/aktualizacje/klucz-wydanie-publiczny.pem').read_bytes())
    case('44_mismatched_trusted_key_id',lambda:resolve(doc,image,{(pub,prod,kid):dict(public=wrong_public,components={first,second})}),'TRUST_CONFIG')
    # Complete original-byte binding: every byte, including arbitrary padding-like data.
    for content, e in [(v1,b),(v2,a)]:
        for p in range(len(content)):
            changed=bytearray(content);changed[p]^=1
            try:resolve(doc,(len(changed),hashlib.sha256(changed).digest(),e['fmt']),trust)
            except Reject as exc:assert str(exc)=='IMAGE_MISMATCH'
            else:raise AssertionError(('unbound_image_byte',p))
    for label in ('renamed.bur','other/place/copied.bur','deleted-after-launch'):
        assert resolve(doc,image,trust)['release']==decode(doc)['release']  # paths are not inputs
    for p in range(len(doc)):
        try:resolve(doc[:p],image,trust)
        except Reject:pass
        else:raise AssertionError(('accepted_truncation',p))
    for p in range(len(doc)):
        altered=bytearray(doc);altered[p]^=1
        try:resolve(bytes(altered),image,trust)
        except Reject:pass
        else:raise AssertionError(('accepted_byte_mutation',p))
    entries16=[entry((i+1).to_bytes(16,'big'),v2+bytes([i]),2) for i in range(16)]
    maximum=build(private,pub,prod,entries16);assert len(maximum)==2560 and len(decode(maximum)['entries'])==16
    rng=random.Random(0x5b01)
    for _ in range(20000):
        if rng.randrange(2):
            data=rng.randbytes(rng.randrange(2700))
        else:
            data=bytearray(doc);p=rng.randrange(len(data));data[p]^=rng.randrange(1,256);data=bytes(data)
        try:resolve(data,image,trust)
        except Reject:pass
        else:raise AssertionError('fuzz unexpectedly authenticated')
    real_entries = []
    real_images = {}
    for component, filename in [(first, 'przegladarka.bin'), (second, 'husarz_worker.bin')]:
        content = (ROOT/filename).read_bytes()
        assert content[:4] == b'BUR\x02'
        e = entry(component, content, 2); real_entries.append(e)
        real_images[filename] = dict(size=len(content), sha256=e['sha'].hex())
    real_doc = build(private, pub, prod, real_entries, sequence=3)
    for index,e in enumerate(real_entries):
        case('40_real_husarz' if index==0 else '41_real_worker',
             lambda e=e: resolve(real_doc,(e['size'],e['sha'],e['fmt']),trust),'AUTHENTICATED')
    fixtures={}
    for name, blob in [('husarz-synthetic',doc),('role-declaration',role_doc),('release-2',next_doc),('maximum',maximum),('husarz-current-build',real_doc)]:
        (out/(name+'.bin')).write_bytes(blob)
        fixtures[name]=dict(bytes=len(blob),sha256=hashlib.sha256(blob).hexdigest(),release_id=decode(blob)['release'].hex())
    (out/'signed-body.bin').write_bytes(DS+doc[:-256]);(out/'signature.bin').write_bytes(doc[-256:])
    (out/'modulus.bin').write_bytes(private.public_key().public_numbers().n.to_bytes(256,'big'))
    elapsed=[]
    for i in range(1100):
        begin=time.perf_counter_ns();resolve(doc,image,trust);duration=time.perf_counter_ns()-begin
        if i>=100:elapsed.append(duration)
    elapsed.sort()
    report=dict(scope='HOST-ONLY reference; NOT kernel implementation',tests=tests,
                complete_image_byte_changes=len(v1)+len(v2),truncations=len(doc),single_byte_mutations=len(doc),
                fuzz_inputs=20000,seed='0x5b01',maximum_document=2560,fixtures=fixtures,
                domains=dict(signature=DS.hex(),release=DR.hex(),key=DK.hex()),
                test_key_id=kid.hex(),publisher=pub.hex(),product=prod.hex(),real_images=real_images,
                timing_ns=dict(warmup=100,samples=1000,median=(elapsed[499]+elapsed[500])/2,
                               p95=elapsed[949],p99=elapsed[989],maximum=elapsed[-1]),
                not_tested=['kernel parser','PID generation lifecycle','kernel allocation failures','native authenticated UI','revocation','publisher transfer'])
    (out/'wynik.json').write_text(json.dumps(report,indent=2)+'\n')
    print(json.dumps({k:v for k,v in report.items() if k not in ('tests','fixtures')},indent=2))
    print('PASS:',len(tests),'named cases; reference only')
if __name__=='__main__':main()
