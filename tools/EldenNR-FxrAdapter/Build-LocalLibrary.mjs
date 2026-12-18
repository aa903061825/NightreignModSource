// Restore the locally retained single-file FXR library without npm or network access.
// Node's built-in transformer erases TypeScript only; runtime roundtrip remains required.
import fs from 'node:fs/promises';
import path from 'node:path';
import {fileURLToPath} from 'node:url';
import {stripTypeScriptTypes} from 'node:module';
import crypto from 'node:crypto';
const here=path.dirname(fileURLToPath(import.meta.url));
const project=path.resolve(here,'../..');
const source=path.join(project,'tools/CCCode-FXR');
const ts=await fs.readFile(path.join(source,'src/fxr.ts'),'utf8');
const pkg=JSON.parse(await fs.readFile(path.join(source,'package.json'),'utf8'));
if(pkg.name!=='@cccode/fxr'||!ts.includes('class FXR')||!ts.includes('Nightreign'))throw new Error('Unexpected local library');
const js=stripTypeScriptTypes(ts,{mode:'transform',sourceUrl:'local:CCCode-FXR/src/fxr.ts'});
const out=path.join(source,'dist');await fs.mkdir(out,{recursive:true});
const dest=path.join(out,'fxr.js');const old=await fs.readFile(dest,'utf8').catch(()=>null);
if(old!==null&&old!==js)throw new Error('Existing compiled library differs; reconcile before replacing');
await fs.writeFile(dest,js);
const modules=path.join(project,'tools/node_modules/@cccode');await fs.mkdir(modules,{recursive:true});
const link=path.join(modules,'fxr');const real=await fs.realpath(link).catch(()=>null);
if(real!==null&&path.resolve(real)!==path.resolve(source))throw new Error('Existing module points elsewhere');
if(real===null)await fs.symlink(source,link,'junction');
const hash=b=>crypto.createHash('sha256').update(b).digest('hex');
console.log(JSON.stringify({status:'LOCAL_RUNTIME_MODULE_RESTORED',version:pkg.version,sourceSha256:hash(ts),outputSha256:hash(js),output:dest,node:process.version,typeChecking:false,network:false}));
