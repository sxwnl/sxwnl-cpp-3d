#!/usr/bin/env python3
"""Build the constellation / star-info tables embedded in the GUI.

Inputs (not committed):
  hip_main.dat            ESA Hipparcos main catalogue, CDS I/239
  ConstellationLines.csv  Marc van der Sluys, ConstellationLines (CC BY 4.0),
                          stick figures as Bright Star Catalogue (HR) numbers
  bsc5 catalog            Yale Bright Star Catalogue 5th ed., CDS V/50
  constbnd.tsv            Constellation Boundary Data, Davenhall+ 1989, CDS VI/49
  IAU-CSN.txt             IAU Catalog of Star Names (WGSN), CC BY 4.0
  zh_names.py             common Chinese star names keyed by IAU name

usage: gen_sky_data.py <srcdir> <repo>
"""
import gzip, math, sys
from pathlib import Path
sys.path.insert(0, str(Path(__file__).resolve().parent))
from zh_names import ZH_BY_IAU

src = Path(sys.argv[1]); repo = Path(sys.argv[2])
EPOCH_SHIFT_YR = 2000.0 - 1991.25
NEUTRAL_BV = 0.65

CON_ZH = {
 'And':'仙女座','Ant':'唧筒座','Aps':'天燕座','Aql':'天鹰座','Aqr':'宝瓶座','Ara':'天坛座',
 'Ari':'白羊座','Aur':'御夫座','Boo':'牧夫座','CMa':'大犬座','CMi':'小犬座','CVn':'猎犬座',
 'Cae':'雕具座','Cam':'鹿豹座','Cap':'摩羯座','Car':'船底座','Cas':'仙后座','Cen':'半人马座',
 'Cep':'仙王座','Cet':'鲸鱼座','Cha':'蝘蜓座','Cir':'圆规座','Cnc':'巨蟹座','Col':'天鸽座',
 'Com':'后发座','CrB':'北冕座','Cra':'南冕座','Crt':'巨爵座','Cru':'南十字座','Crv':'乌鸦座',
 'Cyg':'天鹅座','Del':'海豚座','Dor':'剑鱼座','Dra':'天龙座','Equ':'小马座','Eri':'波江座',
 'For':'天炉座','Gem':'双子座','Gru':'天鹤座','Her':'武仙座','Hor':'时钟座','Hya':'长蛇座',
 'Hyi':'水蛇座','Ind':'印第安座','LMi':'小狮座','Lac':'蝎虎座','Leo':'狮子座','Lep':'天兔座',
 'Lib':'天秤座','Lup':'豺狼座','Lyn':'天猫座','Lyr':'天琴座','Men':'山案座','Mic':'显微镜座',
 'Mon':'麒麟座','Mus':'苍蝇座','Nor':'矩尺座','Oct':'南极座','Oph':'蛇夫座','Ori':'猎户座',
 'Pav':'孔雀座','Peg':'飞马座','Per':'英仙座','Phe':'凤凰座','Pic':'绘架座','PsA':'南鱼座',
 'Psc':'双鱼座','Pup':'船尾座','Pyx':'罗盘座','Ret':'网罟座','Scl':'玉夫座','Sco':'天蝎座',
 'Sct':'盾牌座','Ser':'巨蛇座','Sex':'六分仪座','Sge':'天箭座','Sgr':'人马座','Tau':'金牛座',
 'Tel':'望远镜座','TrA':'南三角座','Tri':'三角座','Tuc':'杜鹃座','UMa':'大熊座','UMi':'小熊座',
 'Vel':'船帆座','Vir':'室女座','Vol':'飞鱼座','Vul':'狐狸座',
}
CON_EN = {
 'And':'Andromeda','Ant':'Antlia','Aps':'Apus','Aql':'Aquila','Aqr':'Aquarius','Ara':'Ara',
 'Ari':'Aries','Aur':'Auriga','Boo':'Bootes','CMa':'Canis Major','CMi':'Canis Minor','CVn':'Canes Venatici',
 'Cae':'Caelum','Cam':'Camelopardalis','Cap':'Capricornus','Car':'Carina','Cas':'Cassiopeia','Cen':'Centaurus',
 'Cep':'Cepheus','Cet':'Cetus','Cha':'Chamaeleon','Cir':'Circinus','Cnc':'Cancer','Col':'Columba',
 'Com':'Coma Berenices','CrB':'Corona Borealis','Cra':'Corona Australis','Crt':'Crater','Cru':'Crux','Crv':'Corvus',
 'Cyg':'Cygnus','Del':'Delphinus','Dor':'Dorado','Dra':'Draco','Equ':'Equuleus','Eri':'Eridanus',
 'For':'Fornax','Gem':'Gemini','Gru':'Grus','Her':'Hercules','Hor':'Horologium','Hya':'Hydra',
 'Hyi':'Hydrus','Ind':'Indus','LMi':'Leo Minor','Lac':'Lacerta','Leo':'Leo','Lep':'Lepus',
 'Lib':'Libra','Lup':'Lupus','Lyn':'Lynx','Lyr':'Lyra','Men':'Mensa','Mic':'Microscopium',
 'Mon':'Monoceros','Mus':'Musca','Nor':'Norma','Oct':'Octans','Oph':'Ophiuchus','Ori':'Orion',
 'Pav':'Pavo','Peg':'Pegasus','Per':'Perseus','Phe':'Phoenix','Pic':'Pictor','PsA':'Piscis Austrinus',
 'Psc':'Pisces','Pup':'Puppis','Pyx':'Pyxis','Ret':'Reticulum','Scl':'Sculptor','Sco':'Scorpius',
 'Sct':'Scutum','Ser':'Serpens','Sex':'Sextans','Sge':'Sagitta','Sgr':'Sagittarius','Tau':'Taurus',
 'Tel':'Telescopium','TrA':'Triangulum Australe','Tri':'Triangulum','Tuc':'Tucana','UMa':'Ursa Major','UMi':'Ursa Minor',
 'Vel':'Vela','Vir':'Virgo','Vol':'Volans','Vul':'Vulpecula',
}
assert len(CON_ZH) == 88 and set(CON_ZH) == set(CON_EN)

