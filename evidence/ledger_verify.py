import collections,json,re,struct,zlib
from pathlib import Path

def ledger(path):
    data=Path(path).read_bytes();assert len(data)%160==0,'TORN_RECORD'
    prior=0;entries={};events=collections.Counter();selected=None;transitions=[]
    for i in range(len(data)//160):
        b=data[i*160:(i+1)*160];u32=lambda off:struct.unpack_from('<I',b,off)[0];u64=lambda off:struct.unpack_from('<Q',b,off)[0]
        assert b[:8]==b'PF4R21LG' and u32(8)==1 and u32(12)==160,'FORMAT'
        assert u64(16)==i+1 and u32(144)==prior,'SEQUENCE_CHAIN'
        crc=zlib.crc32(b[:148]);assert u32(148)==crc and u32(152)==crc^0xffffffff and u32(156)==0x52323121,'CRC'
        prior=crc;kind=u32(24);events[kind]+=1
        e={'sequence':i+1,'epoch':u32(32),'request':u64(48),'acquisition':u64(56),'session':u64(64),'payload_hash':u64(72),
           'patient':b[80:112].split(b'\0')[0].decode(),'measurement':b[112:144].hex(),'flags':u32(28),'outcome':None}
        if kind==2:selected=None
        if kind==3:selected=(e['patient'],e['session']);transitions.append(e)
        if kind==4:
            assert u32(36)==3 and e['request'] not in entries,'BEGIN_ROLE_OR_DUPLICATE'
            assert selected==(e['patient'],e['session']),'NO_DURABLE_SELECTION_FOR_BEGIN'
            assert e['session']>>32==e['epoch'] and e['acquisition']>>32==e['epoch'],'EPOCH'
            captured,value,sensor,unit,quality,reserved=struct.unpack('<QqIIII',bytes.fromhex(e['measurement']))
            assert (captured,value,sensor,unit,quality,reserved)==(e['request']*100,37000+e['request']%1000,1,1,0,0),'MEASUREMENT'
            e['outcome']='IN_PROGRESS';entries[e['request']]=e
        if kind in (5,6,8,9):
            old=entries[e['request']]
            if kind!=9:assert all(e[k]==old[k] for k in ('patient','session','acquisition','measurement','payload_hash')),'IDENTITY_OR_PAYLOAD_CHANGED'
            if kind==5:
                assert old['outcome']=='IN_PROGRESS','DUPLICATE_COMMIT'
                assert selected is not None and bool(e['flags']&1)==(e['session']!=selected[1]),'PRESERVATION_FLAG'
                old['outcome']='COMMITTED'
            if kind==6:
                assert old['outcome']=='IN_PROGRESS' and e['epoch']>old['epoch'],'RECOVERY_OUTCOME'
                old['outcome']='REACQUIRE_REQUIRED'
            if kind==8:assert e['flags'] in (2,4),'REPLAY_FLAG'
            if kind==9:
                mm=struct.unpack('<QqIIII',bytes.fromhex(e['measurement']));orig=struct.unpack('<QqIIII',bytes.fromhex(old['measurement']))
                assert e['patient']==old['patient'] and e['session']==old['session'] and mm[0]==orig[0] and mm[1]==orig[1]+1 and mm[2:]==orig[2:] and e['flags']&32,'CONFLICT'
        if kind in (4,5,6,8,9):
            h=1469598103934665603
            for byte in bytes.fromhex(e['measurement']):h=((h^byte)*1099511628211)&0xffffffffffffffff
            assert e['payload_hash']==(h or 1),'PAYLOAD_HASH'
    return {'records':len(data)//160,'events':dict(events),'entries':entries,'transitions':transitions}