// Extend the offline catalog with a separate native/current comparison axis.
const changeLabels={motion:'动作配置不同',skill:'默认战技不同',extra_effect:'额外效果参数',effect:'效果参数不同',effect_variant:'NR 其他载体已有同类',effect_review:'效果链待核对',casting:'触媒能力不同',model:'模型入口不同',numbers:'基础数值不同'};
Object.assign(state,{compareTo:'native',existence:'',change:''});
const comparisonCss=document.createElement('style');comparisonCss.textContent=`
.comparison-controls{padding-top:14px;border-top:1px solid var(--border)}
.table .pick{width:4%}.table .namecol{width:29%}.table .idcol{width:15%}.table .comparecol{width:30%}.table .statuscol{width:22%}
.change-badges{display:flex;gap:5px;flex-wrap:wrap;margin-top:8px}.change-badges span{font-size:11px;padding:2px 6px;border-radius:4px;background:#edf0e8;color:#425443}.comparison-id{display:block;margin-top:4px;font:11px/1.5 Consolas,monospace;color:var(--muted)}
.difference-table{width:100%;font-size:12px;border-collapse:collapse;margin-top:12px;table-layout:fixed}.difference-table th{text-align:left;font-weight:500;color:var(--muted);background:#f0f3eb}.difference-table th,.difference-table td{padding:8px;border-bottom:1px solid var(--border);overflow-wrap:anywhere}.difference-table th:first-child{width:40%}.comparison-summary{margin-top:8px;font-size:12px;color:var(--muted)}.comparison-section details{margin-top:16px}.comparison-section summary{font-weight:600;font-size:14px}.wiki-hint{font-size:11px;color:#796533;margin-top:7px}
@media(max-width:760px){.table .pick{display:none}.table .namecol{width:36%}.table .idcol{width:19%}.table .comparecol{width:45%}.table .statuscol{display:none}.comparison-controls .field{min-width:130px}.comparison-summary{display:none}.change-badges span{font-size:10px}.difference-table th:first-child{width:38%}}
`;document.head.append(comparisonCss);
const controls=document.createElement('div');controls.className='filterrow comparison-controls';controls.innerHTML=`
<div class="field"><label for="compare-to">对照基准</label><select id="compare-to"><option value="native">NR 原生安装文件</option><option value="current">当前整合包 ${e(data.meta.currentVersion)}</option></select></div>
<div class="field"><label for="nr-existence">NR 是否已有</label><select id="nr-existence"><option value="">所有存在情况</option><option value="present">已有对应定义</option><option value="unmatched">没有匹配条目</option><option value="review">同名 / 同 ID 待核对</option></select></div>
<div class="field"><label for="change-type">ERR 相对它的改动</label><select id="change-type"><option value="">所有改动情况</option><option value="functional">动作 / 战技 / 效果 / 模型差异</option>${Object.entries(changeLabels).map(([k,v])=>`<option value="${k}">${e(v)}</option>`).join('')}<option value="wiki_motion">历史 Wiki 的动作线索（待核对）</option></select></div>`;
document.querySelector('.filters .quick').before(controls);
const quickCompare=document.createElement('button');quickCompare.textContent='NR 已有，但 ERR 有改动';quickCompare.setAttribute('aria-pressed','false');document.querySelector('.quick').append(quickCompare);
function comparisonOf(i){return i.nrComparison?.[state.compareTo==='native'?'vsNative':'vsCurrent']}
function existenceOf(i){return i.nrComparison?.[state.compareTo]}
const matchesWithoutComparison=matches;
matches=function(i){
 if(!matchesWithoutComparison(i))return false;
 const x=existenceOf(i),tags=comparisonOf(i)?.tags||[];
 if(state.existence==='present'&&x?.state!=='matched')return false;
 if(state.existence==='unmatched'&&x?.state!=='unmatched')return false;
 if(state.existence==='review'&&!['ambiguous','id_collision'].includes(x?.state))return false;
 if(state.change==='functional'&&!tags.some(t=>t!=='numbers'))return false;
 if(state.change==='wiki_motion'&&!i.wikiReference?.historicalHint?.tags.includes('motion'))return false;
 if(state.change&&!['functional','wiki_motion'].includes(state.change)&&!tags.includes(state.change))return false;
 return true;
};
function valueText(value){if(Array.isArray(value))return value.length?value.map(valueText).join(' / '):'已查效果链未见该特征';if(typeof value==='number')return Number(value.toFixed(4)).toString();return String(value??'未声明')}
function comparisonCell(i){const x=existenceOf(i),d=comparisonOf(i);const native=state.compareTo==='native';const label=native?i.nativeLabel:i.currentLabel;
 if(!x)return '<span class="badge">尚未核对</span>';
 const tags=d?.tags||[];const actual=tags.filter(t=>t!=='numbers');const hint=i.wikiReference?.historicalHint;
 const first=d?.differences.find(c=>['motion','skill','extra_effect','casting'].includes(c.category));
 return `<span class="badge ${x.state==='matched'?'accepted':x.state==='unmatched'?'':'review'}">${e(label)}</span>${x.rowId!==null?`<span class="comparison-id">NR ID ${e(x.rowId)}</span>`:''}<div class="change-badges">${(actual.length?actual:tags).slice(0,3).map(t=>`<span>${e(changeLabels[t])}</span>`).join('')}${actual.length>3?`<span>另 ${actual.length-3} 类</span>`:''}</div>${first?`<p class="comparison-summary">${e(first.label)}：${e(valueText(first.nr))} → ${e(valueText(first.err))}</p>`:x.state==='matched'?'<p class="comparison-summary">展开查看已查范围与待核对部分</p>':''}${hint?.tags.includes('motion')&&!tags.includes('motion')?'<p class="wiki-hint">历史 Wiki 有动作线索，资源待核对</p>':''}`;
}
const renderBeforeComparison=render;
render=function(){
 document.querySelectorAll('[data-tab]').forEach(b=>b.setAttribute('aria-pressed',b.dataset.tab===state.tab));document.querySelectorAll('[data-quick]').forEach(b=>b.setAttribute('aria-pressed',b.dataset.quick===state.quick));
 quickCompare.setAttribute('aria-pressed',state.existence==='present'&&state.change==='functional');
 if(state.tab==='components'){renderBeforeComparison();return}
 $('pagebar').classList.remove('off');const found=data.items.filter(matches),pages=Math.max(1,Math.ceil(found.length/pageSize));state.page=Math.min(state.page,pages);const rows=found.slice((state.page-1)*pageSize,state.page*pageSize);
 $('results').textContent=`${found.length.toLocaleString()} 项 · 对照${state.compareTo==='native'?' NR 原生':'当前整合包'}`;
 $('content').innerHTML=rows.length?`<div class="tablebox"><table class="table"><thead><tr><th class="pick">选择</th><th class="namecol">ERR 内容</th><th class="idcol">ERR 源 ID</th><th class="comparecol">NR 已有情况与 ERR 差异</th><th class="statuscol">移植记录</th></tr></thead><tbody>${rows.map(i=>`<tr><td class="pick"><input type="checkbox" data-select="${e(i.key)}" ${selected.has(i.key)?'checked':''} aria-label="选择 ${e(i.name)}"></td><td><button class="namebtn" data-detail="${e(i.key)}">${e(i.name)}</button><span class="english">${e(i.english)}</span><p class="substatus">${e(i.category)}</p><p class="summary">${e(i.summary)}</p></td><td><span class="mono">${e(i.sourceId)}</span><span class="type">${e(i.table)}</span></td><td>${comparisonCell(i)}</td><td class="statuscol">${badge(i)}<p class="substatus">${e(i.integration)}</p>${i.defaultExcluded?'<p class="substatus">已登记暂不加入</p>':''}</td></tr>`).join('')}</tbody></table></div>`:'<div class="tablebox empty"><h3>没有符合条件的内容</h3><p>可以放宽“NR 是否已有”或改动类型，再按名称搜索。</p></div>';
 $('pageinfo').textContent=`第 ${state.page} / ${pages} 页 · 每页 ${pageSize} 项`;$('prev').disabled=state.page<=1;$('next').disabled=state.page>=pages;
 document.querySelectorAll('[data-detail]').forEach(b=>b.onclick=()=>showItem(b.dataset.detail));document.querySelectorAll('[data-select]').forEach(b=>b.onchange=()=>toggleSelect(b.dataset.select));
};
for(const [id,key] of [['compare-to','compareTo'],['nr-existence','existence'],['change-type','change']])$(id).onchange=()=>{state[key]=$(id).value;state.page=1;render()};
quickCompare.onclick=()=>{Object.assign(state,{kind:'武器',category:'',status:'',quick:'',integration:'',existence:'present',change:'functional',tab:'items',page:1});$('status').value='';$('integration').value='';$('nr-existence').value='present';$('change-type').value='functional';nav();categories();render()};
const resetBeforeComparison=$('reset').onclick;$('reset').onclick=()=>{Object.assign(state,{existence:'',change:'',compareTo:'native'});$('nr-existence').value='';$('change-type').value='';$('compare-to').value='native';resetBeforeComparison()};
function differenceDetails(i,which){const native=which==='native',x=i.nrComparison?.[which],d=i.nrComparison?.[native?'vsNative':'vsCurrent'];const title=native?'NR 原生安装文件':'当前整合包 '+data.meta.currentVersion;if(!x)return '';
 let body=`<h3>${e(title)}</h3><p><span class="badge ${x.state==='matched'?'accepted':'review'}">${e(native?i.nativeLabel:i.currentLabel)}</span></p><p class="muted">${e(x.method)}${x.rowId!==null?' · '+e(i.table)+' '+e(x.rowId):''}</p>`;
 if(x.candidateIds.length>1)body+=`<p class="muted">同名候选 ID：${e(x.candidateIds.join(', '))}</p>`;
 if(d){body+=`<p class="muted">${e(d.motionStatus||d.boundary)}</p>`;
 if(d.arts)body+=`<p class="comparison-summary">默认战技：NR ${e(d.arts.nrName||'未解析名称')} (${e(d.arts.nrId)}) → ERR ${e(d.arts.errName||'未解析名称')} (${e(d.arts.errId)})</p>`;
 const functional=d.differences.filter(z=>z.category!=='numbers'),numeric=d.differences.filter(z=>z.category==='numbers');
 const diffTable=arr=>`<table class="difference-table"><thead><tr><th>属性</th><th>NR</th><th>ERR</th></tr></thead><tbody>${arr.map(z=>`<tr><td>${e(z.label)}<span class="type">${e(z.field)}</span>${z.errEffectIds?.length?`<span class="type">ERR SpEffect ${e(z.errEffectIds.join(', '))}</span>`:''}</td><td>${e(valueText(z.nr))}${z.nrOtherCarrierValues?.length?`<span class="type">其他载体已见：${e(valueText(z.nrOtherCarrierValues))}</span>`:''}${z.nrEffectIds?.length?`<span class="type">NR SpEffect ${e(z.nrEffectIds.join(', '))}</span>`:''}</td><td>${e(valueText(z.err))}${z.errRaw!==undefined?`<span class="type">ERR 原值 ${e(z.errRaw)} ÷ 10</span>`:''}</td></tr>`).join('')}</tbody></table>`;
 body+=functional.length?diffTable(functional):'<p class="muted">已查配置未检出这类差异；不代表动作资源和运行逻辑等价。</p>';
 if(numeric.length)body+=`<details><summary>${numeric.length} 项基础数值差异</summary>${diffTable(numeric)}<p class="muted">来自各自基础参数行，不是角色实机面板，也不是移植建议值。FP／耐力量值先按 ERR ÷ 10 展示 NR 量纲。</p></details>`;
 if(d.nrEffects?.attachText)body+=`<p class="muted">NR 固有附加效果文本：${e(d.nrEffects.attachText)}</p>`;
 if(d.nrEffects?.carrierEffects?.length){const p=d.nrEffects;body+=`<p class="muted">效果对比取样：${e(p.carrierSelectionMethod)} · ${e(p.selectedCarrierIds.join(', '))}。其他品质和特殊载体单独列出。</p><details><summary>查看 ${p.carrierEffects.length} 个 NR 生成载体与附加效果</summary><table class="difference-table"><thead><tr><th>生成载体 ID</th><th>等级 / 诅咒</th><th>固定附加效果</th></tr></thead><tbody>${p.carrierEffects.map(c=>`<tr><td class="mono">${e(c.carrierId)}</td><td>${e(c.level)} / ${c.isCursed?'是':'否'}</td><td>${c.fixedEffects.length?c.fixedEffects.map(a=>`${e(a.text||'效果说明未解析')}<span class="type">AttachEffect ${e(a.attachEffectId)} · 池 ${e(a.poolId)}</span>`).join('<br>'):'未解析到单一确定效果'}${c.randomPools.length?`<span class="type">另有 ${c.randomPools.length} 个随机池，未当成固有能力</span>`:''}</td></tr>`).join('')}</tbody></table></details>`}
 if(d.nrEffects?.missingDefinitions?.length||d.nrEffects?.runtimeOnlyAttachmentIds?.length)body+=`<p class="muted">待核对：缺少效果定义 ${e((d.nrEffects.missingDefinitions||[]).join(', ')||'无')}；需要另查运行逻辑的附加效果 ${e((d.nrEffects.runtimeOnlyAttachmentIds||[]).join(', ')||'无')}。</p>`;
 if(!native)body+='<p class="muted">当前包的已验收 NR 适配可能有意保留不同数值或行为；这里发现的差异不会自动变成待移植／修复项。</p>';
 body+='<p class="muted">“额外效果参数”只表示已解码链中的字段差异。NR 的特殊状态可能另行解释这些字段，应同时看上方真实附加效果说明；不能仅凭字段名断言新增了某种能力。其他固定载体已有同类字段时会单独标注。</p>';
 } else body+='<p class="muted">没有确定的一对一条目，所以尚未自动生成差异结论。目录保留源内容和待核对状态。</p>';
 return body;
}
const showItemBeforeComparison=showItem;
showItem=function(key){showItemBeforeComparison(key);const i=data.items.find(x=>x.key===key);if(!i?.nrComparison)return;
 const main=state.compareTo,other=main==='native'?'current':'native';const comparisonHtml=`<section class="section comparison-section"><h3>NR 已有情况与相对改动</h3><p class="muted">${e(i.nrComparison.existenceBoundary)}</p><div class="port">${differenceDetails(i,main)}</div><details><summary>另一个基准：${other==='native'?'NR 原生':'当前整合包'}</summary>${differenceDetails(i,other)}</details></section>`;
 $('detail-body').insertAdjacentHTML('afterbegin',comparisonHtml);
 const facts=i.nrComparison.errEffects?.facts||[];
 if(facts.length){$('detail-body').insertAdjacentHTML('beforeend',`<section class="section"><h3>ERR 效果定义与 ID</h3><p class="muted">记录已查直接槽与替换／周期／攻击后续引用；这些参数事实不代替实机触发验证。</p><details><summary>查看 ${facts.length} 个效果字段</summary><table class="difference-table"><thead><tr><th>来源与字段</th><th>ERR 原值</th><th>NR 量纲</th></tr></thead><tbody>${facts.map(f=>`<tr><td>${e(f.role)} · ${e(f.label)}<span class="type">SpEffect ${e(f.effectId)} / ${e(f.field)}</span><span class="type">持续 ${e(f.duration)} · 间隔 ${e(f.interval)}</span></td><td>${e(valueText(f.rawValue))}</td><td>${e(valueText(f.normalizedValue))}${f.normalizedByTen?' (÷10)':''}</td></tr>`).join('')}</tbody></table></details></section>`)}
 if(i.wikiReference){const w=i.wikiReference,h=w.historicalHint;$('detail-body').insertAdjacentHTML('beforeend',`<section class="section"><h3>Wiki 设计线索</h3><p><a href="${e(w.url)}" target="_blank" rel="noopener">Vanilla Weapons Changes</a></p><p class="muted">这份页面比较的是原版 Elden Ring → ERR，不是 NR → ERR。本次实际 NR 差异由上面的本机文件对照生成。</p>${h?`<p class="muted">已有历史缓存提示：${e(h.tags.map(t=>({motion:'动作',effect:'效果',casting:'触媒',model:'模型'}[t])).join('、'))}。这些只作为查找线索，未自动当成当前版本已确认差异。</p><p class="muted">${e(h.versionBoundary)}</p>`:''}<p class="muted">${e(w.status)} 页面内可搜索：${e(w.searchHint)}</p></section>`)}
};
const briefBeforeComparison=brief;
brief=function(i){const c=i.nrComparison;if(!c)return briefBeforeComparison(i);const lines=['NR 原生：'+i.nativeLabel+' / '+(c.native.rowId??'待匹配'),'当前包：'+i.currentLabel+' / '+(c.current.rowId??'待匹配')];for(const [label,d]of [['相对 NR 原生',c.vsNative],['相对当前包',c.vsCurrent]])if(d)lines.push(label+'：'+d.differences.map(x=>x.label+' '+valueText(x.nr)+' → '+valueText(x.err)).join('；'));return briefBeforeComparison(i)+'\n\n'+lines.join('\n')+'\n参数同值不证明动作资源同源；Wiki 的原版 ER 对比不可直接当 NR 差异。'};
document.querySelector('.intro').textContent='先看 NR 已经有什么，再选 ERR 值得移植的动作、战技和额外效果。每项都保留源 ID、NR ID 与移植范围。';
const nc=data.meta.comparison?.byKind?.['武器']||{},wc=data.meta.comparison?.weaponChangeCounts||{};
$('stats').innerHTML=[[data.items.length.toLocaleString(),'可查源条目','均有真实参数 ID'],[nc['NR 原生已有']||0,'NR 原生已有武器','名称与参数定义已匹配'],[wc.motion||0,'动作配置存在差异','动画资源仍按项核对'],[data.items.filter(i=>i.ports.length).length,'已关联移植记录','与原生存在性分开记录']].map(([n,t,s])=>`<div class="stat"><span>${e(t)}</span><strong>${e(n)}</strong><small>${e(s)}</small></div>`).join('');
render();
