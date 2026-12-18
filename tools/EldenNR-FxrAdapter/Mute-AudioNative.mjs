import fs from 'node:fs/promises';
import path from 'node:path';
import crypto from 'node:crypto';
import assert from 'node:assert/strict';
import {pathToFileURL} from 'node:url';
import {FXR} from '@cccode/fxr';

// Disable explicitly selected audio actions by replacing their native i16
// action discriminator with the null action (0), without reserialization.
export async function muteAudioNative(cfg, reportPath) {
  assert(Object.keys(cfg).every(k=>['source','output','expectedSourceSha256','selectors','sourceId','targetId'].includes(k)), 'Unknown config field');
  assert.notEqual(path.resolve(cfg.source),path.resolve(cfg.output),'In-place edit forbidden');
  for(const p of [cfg.output,reportPath]) assert(!(await fs.stat(p).catch(()=>null)),'Output exists: '+p);
  const hash=b=>crypto.createHash('sha256').update(b).digest('hex');
  const raw=await fs.readFile(cfg.source);
  assert.equal(hash(raw),cfg.expectedSourceSha256.toLowerCase(),'Stale source');
  assert.equal(raw.readUInt32LE(0),0x00525846,'Expected little-endian FXR');
  const read=b=>FXR.read(b.buffer.slice(b.byteOffset,b.byteOffset+b.byteLength)).toJSON();
  const before=read(raw),desired=structuredClone(before),edits=[],paths=new Set();
  const at=(o,p)=>p.reduce((v,k)=>{assert(v&&typeof v==='object'&&Object.hasOwn(v,k),'Missing selector');return v[k];},o);
  assert(Array.isArray(cfg.selectors)&&cfg.selectors.length>0,'Explicit audio selectors required');
  for(const s of cfg.selectors){
    assert(Object.keys(s).every(k=>['path','expected'].includes(k))&&Array.isArray(s.path),'Invalid selector');
    assert(['nodeAudio','emissionAudio'].includes(s.path.at(-1)),'Only audio slots may be muted');
    assert(s.path.every(k=>!['__proto__','prototype','constructor'].includes(k)),'Unsafe selector');
    assert(!paths.has(JSON.stringify(s.path)),'Duplicate selector');paths.add(JSON.stringify(s.path));
    assert.deepEqual(at(before,s.path),s.expected,'Stale audio');
    assert([75,81].includes(s.expected?.type)&&Number.isInteger(s.expected.sound),'Unsupported audio action');
    const one=structuredClone(before);at(one,s.path.slice(0,-1))[s.path.at(-1)]=null;
    const candidates=[];
    for(let offset=16;offset+2<=raw.length;offset+=2){
      if(raw.readInt16LE(offset)!==s.expected.type)continue;
      const probe=Buffer.from(raw);probe.writeInt16LE(0,offset);
      try{assert.deepEqual(read(probe),one);candidates.push(offset);}catch{}
    }
    assert.equal(candidates.length,1,'Audio action has no unique native owner');
    assert(!edits.some(e=>e.offset===candidates[0]),'Shared native action');
    edits.push({offset:candidates[0],before:s.expected.type,after:0,path:s.path,audio:s.expected});
    at(desired,s.path.slice(0,-1))[s.path.at(-1)]=null;
  }
  const out=Buffer.from(raw);for(const e of edits)out.writeInt16LE(0,e.offset);
  if(cfg.sourceId!==undefined||cfg.targetId!==undefined){
    assert.equal(before.id,cfg.sourceId);assert.equal(raw.readInt32LE(12),cfg.sourceId);
    assert(Number.isInteger(cfg.targetId)&&cfg.targetId>0&&cfg.targetId<0x7fffffff);
    assert.equal(path.basename(cfg.output),`f${String(cfg.targetId).padStart(9,'0')}.fxr`);
    out.writeInt32LE(cfg.targetId,12);desired.id=cfg.targetId;
  }
  assert.deepEqual(read(out),desired,'Unselected typed semantics changed');
  const inverse=Buffer.from(out);for(const e of edits)inverse.writeInt16LE(e.before,e.offset);
  inverse.writeInt32LE(raw.readInt32LE(12),12);assert.deepEqual(inverse,raw,'Unselected native bytes changed');
  assert.equal(hash(await fs.readFile(cfg.source)),hash(raw),'Input changed');
  await fs.mkdir(path.dirname(cfg.output),{recursive:true});await fs.writeFile(cfg.output,out,{flag:'wx'});
  assert.deepEqual(read(await fs.readFile(cfg.output)),desired,'Fresh readback differs');
  const report={status:'PASS',source:cfg.source,output:cfg.output,sourceSha256:hash(raw),outputSha256:hash(out),edits,sourceId:before.id,targetId:desired.id,bytes:out.length,nativeStoragePreserved:true,inverseBinaryExact:true,nonAudioSemanticsExact:true,freshReadback:true,gameplayVerified:false};
  await fs.mkdir(path.dirname(reportPath),{recursive:true});await fs.writeFile(reportPath,JSON.stringify(report,null,2),{flag:'wx'});return report;
}
if(process.argv[1]&&import.meta.url===pathToFileURL(path.resolve(process.argv[1])).href){
  const [config,report]=process.argv.slice(2);assert(config&&report,'Usage: node Mute-AudioNative.mjs config.json report.json');
  const r=await muteAudioNative(JSON.parse((await fs.readFile(config,'utf8')).replace(/^\uFEFF/,'')),report);console.log(`NATIVE_AUDIO_MUTE_PASS actions=${r.edits.length}`);
}
