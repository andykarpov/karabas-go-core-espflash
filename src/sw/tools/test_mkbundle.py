#!/usr/bin/env python3
"""test_mkbundle: the inputs are the files of docs/IMAGE.md, the bundle parses back whole. Prints OK."""
import base64, hashlib, json, os, struct, sys, zlib

HERE = os.path.dirname(os.path.abspath(__file__))
sys.path.insert(0, HERE)
import mkbundle  # noqa: E402

FW = os.path.join(HERE, "..", "..", "fw")
SHA = {  # docs/IMAGE.md
    "boot_v1.7.bin": "71fca3dd7c9d12dd33dc1979a72829de5f3fe9e1d77ec205cf6517d125f7c8f8",
    "blank.bin": "f47a8ec3e9aff2318d896942282ad4fe37d6391c82914f54a5da8a37de1300c6",
    "esp_init_data_default_v08.bin": "b2218087cf938ce665b26ac049f7d146677c70fe2909205a4d0e6a58aef0e4b3",
    "user1.1024.new.2.bin": "3040890680ba1071c1791eeb371b5f83609bc98383b47fe7e378db9a9e18c681",
    "user1.2048.new.5.bin": "0414723ed18c14946022ecd9707241940901eb784ffed803b3be5f1dee4edaa9",
}

for fn, h in SHA.items():
    got = hashlib.sha256(open(os.path.join(FW, "at176", fn), "rb").read()).hexdigest()
    assert got == h, (fn, got)

b = mkbundle.build(FW)
t = mkbundle.parse(b)
want = ["boot", "user1_1024", "user1_2048", "init_data", "blank", "stub_text", "stub_data", "stub_meta", "version"]
assert list(t) == want, list(t)
for name, e in t.items():
    raw = b[e["off"]:e["off"] + e["len"]]
    assert e["off"] % 4 == 0 and hashlib.md5(raw).digest() == e["md5"], name
    if e["zlen"]:
        assert e["zoff"] % 4 == 0 and zlib.decompress(b[e["zoff"]:e["zoff"] + e["zlen"]]) == raw, name
boot = b[t["boot"]["off"]:][:4]
assert boot == b"\xe9\x03\x00\x00", boot.hex()          # as shipped: the loader patches bytes 2..3 (Ф2)
assert all(x == 0xFF for x in b[t["blank"]["off"]:][:4096])
stub = json.load(open(os.path.join(FW, "stub_flasher_8266.json")))
assert b[t["stub_text"]["off"]:][:t["stub_text"]["len"]] == base64.b64decode(stub["text"])
assert struct.unpack_from("<III", b, t["stub_meta"]["off"]) == (0x4010D004, 0x4010D000, 0x3FFFACA8)
assert b[t["version"]["off"]:][:t["version"]["len"]] == b"AT 1.7.6.0  SDK 3.0.6"
print("OK")
