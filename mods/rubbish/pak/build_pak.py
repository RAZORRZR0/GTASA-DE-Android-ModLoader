#!/usr/bin/env python3
# Rubbish-DE model pak for Android: GTASA_ModelData (from pakchunk0.pak) with 15 unused model ids
# pointed at DE's clutter meshes (slots.json, from the PC Rubbish-DE 1.0.1 builder).
# New names are appended to the name map (which ends where the import table starts); header
# offsets and the export SerialOffset shift by the added bytes. Field offsets were taken from the
# PC UAssetGUI output; check() verifies the result against the PC asset the same way.
#   build_pak.py <pakchunk0.pak> <out.pak>
import json, os, struct, subprocess, sys, tempfile, zlib
HERE = os.path.dirname(os.path.abspath(__file__))
GD = 'Gameface/Content/SanAndreas/GameData/GTASA_ModelData'
MESH = '/Game/SanAndreas/Environment/Clutter/Meshes/{0}.{0}'
REPAK = os.path.expanduser('~/.cargo/bin/repak')
i32 = lambda b, o: struct.unpack_from('<i', b, o)[0]
def _tab(p):
    t = []
    for i in range(256):
        c = i << 24
        for _ in range(8): c = ((c << 1) ^ p if c & 0x80000000 else c << 1) & 0xFFFFFFFF
        t.append(c)
    return t
_T = _tab(0x04C11DB7)
def hashes(s):  # FCrc::Strihash_DEPRECATED, FCrc::StrCrc32 (low 16 bits each), as UE4.26 serialises names
    h = 0
    for ch in s.upper().encode('latin1'): h = ((h >> 8) & 0xFFFFFF) ^ _T[(h ^ ch) & 0xFF]
    return struct.pack('<HH', h & 0xFFFF, zlib.crc32(b''.join(bytes([c, 0, 0, 0]) for c in s.encode('latin1'))) & 0xFFFF)

def names(ua):
    out, o = [], i32(ua, 0x2d)
    for _ in range(i32(ua, 0x29)):
        n = i32(ua, o); s = ua[o + 4:o + 4 + n - 1].decode('latin1'); o += 4 + n + 4
        out.append(s)
    assert o == i32(ua, 0x45), 'name map does not end at the import table'
    return out

def patch(ua, ue, slots):
    ua, ue = bytearray(ua), bytearray(ue)
    nm = names(ua); low = [n.lower() for n in nm]; add = []
    for s in slots:
        want = (s['ide'].lower() + '\0').encode('latin1')
        lo = bytes(ue).lower(); hits = []
        i = lo.find(want)
        while i >= 0:
            if i32(ue, i - 4) == len(want) and ue[i - 5] == 5 and i32(ue, i + len(want)) == s['id']: hits.append(i + len(want) + 4)
            i = lo.find(want, i + 1)
        assert len(hits) == 1, (s['ide'], len(hits))
        at = hits[0]; idx, num = i32(ue, at), i32(ue, at + 4)
        was = nm[idx] + ('_%d' % (num - 1) if num else '')
        assert was.lower() == s['vanilla'].lower(), (s['ide'], was)
        mesh = MESH.format(s['mesh'])
        if mesh.lower() in low: k = low.index(mesh.lower())
        else: k = len(nm) + len(add); add.append(mesh)
        struct.pack_into('<ii', ue, at, k, 0)
    blob = b''.join(struct.pack('<i', len(n) + 1) + n.encode('latin1') + b'\0' + hashes(n) for n in add)
    d, end = len(blob), i32(ua, 0x45)
    exp = i32(ua, 0x3d)
    for o in (0x18, 0x3d, 0x45, 0x49, 0xa5, 0xbd): struct.pack_into('<i', ua, o, i32(ua, o) + d)
    for o in (0x29, 0x75): struct.pack_into('<i', ua, o, i32(ua, o) + len(add))
    struct.pack_into('<q', ua, 0xa9, struct.unpack_from('<q', ua, 0xa9)[0] + d)
    so = exp + 36  # export 0 SerialOffset
    struct.pack_into('<q', ua, so, struct.unpack_from('<q', ua, so)[0] + d)
    return bytes(ua[:end] + blob + ua[end:]), bytes(ue)

def check():  # same transform on the PC vanilla must give the PC UAssetGUI output byte for byte
    pc = os.path.expanduser('~/Downloads/DE port/')
    rd = lambda p: open(pc + p, 'rb').read()
    a, e = patch(rd('research/vanilla/GTASA_ModelData.uasset'), rd('research/vanilla/GTASA_ModelData.uexp'), SLOTS)
    st = 'out/work/stage/' + GD
    assert a == rd(st + '.uasset') and e == rd(st + '.uexp'), 'PC check failed'
    print('PC check: identical to UAssetGUI output')

SLOTS = json.load(open(os.path.join(HERE, 'slots.json')))
if __name__ == '__main__':
    if os.path.isdir(os.path.expanduser('~/Downloads/DE port')): check()
    src, out = sys.argv[1], sys.argv[2]
    get = lambda ext: subprocess.run([REPAK, 'get', src, GD + '.' + ext], check=True, capture_output=True).stdout
    ua, ue = patch(get('uasset'), get('uexp'), SLOTS)
    with tempfile.TemporaryDirectory() as t:
        os.makedirs(os.path.join(t, os.path.dirname(GD)))
        open(os.path.join(t, GD + '.uasset'), 'wb').write(ua); open(os.path.join(t, GD + '.uexp'), 'wb').write(ue)
        if os.path.exists(out): os.remove(out)
        subprocess.run([REPAK, 'pack', '-q', '-m', '../../../', '--version', 'V11', t, out], check=True)
    print('wrote', out, os.path.getsize(out))
