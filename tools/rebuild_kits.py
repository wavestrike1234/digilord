import wave, struct, re, array, os, sys

UP = "/mnt/user-data/uploads"
SRC = "/home/claude/digilord/DIGILORD_v368.amxd"
OUTDIR = "/home/claude/digilord/maxkit_out"
os.makedirs(OUTDIR, exist_ok=True)

# upload -> kit code ; segment order (kick,rim,snare,clap,chat,ohat,cowbell)
UPLOADS = {
    "707": "c842f036-kit_7_samples_in_order.wav",
    "808": "8e43fe94-kit_8_samples_in_order.wav",
    "909": "f21515ef-kit_9_samples_in_order_a.wav",
}
ORDER = ["bd", "rs", "sd", "cp", "ch", "oh", "cb"]   # kick,rim,snare,clap,closedhat,openhat,cowbell

def read_wav(path):
    w = wave.open(path, "rb")
    assert w.getnchannels() == 1 and w.getsampwidth() == 2
    sr = w.getframerate(); n = w.getnframes()
    a = array.array("h"); a.frombytes(w.readframes(n)); w.close()
    return sr, a

def split7(a, sr):
    win = int(sr * 0.005)                       # 5 ms envelope
    peaks = [max((abs(x) for x in a[i:i+win]), default=0) for i in range(0, len(a), win)]
    thr = max(peaks) * 0.02
    # onset/offset runs
    segs = []; inseg = False; start = 0; sil = 0
    for j, p in enumerate(peaks):
        if p > thr:
            if not inseg: inseg = True; start = j
            sil = 0
        elif inseg:
            sil += 1
            if sil >= 12:                        # 60 ms silence ends a hit
                segs.append((start, j - sil)); inseg = False
    if inseg: segs.append((start, len(peaks)))
    assert len(segs) == 7, "found %d segments" % len(segs)
    # cut boundaries at the midpoint of each gap; keep full decay, trim lead silence
    bounds = [0]
    for k in range(6):
        gapmid = (segs[k][1] + segs[k+1][0]) // 2
        bounds.append(gapmid)
    bounds.append(len(peaks))
    clips = []
    for k in range(7):
        onset = segs[k][0]
        s = max(bounds[k], onset - 2) * win       # ~10 ms pre-roll, never before prev gap
        e = bounds[k+1] * win
        clips.append(a[s:e])
    return clips

def wav_bytes(frames, sr=48000):
    pcm = frames.tobytes()
    return (b"RIFF" + struct.pack("<I", 36 + len(pcm)) + b"WAVE"
            + b"fmt " + struct.pack("<IHHIIHH", 16, 1, 1, sr, sr*2, 2, 16)
            + b"data" + struct.pack("<I", len(pcm)) + pcm)

# ---- split + build new wav bytes, save individual files for the fallback ----
newwav = {}
for code, fn in UPLOADS.items():
    sr, a = read_wav(os.path.join(UP, fn))
    clips = split7(a, sr)
    for suf, clip in zip(ORDER, clips):
        name = "digilord_%s%s.wav" % (code, suf)
        b = wav_bytes(clip, sr)
        newwav[name] = b
        open(os.path.join(OUTDIR, name), "wb").write(b)
        print("%-22s %6d bytes  %.3fs" % (name, len(b), len(clip)/sr))

# ---- parse the .amxd dependency table ----
data = open(SRC, "rb").read()
def val_after(tag, frm):
    i = data.find(tag, frm); return struct.unpack(">I", data[i+8:i+12])[0], i+8
ents = []
for mm in re.finditer(rb"fnam\x00\x00\x00.", data):
    i = mm.start(); nlen = data[i+7]; name = data[i+8:i+8+nlen].split(b"\x00")[0].decode("latin1")
    sz, szpos = val_after(b"sz32", i); of, ofpos = val_after(b"of32", i)
    ents.append(dict(name=name, sz=sz, of=of, szpos=szpos, ofpos=ofpos))
emb = sorted(ents, key=lambda e: e["of"])
FILESTART = emb[0]["of"] + 32                       # 48
LASTEND   = emb[-1]["of"] + 32 + emb[-1]["sz"]      # 3386399
assert FILESTART == 48
# contiguity check
p = FILESTART
for e in emb:
    assert e["of"]+32 == p, "gap before %s" % e["name"]; p += e["sz"]
assert p == LASTEND

# ---- rebuild the file region, substituting the 21 kit wavs ----
prefix = data[:FILESTART]
suffix = bytearray(data[LASTEND:])                  # inter-gap + dependency table
region = bytearray(); newmeta = {}
cur = FILESTART
for e in emb:
    if e["name"] in newwav:
        b = newwav[e["name"]]
    else:
        b = data[e["of"]+32 : e["of"]+32+e["sz"]]
    newmeta[e["name"]] = (cur-32, len(b))           # new of32, new sz
    region += b; cur += len(b)

new_data = bytearray(prefix + region + suffix)
# patch sz32/of32 in the (moved) dependency table
delta = len(region) - (LASTEND - FILESTART)
for e in emb:
    nof, nsz = newmeta[e["name"]]
    struct.pack_into(">I", new_data, e["szpos"] + delta, nsz)
    struct.pack_into(">I", new_data, e["ofpos"] + delta, nof)
# fix ptch chunk size @28 (little-endian) = filelen - 32
struct.pack_into("<I", new_data, 28, len(new_data) - 32)
# fix mx@c blob-length @40 (8-byte big-endian) = where dlst begins, minus 32
dlst_start = len(prefix) + len(region)
struct.pack_into(">Q", new_data, 40, dlst_start - 32)
assert new_data[32:36] == b"mx@c" and new_data[dlst_start:dlst_start+4] == b"dlst"

out = "/home/claude/digilord/DIGILORD_v370.amxd"
open(out, "wb").write(new_data)
print("\nwrote %s  (%d bytes, delta %+d)" % (out, len(new_data), delta))
