/** Execute only the selected source scheduler/material constructor in a VM.
 * No browser, renderer, source write or UI is created. Texture loading and
 * emitter shape geometry are inert carriers: their values are not used by
 * the birth scheduler. All curves/random/gradient/cap logic stays source code.
 */
const fs=require('node:fs'),vm=require('node:vm'),zlib=require('node:zlib'),crypto=require('node:crypto'),assert=require('node:assert/strict');
const [recipePath,outPath]=process.argv.slice(2);assert(recipePath&&outPath);
const r=JSON.parse(fs.readFileSync(recipePath,'utf8').replace(/^\uFEFF/,''));
const sha=b=>crypto.createHash('sha256').update(b).digest('hex');
function pinned(p){const b=fs.readFileSync(p.path);assert.equal(sha(b),p.sha256);return b;}
function packed(p){const text=pinned(p).toString('utf8');const match=text.slice(text.indexOf('=')+1).trim().match(/^"(?:[^"\\]|\\.)*"/);assert(match);return JSON.parse(zlib.gunzipSync(Buffer.from(JSON.parse(match[0]),'base64')));}
assert.equal(r.schema,'EldenNR.UnityVfx.SelectedPreviewCapture.v1');
const source=pinned(r.viewer).toString('utf8'),effect=packed(r.effect),actor=packed(r.actor);
pinned(r.three);const T=require(r.three.path);
const ctx=vm.createContext({T,window:{},console:{warn:()=>{}},effect});
const fragment=source.slice(source.indexOf('const fragmentShader=`'),source.indexOf('function blend('));
const math=source.slice(source.indexOf('const clamp='),source.indexOf('const packCache='));
const material=source.slice(source.indexOf('function blend('),source.indexOf('let renderer,'));
const scheduler=source.slice(source.indexOf('function schedule('),source.indexOf('function positionAt('));
assert(fragment.includes('gl_FragColor=vec4(rgb,alpha)')&&scheduler.includes('rateOverTime')&&!scheduler.includes('rateOverDistance'));
vm.runInContext(math+fragment+`\nconst vertexShader='void main(){gl_Position=vec4(0.0);}';
async function texture(key){const texture=new T.DataTexture(new Uint8Array([255,255,255,255]),1,1);texture.userData.sourceKey=key;return {texture};}
function shape(){return {position:new T.Vector3(),direction:new T.Vector3(0,0,1)};}
`+material+scheduler+`\nglobalThis.capture=async()=>{
const rows=[];for(const ps of effect.particles){const births=schedule(ps);rows.push({sourcePsId:ps.id.split(':').at(-1),fullSourcePsId:ps.id,name:ps.name,sourceRenderer:ps.renderer?.m_RenderMode,births:births.map(b=>({birth:b.birth,life:b.life,seed:b.seed,tint:b.tint}))});}
const fire=effect.particles.flatMap(p=>p.materials||[]).filter(m=>m.name==='mat_fire_113');
if(fire.length!==3||new Set(fire.map(m=>JSON.stringify(m))).size!==1)throw Error('Selected source fire materials differ');
const mat=await material(fire[0],true),uniforms={};for(const [key,row] of Object.entries(mat.uniforms)){const v=row.value;uniforms[key]=v?.isTexture?{sourceTextureKey:v.userData.sourceKey}:v?.toArray?v.toArray():v;}
return {birthRows:rows,fireMaterial:fire[0],fireUniforms:uniforms,fireFragment:mat.fragmentShader,fireState:{blendSrc:mat.blendSrc,blendDst:mat.blendDst,blendEquation:mat.blendEquation,side:mat.side,depthWrite:mat.depthWrite,depthTest:mat.depthTest},threeEnums:{SrcAlpha:T.SrcAlphaFactor,OneMinusSrcAlpha:T.OneMinusSrcAlphaFactor,AddEquation:T.AddEquation}};
};` ,ctx);
(async()=>{
 const result=await vm.runInContext('capture()',ctx);
 assert.equal(result.fireState.blendSrc,T.SrcAlphaFactor);assert.equal(result.fireState.blendDst,T.OneMinusSrcAlphaFactor);assert.equal(result.fireUniforms.premultiply,0);
 const weapons=actor.weapons.flatMap(w=>w.meshes.flatMap(ms=>ms.materials.filter(m=>m.source&&m.visible!==false).map(m=>({weapon:w.name,mesh:ms.name,sourceIdentity:m.source.cab+':'+m.source.id,color:m.color,texture:m.texture,visible:m.visible}))));
 assert.equal(weapons.length,4);assert(weapons.every(m=>JSON.stringify(m.color)==='[1,1,1,1]'));
 const report={schema:r.schema,state:'ACTUAL_SELECTED_SOURCE_CONSUMERS_CAPTURED',sourcePins:r,birthRows:result.birthRows,fireMaterial:result.fireMaterial,fireUniforms:result.fireUniforms,fireFragment:result.fireFragment,fireState:result.fireState,threeEnums:result.threeEnums,weapons,
 boundaries:['Source scheduler/material constructor executed verbatim with original Three math. Shape returns neutral geometry only for counts/life; textures are identity carriers only, no pixels rendered.','Selected target is a local preview derivative, not full original Unity/SRP.','Fan actual weapon path uses MeshBasicMaterial with map and stored color, ignoring original vertex mask colors and scene PBR lighting.']};
 fs.writeFileSync(outPath,JSON.stringify(report,null,2));console.log(JSON.stringify({state:report.state,systems:report.birthRows.length,totalBirths:report.birthRows.reduce((n,p)=>n+p.births.length,0),fireUniforms:Object.keys(report.fireUniforms).length,weapons:weapons.length}));
})().catch(e=>{console.error(e);process.exitCode=1;});
