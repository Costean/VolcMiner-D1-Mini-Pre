import sys, os, json, gzip, hashlib
sys.path.insert(0, os.path.dirname(__file__)); import newc
stock_img, new_img, manifest, out = sys.argv[1:5]
def load(img):
    d = open(img,'rb').read()[64:]
    raw = gzip.decompress(d); p = out + '.tmp.cpio'; open(p,'wb').write(raw)
    e, t = newc.read(p); os.remove(p); return e
S = load(stock_img); N = load(new_img); M = json.load(open(manifest))
sd = {e['name']: e for e in S}; nd = {e['name']: e for e in N}
changed = set(M['changed']); new = set(M['new_dirs']) | set(M['new_files']) | set(M['new_links'])
typ = lambda m: m & 0o170000
L = []; bad = 0
for n, e in sd.items():
    if n not in nd: L.append('MISSING ' + n); bad += 1; continue
    a, b = e['h'], nd[n]['h']
    for k in ('mode', 'uid', 'gid', 'rdevmajor', 'rdevminor', 'nlink', 'devmajor', 'devminor'):
        if a[k] != b[k]: L.append('META %s %s %s->%s' % (n, k, a[k], b[k])); bad += 1
    if typ(a['mode']) == 0o120000 and e['data'] != nd[n]['data']: L.append('LINKTARGET ' + n); bad += 1
    if e['data'] != nd[n]['data'] or a['mtime'] != b['mtime']:
        if n in changed: L.append('CHANGED(intended) %s %d->%d bytes' % (n, len(e['data']), len(nd[n]['data'])))
        else: L.append('UNEXPECTED-CONTENT ' + n); bad += 1
for n in sorted(set(nd) - set(sd)):
    h = nd[n]['h']
    ok = n in new and h['uid'] == 0 and h['gid'] == 0
    L.append('%s %s %s uid=%d gid=%d %s' % ('NEW' if ok else 'NEW-UNEXPECTED', oct(h['mode']), n, h['uid'], h['gid'],
             ('-> ' + nd[n]['data'].decode()) if typ(h['mode']) == 0o120000 else '%d bytes' % len(nd[n]['data'])))
    bad += 0 if ok else 1
for n in changed:
    if sd[n]['data'] == nd[n]['data']: L.append('NOT-CHANGED? ' + n); bad += 1
# hardlinks preserved
hl = lambda E: sorted((e['name'], e['h']['ino']) for e in E if typ(e['h']['mode']) == 0o100000 and e['h']['nlink'] > 1)
if hl(S) != hl(N): L.append('HARDLINK-MISMATCH'); bad += 1
dev = [e for e in S if typ(e['h']['mode']) in (0o020000, 0o060000)]
summ = dict(stock_entries=len(S), new_entries=len(N), stock_present=sum(1 for n in sd if n in nd),
            device_nodes_stock=len(dev), device_nodes_preserved=sum(1 for e in dev if nd[e['name']]['h']==e['h']),
            changed=len(changed), added=len(set(nd)-set(sd)), problems=bad,
            uids=sorted({e['h']['uid'] for e in N}), gids=sorted({e['h']['gid'] for e in N}))
open(out, 'w').write(json.dumps(summ, indent=1) + '\n\n' + '\n'.join(L) + '\n')
print(json.dumps(summ))