# ---- Hipparcos, same filtering/sorting as tools/gen_hipparcos.py -------------
stars = []
for line in open(src / 'hip_main.dat', encoding='latin-1'):
    f = line.rstrip('\n').split('|')
    if len(f) < 45 or not f[8].strip() or not f[9].strip():
        continue
    hip = int(f[1]); ra = float(f[8]); de = float(f[9])
    pm_ra = float(f[12]) if f[12].strip() else 0.0
    pm_de = float(f[13]) if f[13].strip() else 0.0
    de2 = de + pm_de * EPOCH_SHIFT_YR / 3.6e6
    cd = math.cos(math.radians(de))
    ra2 = ra + (pm_ra * EPOCH_SHIFT_YR / 3.6e6) / cd if cd > 1e-9 else ra
    ra2 %= 360.0
    if f[5].strip(): mag = float(f[5])
    elif f[44].strip(): mag = float(f[44])
    else: continue
    plx = float(f[11]) if f[11].strip() else None
    spt = f[76].strip() if len(f) > 76 else ''
    hd = int(f[71]) if f[71].strip() else 0
    stars.append(dict(mag=mag, hip=hip, ra=ra2, de=de2, plx=plx, spt=spt, hd=hd))
stars.sort(key=lambda s: (s['mag'], s['hip']))
by_hip = {s['hip']: i for i, s in enumerate(stars)}
by_hd = {}
for i, s in enumerate(stars):
    if s['hd'] and s['hd'] not in by_hd:
        by_hd[s['hd']] = i
print('hipparcos', len(stars))

def unit(ra, de):
    ra = math.radians(ra); de = math.radians(de)
    return (math.cos(de)*math.cos(ra), math.cos(de)*math.sin(ra), math.sin(de))

