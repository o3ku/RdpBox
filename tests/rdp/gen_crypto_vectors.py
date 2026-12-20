from nacl.secret import SecretBox
from nacl.public import PrivateKey, Box
from nacl.signing import SigningKey
from nacl.bindings import crypto_box_beforenm
import hashlib

key = bytes(range(32))
nonce = bytes(range(24))
pt = b'RdpBox tunnel test vector: hello relay'
ct = SecretBox(key).encrypt(pt, nonce).ciphertext
print('SECRETBOX key=', key.hex())
print('  nonce=', nonce.hex())
print('  pt=', pt.hex())
print('  ct=', ct.hex())

# crypto_box with zero nonce, as create_symmetric_key_msg does:
# sender holds ephemeral sk2, seals to the peer's pk.
theirSk = PrivateKey.generate()
theirPk = theirSk.public_key
ourSk = PrivateKey.generate()
box = Box(ourSk, theirPk)
ct2 = box.encrypt(pt, b'\x00' * 24).ciphertext
print('BOX theirPk=', bytes(theirPk).hex())
print('  ourSk=', bytes(ourSk).hex())
print('  ourPk=', bytes(ourSk.public_key).hex())
print('  theirSk=', bytes(theirSk).hex())
print('  ct=', ct2.hex())
print('BEFORENM', crypto_box_beforenm(bytes(theirPk), bytes(ourSk)).hex())

s = SigningKey.generate()
signed = s.sign(pt)
print('SIGN pub=', s.verify_key.encode().hex())
print('  msg=', pt.hex())
print('  signed=', signed.signature.hex())
print('SHA256', hashlib.sha256(key + pt).hexdigest())
