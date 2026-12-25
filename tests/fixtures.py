# Reserved test ranges only. No account or production API needed.
from pathlib import Path
def field(tag, data):
    return bytes([tag, len(data)]) + data
for name, record in [('geoip', b'\x0a\x04\xc0\x00\x02\x00\x10\x18'),
                     ('geosite', b'\x08\x02' + field(18, b'example.test'))]:
    Path(name+'.dat').write_bytes(field(10, field(10,b'AGREEVPN') + field(18, record)))