def sep_deg(a, b):
    d = max(-1.0, min(1.0, sum(x*y for x, y in zip(a, b))))
    return math.degrees(math.acos(d))

# ---- BSC5: HR -> HD, J2000 position ----------------------------------------
bsc = {}
for L in gzip.open(src / 'bsc5.gz', 'rt', encoding='latin-1'):
    hr = int(L[0:4]); hd = int(L[25:31]) if L[25:31].strip() else 0
    p = L[75:91]
    ra = de = None
    if p[:6].strip():
        h, m, s = int(p[0:2]), int(p[2:4]), float(p[4:8])
        ra = (h + m/60 + s/3600) * 15
        sg = -1 if p[8] == '-' else 1
        de = sg * (int(p[9:11]) + int(p[11:13])/60 + int(p[13:15])/3600)
    bsc[hr] = (hd, ra, de)

def resolve_hr(hr):
    hd, ra, de = bsc.get(hr, (0, None, None))
    if hd and hd in by_hd:
        return by_hd[hd], 'hd'
    # Xi UMa B (HR 4375) is not in Hipparcos; its companion HR 4374 is 14" away.
    if hr == 4375 and 98230 in by_hd:
        return by_hd[98230], 'companion'
    if ra is None:
        return None, 'nopos'
    u = unit(ra, de)
    best, bd = None, 1e9
    for i, s in enumerate(stars):
        if abs(s['de'] - de) > 0.2: continue
        d = sep_deg(u, unit(s['ra'], s['de']))
        if d < bd: best, bd = i, d
    if best is not None and bd < 0.05:
        return best, 'pos'
    return None, 'missing'

# ---- constellation lines ----------------------------------------------------
lines = []   # (con, [(idx)...])
prev_con = ''
stats = {}
for L in open(src / 'ConstellationLines.csv', encoding='utf-8'):
    parts = [p.strip() for p in L.split(',')]
    if parts[0] == 'abr': continue
    # A blank abbreviation continues the previous constellation (Crux).
    if parts[0]: prev_con = parts[0]
    con = prev_con; n = int(parts[1])
    hrs = [int(x) for x in parts[2:2+n] if x]
    seq = []
    for hr in hrs:
        idx, how = resolve_hr(hr)
        stats[how] = stats.get(how, 0) + 1
        if idx is None:
            hd, ra, de = bsc.get(hr, (0, None, None))
            print('  HR', hr, 'in', con, 'not in Hipparcos; using the BSC J2000 position')
            seq.append(('p', ra, de) if ra is not None else None)
        else:
            seq.append(('i', idx))
    lines.append((con, seq))
print('line stars', stats, 'polylines', len(lines))

# ---- boundaries --------------------------------------------------------------
bnd = []
for L in open(src / 'constbnd.tsv', encoding='utf-8'):
    if L.startswith('#') or L.startswith('-') or L.startswith('recno') or 'deg' in L[:20]:
        continue
    p = L.rstrip('\n').split('\t')
    if len(p) < 4 or not p[0].strip(): continue
    bnd.append((float(p[1]), float(p[2]), p[3].strip()))
print('boundary vertices', len(bnd))

def norm_con(c):
    c = {'Ser1':'Ser', 'Ser2':'Ser'}.get(c, c)
    for k in CON_ZH:
        if k.lower() == c.lower(): return k
    return c

# ---- names -------------------------------------------------------------------
iau = {}  # hip -> name
for l in open(src / 'IAU-CSN.txt', encoding='utf-8'):
    if l.startswith('#') or not l.strip() or l.startswith('$') or l.startswith(' '): continue
    name = l[0:18].strip(); hip = l[89:96].strip()
    if hip in ('_', ''): continue
    hip = int(hip)
    if hip not in iau:
        iau[hip] = name
print('IAU names with HIP', len(iau))
zh = {}
for hip, name in iau.items():
    if name in ZH_BY_IAU:
        zh[hip] = ZH_BY_IAU[name]
# Toliman is alpha Cen B; only use it if Rigil Kentaurus absent
if 71683 in zh: zh.pop(71681, None)
print('Chinese names', len(zh))

