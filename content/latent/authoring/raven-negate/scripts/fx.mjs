
import fs from 'node:fs';import {FXR,Game} from '../../../../../tools/deps/CCCode-FXR/dist/fxr.js'
const W='./',D='inputs/',M=JSON.parse(fs.readFileSync(D+'manifest.json','utf8')).files,OUT=W+'fx/out/'
const ab=b=>b.buffer.slice(b.byteOffset,b.byteOffset+b.byteLength),drift=+process.argv[2];if(![89290141,89290142].includes(drift))throw Error('which drift?')
fs.mkdirSync(OUT,{recursive:true})
for(const [id,from] of [[8974198,89290140],[8974199,drift]]){const m=M.find(x=>x.id===from),src=fs.readFileSync(D+m.file),j=FXR.read(ab(src),Game.Nightreign).toJSON();j.id=id
 const buf=Buffer.from(FXR.fromJSON(j).toArrayBuffer(Game.Nightreign)),back=FXR.read(ab(buf),Game.Nightreign).toJSON();if(back.id!==id||JSON.stringify({...back,id:0})!==JSON.stringify({...j,id:0}))throw Error('roundtrip '+id)
 const s=JSON.stringify(back);if(/"sound":\s*[1-9]/.test(s))throw Error('sound '+id)
 const res=[...m.textures.map(t=>t+'.tif'),...m.models.map(t=>t+'.sib')],n=OUT+'f'+String(id).padStart(9,'0');fs.writeFileSync(n+'.fxr',buf);fs.writeFileSync(n+'.ffxreslist',res.join('\r\n')+'\r\n');console.log('FX',id,m.name,buf.length,src.length,JSON.stringify(back.states),res.join(' '))}
