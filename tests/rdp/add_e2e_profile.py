"""Adds a profile that falls back to the RustDesk tunnel to profiles.json.
The RDP host is deliberately unreachable so the sequence goes: address
timeout -> tunnel. RDP credentials are left empty (FreeRDP will prompt).
usage: add_e2e_profile.py <rustdesk id> <rustdesk password>"""
import base64, ctypes, json, os, shutil, sys
from ctypes import wintypes


class DATA_BLOB(ctypes.Structure):
    _fields_ = [('cbData', wintypes.DWORD), ('pbData', ctypes.POINTER(ctypes.c_char))]


def dpapi_protect(text):
    # RdpBox stores base64(CryptProtectData(utf16le(plaintext))).
    data = text.encode('utf-16-le')
    buf = ctypes.create_string_buffer(data, len(data))
    blob_in = DATA_BLOB(len(data), ctypes.cast(buf, ctypes.POINTER(ctypes.c_char)))
    blob_out = DATA_BLOB()
    ok = ctypes.windll.crypt32.CryptProtectData(ctypes.byref(blob_in), None, None, None, None, 0, ctypes.byref(blob_out))
    if not ok:
        raise OSError('CryptProtectData failed')
    try:
        return base64.b64encode(ctypes.string_at(blob_out.pbData, blob_out.cbData)).decode()
    finally:
        ctypes.windll.kernel32.LocalFree(blob_out.pbData)


p = os.path.expandvars(r'%APPDATA%\RdpBox\profiles.json')
shutil.copy(p, p + '.rdpbox-bak')
d = json.load(open(p, encoding='utf-8'))
d['profiles'] = [x for x in d['profiles'] if x.get('name') != 'tunnel-e2e']
d['profiles'].append({
    'name': 'tunnel-e2e',
    'host': '10.255.255.1', 'port': 3389,
    'extraAddresses': [],
    'username': sys.argv[3] if len(sys.argv) > 3 else '', 'passwordProtected': dpapi_protect(sys.argv[3]) if len(sys.argv) > 3 else '',
    'domain': '',
    'clipboardEnabled': True, 'ignoreCertificate': True, 'fullScreenOnConnect': False,
    'lastConnectedAt': '',
    'rustdeskId': sys.argv[1], 'rustdeskPasswordProtected': dpapi_protect(sys.argv[2]),
})
json.dump(d, open(p, 'w', encoding='utf-8'), indent=4, ensure_ascii=False)
print('profile added; total', len(d['profiles']))