# ---- emit --------------------------------------------------------------------
cons = sorted(CON_ZH)
con_idx = {c: i for i, c in enumerate(cons)}

def cstr(s):
    return '"' + s.replace('\\', '\\\\').replace('"', '\\"') + '"'

out = []
out.append('// Generated by tools/gen_sky_data.py - do not edit by hand.')
out.append('// Constellation lines: Marc van der Sluys, ConstellationLines (CC BY 4.0), HR numbers')
out.append('//   resolved to Hipparcos stars through the Yale BSC (CDS V/50).')
out.append('// Boundaries: Davenhall & Leggett, Constellation Boundary Data (CDS VI/49), B1875.')
out.append('// Proper names: IAU Catalog of Star Names (WGSN), CC BY 4.0.')
out.append('#include "sky_data.h"')
out.append('')
out.append('namespace sx {')
out.append('const int kSkyConstellationCount = %d;' % len(cons))
out.append('const SkyConstellationInfo kSkyConstellations[] = {')
for c in cons:
    out.append('    {%s, %s, %s},' % (cstr(c), cstr(CON_ZH[c]), cstr(CON_EN[c])))
out.append('};')
out.append('')

# star info parallel to hipparcos table
H = []; P = []; S = []
spt_list = ['']
spt_idx = {'': 0}
for s in stars:
    H.append(s['hip'])
    if s['plx'] is None: P.append(-32768)
    else: P.append(max(-32767, min(32767, int(round(s['plx'] * 100)))))
    t = s['spt'].replace('  ', ' ').strip()
    if len(t) > 14: t = t[:14]
    if t not in spt_idx:
        spt_idx[t] = len(spt_list); spt_list.append(t)
    S.append(spt_idx[t])
assert len(spt_list) < 65536
def arr(name, typ, vals, per=24):
    out.append('const %s %s[] = {' % (typ, name))
    for i in range(0, len(vals), per):
        out.append(','.join(str(v) for v in vals[i:i+per]) + ',')
    out.append('};')
arr('kSkyHip', 'std::uint32_t', H, 16)
arr('kSkyParallaxCentiMas', 'std::int16_t', P, 20)
arr('kSkySpectralIndex', 'std::uint16_t', S, 20)
out.append('const int kSkySpectralCount = %d;' % len(spt_list))
out.append('const char* const kSkySpectral[] = {')
for t in spt_list:
    out.append('    %s,' % cstr(t))
out.append('};')
out.append('')

# names
named = sorted(set(iau) | set(zh))
rows = []
for hip in named:
    if hip not in by_hip: continue
    rows.append((by_hip[hip], iau.get(hip, ''), zh.get(hip, '')))
rows.sort()
out.append('const int kSkyNameCount = %d;' % len(rows))
out.append('const SkyStarName kSkyNames[] = {')
for idx, en, z in rows:
    out.append('    {%d, %s, %s},' % (idx, cstr(en), cstr(z)))
out.append('};')
out.append('')

segs = []
labels_members = {c: set() for c in cons}
for con, seq in lines:
    c = norm_con(con)
    for a, b in zip(seq, seq[1:]):
        if a is None or b is None or a == b: continue
        segs.append((con_idx[c], a, b))
    for a in seq:
        if a is not None and a[0] == 'i': labels_members[c].add(a[1])
seen = set(); segs2 = []
for c, a, b in segs:
    k = (c, min(a, b), max(a, b))
    if k in seen: continue
    seen.add(k); segs2.append((c, a, b))
segs = segs2

# lines as segments; each endpoint is a Hipparcos table index, or -1-k for
# extra vertex k (stars missing from Hipparcos, placed at the BSC position).
extra = []
def endpoint(v):
    if v[0] == 'i': return v[1]
    extra.append((v[1], v[2]))
    return -len(extra)
segs2 = []
for c, a, b in segs:
    segs2.append((c, endpoint(a), endpoint(b)))
