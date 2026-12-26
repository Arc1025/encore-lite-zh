import struct,hashlib,sys,shutil
src,dst=sys.argv[1],sys.argv[2]
d=bytearray(open(src,'rb').read())
magic,=struct.unpack('<I',d[:4]); assert magic==0xfeedfacf
ncmds,=struct.unpack('<I',d[16:20])
off=32
sigcmd=None
for i in range(ncmds):
    cmd,size=struct.unpack('<II',d[off:off+8])
    if cmd==0x32:  # LC_BUILD_VERSION
        plat,minos,sdk=struct.unpack('<III',d[off+8:off+20])
        print("BUILD_VERSION platform=%d minos=%x sdk=%x"%(plat,minos,sdk))
        struct.pack_into('<I',d,off+8,2)          # PLATFORM_IOS
        struct.pack_into('<I',d,off+12,0x00100000) # minos 16.0.0
        struct.pack_into('<I',d,off+16,0x00110000) # sdk 17.0.0
    if cmd==0x1d:
        sigcmd=(off,); dataoff,datasize=struct.unpack('<II',d[off+8:off+16])
    off+=size
assert sigcmd, "no LC_CODE_SIGNATURE"
print("sig at",hex(dataoff),hex(datasize))
blob=bytes(d[dataoff:dataoff+datasize])
assert struct.unpack('>I',blob[:4])[0]==0xfade0cc0
cnt=struct.unpack('>I',blob[8:12])[0]
cd_off=None
for i in range(cnt):
    t,o=struct.unpack('>II',blob[12+8*i:20+8*i])
    if t==0: cd_off=o
assert cd_off is not None
cd=bytearray(blob[cd_off:])
_,length,version,flags,hashOff,identOff,nSpec,nCode,codeLimit=struct.unpack('>IIIIIIIII',cd[:36])
hashSize,hashType,platform,pageSize=cd[36],cd[37],cd[38],cd[39]
print("CD ver=%x flags=%x nCode=%d pageSize=%d codeLimit=%x hashType=%d"%(version,flags,nCode,1<<pageSize,codeLimit,hashType))
assert codeLimit<=dataoff, "codeLimit beyond signature"
ps=1<<pageSize
for i in range(nCode):
    s=i*ps; e=min(s+ps,codeLimit)
    cd[hashOff+i*hashSize:hashOff+(i+1)*hashSize]=hashlib.sha256(bytes(d[s:e])).digest()
d[dataoff+cd_off:dataoff+cd_off+len(cd)]=cd
open(dst,'wb').write(d)
print("written",dst,len(d))
