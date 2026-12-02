"""Independent 5B.2 oracle extending the frozen 5B.1 model; no production import."""
import hashlib
from cryptography.hazmat.primitives import hashes
from cryptography.hazmat.primitives.asymmetric import padding

def resolve(reference, blob, actual, keys, scopes, revision):
    doc=reference.decode(blob)
    key=keys[doc['key']]
    assert reference.key_id(key)==doc['key']
    for e in doc['entries']:
        assert (doc['publisher'],doc['product'],doc['key'],e['component']) in scopes
    key.verify(doc['signature'],reference.DS+doc['body'],padding.PKCS1v15(),hashes.SHA256())
    # actual = algorithm, size, complete SHA, BUR format, actual architecture, validated ABI.
    algorithm,size,digest,fmt,architecture,abi=actual
    matches=[e for e in doc['entries'] if algorithm==1 and e['size']==size and e['sha']==digest
             and e['fmt']==fmt and architecture==62 and abi==1]
    assert len(matches)==1
    e=matches[0]
    return dict(publisher=doc['publisher'].hex(),product_local=doc['product'].hex(),component=e['component'].hex(),
                authorized_key=doc['key'].hex(),release_id=hashlib.sha256(reference.DR+doc['body']).hexdigest(),
                epoch=doc['epoch'],sequence=doc['sequence'],channel=doc['channel'],role_hint=e['role'],trust_revision=revision)
