import test from 'node:test';import assert from 'node:assert/strict';import fs from 'node:fs';import {readLedger,crc32} from '../ledger.mjs';
test('CRC matches standard known vector',()=>assert.equal(crc32(Buffer.from('123456789')),0xcbf43926));
test('independently parse real immutable R3 ledger and retained work identity',()=>{
 const file=new URL('./fixtures/native-ledger.bin',import.meta.url);const b=fs.readFileSync(file);const result=readLedger(b);assert.equal(result.summary.records,21);assert.equal(result.entries.get('82001').patient,'MAYA');assert.equal(result.entries.get('82002').outcome,'REACQUIRE_REQUIRED');assert.equal(result.entries.get('82004').patient,'JORDAN');
 const corrupt=Buffer.from(b);corrupt[200]^=1;assert.throws(()=>readLedger(corrupt),/CRC/);assert.throws(()=>readLedger(b.subarray(0,b.length-1)),/torn/);
});
test('a valid CRC cannot mask a changed patient owner on COMMIT',()=>{
 const file=new URL('./fixtures/native-ledger.bin',import.meta.url);const b=Buffer.from(fs.readFileSync(file));let prior=0,changed=false;
 for(let p=0;p<b.length;p+=160){if(!changed&&b.readUInt32LE(p+24)===5){b.fill(0,p+80,p+112);b.write('JORDAN',p+80);changed=true;}b.writeUInt32LE(prior,p+144);const crc=crc32(b.subarray(p,p+148));b.writeUInt32LE(crc,p+148);b.writeUInt32LE((crc^0xffffffff)>>>0,p+152);prior=crc;}
 assert.throws(()=>readLedger(b),/owner/);
});
