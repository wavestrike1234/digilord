import struct, re

OLD = open("/home/claude/digilord/DIGILORD_v368.amxd", "rb").read()
NEW = open("/home/claude/digilord/DIGILORD_v370.amxd", "rb").read()
TARGETS = {"digilord_%s%s.wav" % (k, s) for k in ("707","808","909")
           for s in ("bd","rs","sd","cp","ch","oh","cb")}

def parse(data):
    def va(tag, frm):
        i = data.find(tag, frm); return struct.unpack(">I", data[i+8:i+12])[0], i+8
    ents = []
    for mm in re.finditer(rb"fnam\x00\x00\x00.", data):
        i = mm.start(); nlen = data[i+7]
        name = data[i+8:i+8+nlen].split(b"\x00")[0].decode("latin1")
        sz, _ = va(b"sz32", i); of, _ = va(b"of32", i)
        ents.append((name, of, sz))
    return ents

oldm = {n:(o,s) for n,o,s in parse(OLD)}
new = parse(NEW)
newm = {n:(o,s) for n,o,s in new}
errs = []; ok = 0

# 1) ptch size + mx@c blob length + dlst placement
if struct.unpack("<I", NEW[28:32])[0] != len(NEW)-32: errs.append("ptch size wrong")
dlst_start = NEW.rfind(b"dlst")
if NEW[32:36] != b"mx@c": errs.append("mx@c missing")
mxc = struct.unpack(">Q", NEW[40:48])[0]
if mxc != dlst_start - 32: errs.append("mx@c %d != dlst_start-32 %d" % (mxc, dlst_start-32))
dlst_len = struct.unpack(">I", NEW[dlst_start+4:dlst_start+8])[0]
if mxc + dlst_len != len(NEW) - 32: errs.append("ptch != mx@c + dlst_len")

# 2) every entry: offset in range, contiguous, RIFF valid for wavs
emb = sorted(new, key=lambda e: e[1])
p = emb[0][1]+32
for name, of, sz in emb:
    o = of+32
    if o != p: errs.append("gap/overlap before %s (%d != %d)" % (name, o, p))
    if o+sz > len(NEW): errs.append("%s runs past EOF" % name)
    if name.endswith(".wav"):
        if NEW[o:o+4] != b"RIFF" or NEW[o+8:o+12] != b"WAVE":
            errs.append("%s not a RIFF/WAVE at new offset" % name)
        decl = struct.unpack("<I", NEW[o+4:o+8])[0] + 8
        if decl != sz: errs.append("%s RIFF size %d != sz32 %d" % (name, decl, sz))
    p += sz

# 3) targets replaced with the new audio; non-targets byte-identical to old
for name, of, sz in emb:
    o = of+32; blk = NEW[o:o+sz]
    oo, os_ = oldm[name]; oldblk = OLD[oo+32:oo+32+os_]
    if name in TARGETS:
        if blk == oldblk: errs.append("%s NOT replaced" % name)
        else: ok += 1
    else:
        if blk != oldblk: errs.append("%s changed but should be identical" % name)
        else: ok += 1

# 4) counts
if len(new) != len(parse(OLD)): errs.append("entry count changed")

print("entries:", len(new), " targets replaced+verified / files intact:", ok)
print("RIFF count in new:", len(re.findall(rb"RIFF", NEW)))
if errs:
    print("FAIL:"); [print("  -", e) for e in errs]
else:
    print("PASS — all offsets/sizes resolve, 21 kit samples replaced, everything else byte-identical, container consistent.")
