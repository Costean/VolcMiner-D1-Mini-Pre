#!/usr/bin/env python3
"""Minimal newc (070701) cpio reader/writer that preserves every header field."""
import struct
FIELDS=['ino','mode','uid','gid','nlink','mtime','filesize','devmajor','devminor','rdevmajor','rdevminor','namesize','check']
def pad4(n): return (4-(n%4))%4
def read(path):
    d=open(path,'rb').read(); off=0; out=[]
    while True:
        assert d[off:off+6]==b'070701', (off,d[off:off+6])
        vals=[int(d[off+6+8*i:off+14+8*i],16) for i in range(13)]
        h=dict(zip(FIELDS,vals)); off+=110
        name=d[off:off+h['namesize']-1].decode('utf8','surrogateescape'); off+=h['namesize']; off+=pad4(110+h['namesize'])
        data=d[off:off+h['filesize']]; off+=h['filesize']; off+=pad4(h['filesize'])
        out.append({'h':h,'name':name,'data':data})
        if name=='TRAILER!!!': break
    return out, d[off:]
def write(entries, path, tail=b''):
    b=bytearray()
    for e in entries:
        h=dict(e['h']); nm=e['name'].encode('utf8','surrogateescape')+b'\0'
        h['namesize']=len(nm); h['filesize']=len(e['data'])
        b+=b'070701'+b''.join(b'%08X'%h[f] for f in FIELDS)+nm+b'\0'*pad4(110+len(nm))
        b+=e['data']+b'\0'*pad4(len(e['data']))
    b+=tail
    open(path,'wb').write(bytes(b))
