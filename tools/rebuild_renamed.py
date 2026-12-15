import struct, re, os

SRC = "/home/claude/digilord/DIGILORD_v368.amxd"
SPLITDIR = "/home/claude/digilord/maxkit_out"
OUT = "/home/claude/digilord/DIGILORD_v378.amxd"
OLDPFX, NEWPFX = b"digilord_", b"digikitz_"          # both 9 bytes -> length-neutral
assert len(OLDPFX) == len(NEWPFX)
KITS = ("707", "808", "909"); SUF = ("bd", "rs", "sd", "cp", "ch", "oh", "cb")

# 1) length-neutral rename of the 21 base names everywhere in the file
data = bytearray(open(SRC, "rb").read())
for k in KITS:
    for s in SUF:
        old = b"digilord_%s%s" % (k.encode(), s.encode())
        new = b"digikitz_%s%s" % (k.encode(), s.encode())
        n = data.count(old)
        assert n == 5, "%s appeared %d times (expected 5)" % (old, n)
        data = bytearray(data.replace(old, new))
for k in KITS:
    for s in SUF:
        assert data.count(b"digilord_%s%s" % (k.encode(), s.encode())) == 0
data = bytes(data)

# 2) new wav bytes keyed by the NEW filename (reuse the already-split audio)
newwav = {}
for k in KITS:
    for s in SUF:
        b = open(os.path.join(SPLITDIR, "digilord_%s%s.wav" % (k, s)), "rb").read()
        newname = "digikitz_%s%s.wav" % (k, s)
        newwav[newname] = b
        open(os.path.join(SPLITDIR, newname), "wb").write(b)       # for the fallback zip

# 3) parse the (renamed) dependency table
def va(tag, frm): i = data.find(tag, frm); return struct.unpack(">I", data[i+8:i+12])[0], i+8
ents = []
for mm in re.finditer(rb"fnam\x00\x00\x00.", data):
    i = mm.start(); nlen = data[i+7]; name = data[i+8:i+8+nlen].split(b"\x00")[0].decode("latin1")
    sz, szpos = va(b"sz32", i); of, ofpos = va(b"of32", i)
    ents.append(dict(name=name, sz=sz, of=of, szpos=szpos, ofpos=ofpos))
emb = sorted(ents, key=lambda e: e["of"])
FILESTART = emb[0]["of"] + 32; LASTEND = emb[-1]["of"] + 32 + emb[-1]["sz"]
p = FILESTART
for e in emb:
    assert e["of"]+32 == p, "gap at %s" % e["name"]; p += e["sz"]

# 4) rebuild region with the new wavs, recompute offsets/sizes
prefix = data[:FILESTART]; suffix = bytearray(data[LASTEND:])
region = bytearray(); newmeta = {}; cur = FILESTART
for e in emb:
    b = newwav[e["name"]] if e["name"] in newwav else data[e["of"]+32:e["of"]+32+e["sz"]]
    newmeta[e["name"]] = (cur-32, len(b)); region += b; cur += len(b)
new_data = bytearray(prefix + region + suffix)
delta = len(region) - (LASTEND - FILESTART)
for e in emb:
    nof, nsz = newmeta[e["name"]]
    struct.pack_into(">I", new_data, e["szpos"]+delta, nsz)
    struct.pack_into(">I", new_data, e["ofpos"]+delta, nof)
struct.pack_into("<I", new_data, 28, len(new_data)-32)             # ptch size
dlst_start = len(prefix)+len(region)
struct.pack_into(">Q", new_data, 40, dlst_start-32)               # mx@c blob length
assert new_data[32:36] == b"mx@c" and new_data[dlst_start:dlst_start+4] == b"dlst"

open(OUT, "wb").write(new_data)
print("wrote %s  %d bytes  delta %+d  (replaced %d wavs)" % (OUT, len(new_data), delta, len(newwav)))

# 5) validate
assert struct.unpack("<I", new_data[28:32])[0] == len(new_data)-32
assert struct.unpack(">Q", new_data[40:48])[0] == dlst_start-32
emb2 = sorted(
    [dict(zip(("name","of","sz"),(e["name"], *newmeta[e["name"]]))) for e in emb],
    key=lambda e:e["of"])
pp = 48; riff = 0
for e in emb2:
    o = e["of"]+32; assert o == pp, "gap %s" % e["name"]; pp += e["sz"]
    if e["name"].endswith(".wav"):
        assert new_data[o:o+4]==b"RIFF" and new_data[o+8:o+12]==b"WAVE", "bad riff %s"%e["name"]
        riff += 1
for name in newwav:
    o,s = newmeta[name]; assert new_data[o+32:o+32+s] == newwav[name], "wav mismatch %s"%name
assert b"digilord_707bd" not in new_data and b"digikitz_707bd.wav" in new_data
print("VALIDATE OK: %d wavs, 21 renamed+replaced, offsets/sizes consistent, old names gone" % riff)