segs = segs2
out.append('const int kSkyLineCount = %d;' % len(segs))
out.append('const SkyLineSegment kSkyLines[] = {')
for c, a, b in segs:
    out.append('    {%d, %d, %d},' % (c, a, b))
out.append('};')
out.append('const int kSkyExtraVertexCount = %d;' % len(extra))
out.append('const float kSkyExtraVertex[][3] = {')
for ra, de in extra:
    u = unit(ra, de)
    out.append('    {%.7ff, %.7ff, %.7ff},' % u)
if not extra:
    out.append('    {0, 0, 0},')
out.append('};')
out.append('')

# label anchor: mean direction of member stars
out.append('const float kSkyLabelDir[][3] = {')
for c in cons:
    mem = labels_members[c]
    if not mem:
        out.append('    {0, 0, 0},'); continue
    x = y = z = 0.0
    for i in mem:
        u = unit(stars[i]['ra'], stars[i]['de'])
        x += u[0]; y += u[1]; z += u[2]
    n = math.sqrt(x*x + y*y + z*z) or 1.0
    out.append('    {%.6ff, %.6ff, %.6ff},' % (x/n, y/n, z/n))
out.append('};')
out.append('')

# boundaries
bcons = []
bverts = []
for ra, de, c in bnd:
    c = norm_con(c)
    bcons.append(con_idx[c])
    bverts.append((ra, de))
out.append('const int kSkyBoundaryCount = %d;' % len(bverts))
out.append('const std::uint8_t kSkyBoundaryCon[] = {')
for i in range(0, len(bcons), 32):
    out.append(','.join(str(v) for v in bcons[i:i+32]) + ',')
out.append('};')
out.append('const float kSkyBoundaryRa[] = {')
for i in range(0, len(bverts), 12):
    out.append(','.join('%.4ff' % v[0] for v in bverts[i:i+12]) + ',')
out.append('};')
out.append('const float kSkyBoundaryDec[] = {')
for i in range(0, len(bverts), 12):
    out.append(','.join('%.4ff' % v[1] for v in bverts[i:i+12]) + ',')
out.append('};')
out.append('}  // namespace sx')
(repo / 'gui' / 'sky_data.cpp').write_text('\n'.join(out) + '\n', encoding='utf-8')

hdr = '''// Constellation lines, boundaries and star names embedded in the GUI.
// Generated by tools/gen_sky_data.py.
#pragma once
#include <cstdint>

namespace sx {
struct SkyConstellationInfo { const char* abbr; const char* zh; const char* en; };
struct SkyStarName { std::uint32_t star; const char* iau; const char* zh; };
struct SkyLineSegment { std::uint8_t con; std::int32_t a; std::int32_t b; };

extern const int kSkyConstellationCount;
extern const SkyConstellationInfo kSkyConstellations[];
// Parallel to the Hipparcos table (same order).
extern const std::uint32_t kSkyHip[];
extern const std::int16_t  kSkyParallaxCentiMas[];   // -32768 = unknown
extern const std::uint16_t kSkySpectralIndex[];
extern const int kSkySpectralCount;
extern const char* const kSkySpectral[];
extern const int kSkyNameCount;
extern const SkyStarName kSkyNames[];   // sorted by star index
extern const int kSkyLineCount;
extern const SkyLineSegment kSkyLines[];
// Endpoints < 0 refer to kSkyExtraVertex[-1-endpoint] (J2000 unit vectors).
extern const int kSkyExtraVertexCount;
extern const float kSkyExtraVertex[][3];
extern const float kSkyLabelDir[][3];   // J2000 unit vector per constellation
// Boundary vertices in B1875 equatorial coordinates, grouped by constellation.
extern const int kSkyBoundaryCount;
extern const std::uint8_t kSkyBoundaryCon[];
extern const float kSkyBoundaryRa[];
extern const float kSkyBoundaryDec[];
}  // namespace sx
'''
(repo / 'gui' / 'sky_data.h').write_text(hdr, encoding='utf-8')
print('segments', len(segs), 'names', len(rows), 'spectral', len(spt_list))
