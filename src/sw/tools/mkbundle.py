#!/usr/bin/env python3
"""mkbundle: the firmware bundle of ESP Flash (roms/esp.bin, loaded into the SRAM by ef_img).

Layout (little endian): "EFB1", u32 count, then count entries of 48 bytes
  { char name[16]; u32 off, len, zoff, zlen; u8 md5[16]; }
off / zoff from the bundle start, zlen 0 = no deflated copy; the data aligned to 4. md5 of the raw data. The
deflated copies (zlib level 9, for the stub's FLASH_DEFL_*) exist for boot / user1_* / init_data / blank.

  mkbundle.py FW_DIR OUT
"""
import base64, hashlib, json, os, struct, sys, zlib

FILES = [  # name, file in FW_DIR/at176, deflated copy
    ("boot", "boot_v1.7.bin", True),
    ("user1_1024", "user1.1024.new.2.bin", True),
    ("user1_2048", "user1.2048.new.5.bin", True),
    ("init_data", "esp_init_data_default_v08.bin", True),
    ("blank", "blank.bin", True),
]
VERSION = b"AT 1.7.6.0  SDK 3.0.6"


def entries(fw):
    out = []
    for name, fn, z in FILES:
        out.append((name, open(os.path.join(fw, "at176", fn), "rb").read(), z))
    stub = json.load(open(os.path.join(fw, "stub_flasher_8266.json")))
    out.append(("stub_text", base64.b64decode(stub["text"]), False))
    out.append(("stub_data", base64.b64decode(stub["data"]), False))
    out.append(("stub_meta", struct.pack("<III", stub["entry"], stub["text_start"], stub["data_start"]), False))
    out.append(("version", VERSION, False))
    return out


def build(fw):
    ents = entries(fw)
    head = 8 + 48 * len(ents)
    blobs, table, pos = [], [], head
    for name, raw, z in ents:
        off = pos
        blobs.append(raw + b"\0" * (-len(raw) % 4))
        pos += len(blobs[-1])
        zoff = zlen = 0
        if z:
            zd = zlib.compress(raw, 9)
            zoff, zlen = pos, len(zd)
            blobs.append(zd + b"\0" * (-len(zd) % 4))
            pos += len(blobs[-1])
        table.append(struct.pack("<16sIIII16s", name.encode(), off, len(raw), zoff, zlen, hashlib.md5(raw).digest()))
    return b"EFB1" + struct.pack("<I", len(ents)) + b"".join(table) + b"".join(blobs)


def parse(b):
    assert b[:4] == b"EFB1"
    (n,) = struct.unpack_from("<I", b, 4)
    out = {}
    for k in range(n):
        name, off, ln, zoff, zlen, md5 = struct.unpack_from("<16sIIII16s", b, 8 + 48 * k)
        out[name.rstrip(b"\0").decode()] = dict(off=off, len=ln, zoff=zoff, zlen=zlen, md5=md5)
    return out


if __name__ == "__main__":
    if len(sys.argv) != 3:
        sys.exit(__doc__)
    data = build(sys.argv[1])
    if len(data) > 0x400000:
        sys.exit("mkbundle: the bundle exceeds 4 MB")
    open(sys.argv[2], "wb").write(data)
    print("mkbundle: %d bytes" % len(data))
