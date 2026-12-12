#!/usr/bin/env python3
"""unbundle.py esp.bin DIR: the parts of the firmware bundle (mkbundle.py) as files, by name (host tests)."""
import struct, sys

b = open(sys.argv[1], 'rb').read()
assert b[:4] == b'EFB1'
for k in range(struct.unpack_from('<I', b, 4)[0]):
    e = b[8 + 48 * k:56 + 48 * k]
    name = e[:16].rstrip(b'\0').decode()
    off, ln = struct.unpack_from('<2I', e, 16)
    open('%s/%s' % (sys.argv[2], name), 'wb').write(b[off:off + ln])
