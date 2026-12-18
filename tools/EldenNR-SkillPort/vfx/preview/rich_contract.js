// Shared by payload build, packed readback and the right-hand preview.
(()=>{
 const own=['rotationX','rotationY','rotationZ','angularSpeedX','angularSpeedY','angularSpeedZ'];
 const slots=['color1','color2','color3','bloomColor','unk_er_p2_3','unk_er_p2_4','unk_er_p2_5'];
 function values(p){
  if(typeof p==='number')return[p];
  if(Array.isArray(p))return p.flatMap(values);
  if(!p||typeof p!=='object')throw Error('Missing color property');
  if(p.modifiers?.length)throw Error('Unbounded color modifiers are not permitted');
  if(p.function){if(!['Linear','Stepped','Constant'].includes(p.function))throw Error('Color interpolation must have bounded extrema');return(p.keyframes||[]).flatMap(k=>values(k.value));}
  if('value'in p)return values(p.value);
  throw Error('Unknown color property');
 }
 function appearance(a,label='RichModel'){
  if(a.type!==10015)return null;
  for(const k of own)if(a[k]!==0)throw Error(label+': own '+k+' must be literal zero; bake static orientation and use parent NodeSpin');
  let peak=0;for(const k of slots){const v=values(a[k]);if(!v.length||v.some(x=>!Number.isFinite(x)||x>2))throw Error(label+': '+k+' exceeds 2 or has unknown extrema');peak=Math.max(peak,...v);}
  if(a.unk_er_f1_8!==-1||a.unk_er_f1_9!==-1||JSON.stringify(a.bloomColor)!=='[1,1,1,1]')throw Error(label+': vanilla 675886 prototype flags drifted');
  return{label,peak,rotationZero:true,angularSpeedZero:true,prototypeFlags:true};
 }
 function tree(fxr){const rows=[];function walk(n,path){for(const[c,x]of(n.configs||[]).entries()){if(x.appearance?.type===10015)rows.push(appearance(x.appearance,fxr.id+':'+path+'/'+c));}for(const[i,x]of(n.nodes||[]).entries())walk(x,path+'/'+i);}walk(fxr.root,'root');return rows;}
 globalThis.ABI_RICH_CONTRACT={appearance,tree};
})();
