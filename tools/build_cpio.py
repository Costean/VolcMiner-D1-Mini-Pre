#!/usr/bin/env python3
"""Build Costean OS c5 cpio by editing the stock newc archive in place.
Changed files keep every stock header field except data size and mtime.
New entries are root:root and inserted before TRAILER, parents first."""
import sys, os, json, time
sys.path.insert(0, os.path.dirname(__file__)); import newc
STOCK, OVERLAY, OUT, EPOCH = sys.argv[1], sys.argv[2], sys.argv[3], int(sys.argv[4])
CHANGED = ['usr/bin/netmonitor','usr/bin/poolConnect','etc/cgminer.conf.factory',
           'www/pages/cgi-bin/get_miner_conf.cgi','www/pages/index.html',
           'etc/init.d/cgminer.sh']
NEW_DIRS = ['etc/costean','usr/lib/costean','www/pages/costean','www/pages/costean/css','www/pages/costean/js',
            'www/pages/cgi-bin/costean']
NEW_FILES = {  # path: mode
 'etc/costean/version':0o644,'etc/costean/split.conf':0o644,'etc/costean/ping.conf':0o644,
 'etc/costean/alerts.conf':0o644,'etc/costean/power.conf':0o644,'etc/costean/cacert.pem':0o644,
 'etc/costean/power_ctrl.conf':0o644,'etc/costean/sched.conf':0o644,
 'usr/lib/costean/pools.sh':0o644,
 'usr/lib/costean/cgminer-params.sh':0o644,
 'usr/lib/costean/https.sh':0o644,
 'etc/init.d/costean-split':0o755,'etc/init.d/costean-ping':0o755,
 'etc/init.d/costean-config':0o755,'etc/init.d/costean-diag':0o755,
 'etc/init.d/costean-blocks':0o755,
 'etc/init.d/costean-alerts':0o755,'etc/init.d/costean-sample':0o755,
 'etc/init.d/costean-power':0o755,'etc/init.d/costean-sched':0o755,
 'usr/sbin/costean-split':0o755,'usr/sbin/costean-ping':0o755,
 'usr/sbin/costean-config':0o755,'usr/sbin/costean-diag':0o755,
 'usr/sbin/costean-blocks':0o755,
 'usr/sbin/costean-alerts':0o755,'usr/sbin/costean-sample':0o755,
 'usr/sbin/costean-power':0o755,'usr/sbin/costean-sched':0o755,
 'etc/init.d/costean-stratum':0o755,'usr/sbin/costean-stratum':0o755,'usr/sbin/costean-stratum-mon':0o755,
 'usr/sbin/costean-https':0o755,
 'www/pages/stock.html':0o664,
 'www/pages/costean/css/app.css':0o644,'www/pages/costean/js/app.js':0o644,
}
for c in ['status','get_pools','set_pools','split','set_split','network','system','reboot','diag',
          'get_alerts','set_alerts','test_alert','sample','get_power','set_power','get_proxy','get_power_state','set_power_state','get_schedule','set_schedule']:
    NEW_FILES['www/pages/cgi-bin/costean/%s.cgi'%c]=0o755
NEW_LINKS = {'etc/rcS.d/S68costean-config':'../init.d/costean-config',
             'etc/rcS.d/S69costean-diag':'../init.d/costean-diag',
             'etc/rcS.d/S69costean-power':'../init.d/costean-power',
             'etc/rcS.d/S69costean-stratum':'../init.d/costean-stratum',
             'etc/rcS.d/S75costean-sched':'../init.d/costean-sched',
             'etc/rcS.d/S76costean-split':'../init.d/costean-split',
             'etc/rcS.d/S77costean-ping':'../init.d/costean-ping',
             'etc/rcS.d/S78costean-blocks':'../init.d/costean-blocks',
             'etc/rcS.d/S79costean-alerts':'../init.d/costean-alerts',
             'etc/rcS.d/S80costean-sample':'../init.d/costean-sample'}
ents, tail = newc.read(STOCK)
names = {e['name'] for e in ents}
for p in list(NEW_FILES)+NEW_DIRS+list(NEW_LINKS): assert p not in names, p
ino = max(e['h']['ino'] for e in ents) + 1
changed = 0
for e in ents:
    if e['name'] in CHANGED:
        e['data'] = open(os.path.join(OVERLAY, e['name']),'rb').read()
        e['h']['mtime'] = EPOCH; changed += 1
assert changed == len(CHANGED)
def mk(name, mode, data, nlink=1):
    global ino
    h = dict(ino=ino, mode=mode, uid=0, gid=0, nlink=nlink, mtime=EPOCH, filesize=len(data),
             devmajor=8, devminor=1, rdevmajor=0, rdevminor=0, namesize=0, check=0)
    ino += 1
    return {'h':h, 'name':name, 'data':data}
new = [mk(d, 0o040755, b'', 2) for d in NEW_DIRS]
new += [mk(p, 0o100000|m, open(os.path.join(OVERLAY,p),'rb').read()) for p,m in sorted(NEW_FILES.items())]
new += [mk(p, 0o120777, t.encode()) for p,t in sorted(NEW_LINKS.items())]
# every overlay file must be accounted for
ov = set()
for r,ds,fs in os.walk(OVERLAY):
    for f in fs: ov.add(os.path.relpath(os.path.join(r,f), OVERLAY))
assert ov == set(CHANGED)|set(NEW_FILES), ov ^ (set(CHANGED)|set(NEW_FILES))
assert ents[-1]['name'] == 'TRAILER!!!'
out = ents[:-1] + new + ents[-1:]
newc.write(out, OUT, tail)
json.dump({'changed':CHANGED,'new_dirs':NEW_DIRS,'new_files':sorted(NEW_FILES),'new_links':NEW_LINKS},
          open(OUT+'.manifest.json','w'), indent=1)
print('entries', len(ents), '->', len(out))
