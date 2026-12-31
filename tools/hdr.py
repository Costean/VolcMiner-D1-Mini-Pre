import struct,zlib,sys
def parse(f):
    d=open(f,'rb').read(); h=d[:64]
    k=['magic','hcrc','time','size','load','ep','dcrc','os','arch','type','comp']
    v=dict(zip(k,struct.unpack('>IIIIIIIBBBB',h[:32]))); v['name']=h[32:64].rstrip(b'\0').decode()
    hh=bytearray(h); hh[4:8]=b'\0'*4
    v['hcrc_ok']=zlib.crc32(bytes(hh))==v['hcrc']; v['dcrc_ok']=zlib.crc32(d[64:64+v['size']])==v['dcrc']; v['file_len']=len(d); v['trailing']=len(d)-64-v['size']
    return v
fs=sys.argv[1:]; P=[parse(f) for f in fs]
print('field'.ljust(10),*[f.split('/')[-1][:28].ljust(30) for f in fs])
for k in P[0]:
    vals=[(hex(p[k]) if isinstance(p[k],int) and not isinstance(p[k],bool) and k in('magic','hcrc','dcrc','load','ep') else p[k]) for p in P]
    print(k.ljust(10),*[str(x).ljust(30) for x in vals], '' if len(set(map(str,vals)))==1 else '<- differs')
