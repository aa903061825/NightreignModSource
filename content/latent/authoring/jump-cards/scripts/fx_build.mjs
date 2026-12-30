// 成品特效 -> fx/out/f0089740NN.fxr + .ffxreslist。10 的翅膀是 fx_wings.mjs；06/11 按 data/fx-picks.json（效果选择）
import fs from 'node:fs';import {FXR,Game} from '../../../../../tools/deps/CCCode-FXR/dist/fxr.js';import {read,leaves,ab} from './fxr_life.mjs';import {v2} from './fx_v2.mjs';import {db} from './fx_db.mjs';import {ready} from './fx_ready.mjs';import {wings} from './fx_wings.mjs'
const OUT='fx/out/'
const RS=n=>{for(const b of ['commoneffects','commoneffects_dlc01','c0000']){const f=`fx/src/${b}/f${String(n).padStart(9,'0')}.ffxreslist`;if(fs.existsSync(f))return fs.readFileSync(f,'utf8').split(/\r?\n/).filter(Boolean)}throw Error('no reslist '+n)}
const list=[wings()]
if(fs.existsSync('data/fx-picks.json')){const {picked}=await import('./fx_picks.mjs');list.push(...picked())}
list.push(...v2(),...db(),...ready());list.sort((x,y)=>x[0]-y[0])
fs.mkdirSync(OUT,{recursive:true});const rep=[]
for(const [id,name,j,src,more=[]] of list){j.id=id;const lines=[...new Set([...src.flatMap(RS),...more])];const buf=Buffer.from(FXR.fromJSON(j).toArrayBuffer(Game.Nightreign)),back=FXR.read(ab(buf),Game.Nightreign),again=Buffer.from(FXR.fromJSON(back.toJSON()).toArrayBuffer(Game.Nightreign)),L=leaves(back.toJSON().root).filter(l=>l.app)
 const bad=L.filter(l=>l.em===399&&l.dur>=0&&l.dur<l.life-1e-6);const n=OUT+'f'+String(id).padStart(9,'0');fs.writeFileSync(n+'.fxr',buf);fs.writeFileSync(n+'.ffxreslist',lines.join('\r\n')+'\r\n')
 const r={id,name,bytes:buf.length,hdr:buf[4],states:back.toJSON().states,end:Math.max(...L.map(l=>l.end)),leaves:L.length,sounds:leaves(back.toJSON().root).map(l=>l.sound).filter(s=>s!=null&&s>0),oneTimeShort:bad.length,reslist:lines.length,roundtrip:buf.equals(again)};rep.push(r);if(!r.roundtrip||bad.length||r.hdr!==1||back.id!==id)throw Error('bad '+JSON.stringify(r));console.log(JSON.stringify(r))}
fs.writeFileSync('data/fx.json',JSON.stringify(rep,null,1));console.log('FX_BUILD_PASS',rep.length)
