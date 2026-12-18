"""Read-only ERR / installed NR / current bundle comparisons.

Name+PARAM matches prove definitions, never gameplay equivalence. Effect IDs are
resolved within their own game before comparing selected numeric semantics.
"""
import collections
import json
import re
from pathlib import Path
from identity_rules import resolve_alias, attach_replacement_target

PREFIX={'EquipParamWeapon':'Weapon','Magic':'Magic','EquipParamGoods':'Goods',
        'SwordArtsParam':'Arts','EquipParamAccessory':'Accessory','EquipParamProtector':'Protector'}
MOTION={'wepmotionCategory':'基础动作类别','wepmotionOneHandId':'单手动作类型',
        'wepmotionBothHandId':'双手动作类型','behaviorVariationId':'攻击派生配置'}
NUMBERS={'attackBasePhysics':'基础物理攻击','attackBaseMagic':'基础魔力攻击','attackBaseFire':'基础火攻击',
         'attackBaseThunder':'基础雷攻击','attackBaseDark':'基础圣攻击','correctStrength':'力量补正系数',
         'correctAgility':'灵巧补正系数','correctMagic':'智力补正系数','correctFaith':'信仰补正系数',
         'correctLuck':'感应补正系数','staminaConsumptionRate':'攻击耐力消耗倍率','weight':'重量',
         'properStrength':'力量需求','properAgility':'灵巧需求','properMagic':'智力需求','properFaith':'信仰需求','properLuck':'感应需求'}
FEATURES={
 'physicsAttackRate':('物理伤害倍率',1),'magicAttackRate':('魔力伤害倍率',1),
 'fireAttackRate':('火伤害倍率',1),'thunderAttackRate':('雷伤害倍率',1),'darkAttackRate':('圣伤害倍率',1),
 'physicsAttackPowerRate':('物理攻击力倍率',1),'magicAttackPowerRate':('魔力攻击力倍率',1),
 'fireAttackPowerRate':('火攻击力倍率',1),'thunderAttackPowerRate':('雷攻击力倍率',1),'darkAttackPowerRate':('圣攻击力倍率',1),
 'physicsAttackPower':('物理攻击力加算',0),'magicAttackPower':('魔力攻击力加算',0),
 'fireAttackPower':('火攻击力加算',0),'thunderAttackPower':('雷攻击力加算',0),'darkAttackPower':('圣攻击力加算',0),
 'changeHpRate':('每次生命变化百分比（负为恢复）',0),'changeHpPoint':('每次生命变化点数（负为恢复）',0),
 'changeMpRate':('每次 FP 变化百分比（负为恢复）',0),'changeMpPoint':('每次 FP 变化点数（负为恢复）',0),
 'changeStaminaRate':('每次耐力变化百分比（负为恢复）',0),'changeStaminaPoint':('每次耐力变化点数（负为恢复）',0),
 'mpRecoverChangeSpeed':('FP 恢复速度加算',0),'staminaRecoverChangeSpeed':('耐力恢复速度加算',0),
 'maxHpRate':('最大生命倍率',1),'maxMpRate':('最大 FP 倍率',1),'maxStaminaRate':('最大耐力倍率',1),
 'consumeStaminaRate':('耐力消耗倍率',1),'staminaAttackRate':('削精倍率',1),'guardStaminaCutRate':('防御耗精倍率',1),
 'saAttackPowerRate':('削韧倍率',1),'toughnessDamageCutRate':('受削韧倍率',1),
 'poizonAttackPower':('中毒积累',0),'diseaseAttackPower':('猩红腐败积累',0),
 'bloodAttackPower':('出血积累',0),'freezeAttackPower':('冻伤积累',0),
 'sleepAttackPower':('睡眠积累',0),'madnessAttackPower':('发狂积累',0),'curseAttackPower':('死亡积累',0),
 'slashDamageCutRate':('承受斩击伤害倍率',1),'blowDamageCutRate':('承受打击伤害倍率',1),
 'thrustDamageCutRate':('承受突刺伤害倍率',1),'neutralDamageCutRate':('承受普通物理伤害倍率',1),
 'magicDamageCutRate':('承受魔力伤害倍率',1),'fireDamageCutRate':('承受火伤害倍率',1),
 'thunderDamageCutRate':('承受雷伤害倍率',1),'darkDamageCutRate':('承受圣伤害倍率',1)}
CHAINS=('replaceSpEffectId','cycleOccurrenceSpEffectId','atkOccurrenceSpEffectId')
NORMALIZE_TENTH={'changeMpPoint','changeStaminaPoint','mpRecoverChangeSpeed','staminaRecoverChangeSpeed'}

def norm(s):
    return re.sub(r'\s+',' ',str(s or '').replace('’',"'").replace('‘',"'")).strip().casefold()

def good(s):return bool(s and norm(s) not in ('[error]','error','[dummy]','-'))

def fmg(dataset,lang,base):
    out={}
    for name in (base,base+'_dlc01',base+'_dlc02'):
        for r in dataset['texts'][lang].get(name,{}).get('entries',[]):
            if good(r['text']):out[r['id']]=r['text']
    return out

class Index:
    def __init__(self,d):
        self.d=d;self.rows={t:{r['id']:r for r in rows if r['occurrence']==0} for t,rows in d['tables'].items()}
        self.carriers=collections.defaultdict(list);self.pools=collections.defaultdict(set)
        for carrier in d['tables'].get('EquipParamCustomWeapon',[]):self.carriers[carrier['cells']['targetWeaponId']].append(carrier)
        for entry in d['tables'].get('AttachEffectTableParam',[]):
            if entry['cells']['chanceWeight']>0 or entry['cells']['chanceWeight_dlc']>0:self.pools[entry['id']].add(entry['cells']['attachEffectId'])
        self.names={};self.byname={}
        for table,prefix in PREFIX.items():
            if d['game']=='ER' and table=='Magic':prefix='Goods'
            names={lang:fmg(d,lang,prefix+'Name') for lang in ('zh','en')};self.names[table]=names
            self.byname[table]={lang:collections.defaultdict(list) for lang in ('zh','en')}
            for lang in ('zh','en'):
                for rid,text in names[lang].items():
                    if rid in self.rows.get(table,{}):self.byname[table][lang][norm(text)].append(rid)
        self.attach_text={lang:{**fmg(d,lang,'AttachEffectName'),**fmg(d,lang,'AttachEffectInfo')} for lang in ('zh','en')}

    def match(self,item):
        table=item['table'];rid=item['sourceId'];names=self.names[table]
        alias=resolve_alias(self,item)
        if alias is not None:return alias
        terms={'en':norm(item['english']),'zh':norm(item['name'])}
        same=rid in self.rows.get(table,{})
        if same and any(terms[l] and terms[l]==norm(names[l].get(rid)) for l in terms):
            selected=rid;method='同表同 ID，名称吻合';candidates=[rid]
        else:
            sets=[set(self.byname[table][l].get(terms[l],[])) for l in ('en','zh') if terms[l]]
            nonempty=[s for s in sets if s]
            candidates=sorted(set.intersection(*nonempty) if nonempty else set())
            method='同类型名称匹配'
            selected=candidates[0] if len(candidates)==1 else None
            if len(candidates)>1 and table=='EquipParamWeapon':
                roots=[n for n in candidates if n%10000==0]
                if len(roots)==1:selected=roots[0];method='名称匹配，唯一未强化／质变根'
        state='matched' if selected is not None else 'ambiguous' if candidates else 'id_collision' if same else 'unmatched'
        return {'state':state,'exists':bool(candidates),'rowId':selected,'candidateIds':candidates,
                'method':method if candidates else '同 ID 名称不同，未认作同一内容' if same else '同类型参数与名称未匹配',
                'name':names['zh'].get(selected,'') if selected is not None else '',
                'english':names['en'].get(selected,'') if selected is not None else '',
                'row':self.rows.get(table,{}).get(selected)}

    def effect_profile(self,row):
        cells=row['cells'];roots=[]
        for k,v in cells.items():
            if re.fullmatch(r'(residentSpEffectId\d*|spEffectBehaviorId\d+)',k) and isinstance(v,int) and v>0:
                roots.append(('持有效果' if k.startswith('resident') else '命中效果',v,k))
        attached=cells.get('attachEffectId',0);attach=self.rows.get('AttachEffectParam',{}).get(attached)
        direct_attaches={attached} if attached>0 else set()
        attach_ids=set(direct_attaches);carrier_info=[];runtime_only=[];alternative_roots=[]
        for carrier in self.carriers.get(row['id'],[]):
            cc=carrier['cells'];fixed=[];random=[]
            for slot in range(1,7):
                pool=cc.get('attachEffectTableId_'+str(slot),0);aids=self.pools.get(pool,set())
                if len(aids)==1 and next(iter(aids))>0:
                    aid=next(iter(aids));attach_ids.add(aid);ad=self.rows.get('AttachEffectParam',{}).get(aid)
                    fixed.append({'poolId':pool,'attachEffectId':aid,'text':self.attach_text['zh'].get(ad['cells'].get('attachTextId')) if ad else None})
                elif aids:random.append({'poolId':pool,'possibleEffectCount':len(aids)})
            carrier_info.append({'carrierId':carrier['id'],'level':cc.get('weaponLevel'),'isCursed':cc.get('isCursed'),
                                 'fixedEffects':fixed,'randomPools':random})
        primary=[c for c in carrier_info if c['carrierId']==row['id'] and not c['isCursed']]
        carrier_method='同 ID、非诅咒生成载体' if primary else '非诅咒载体共有的固定效果'
        if not primary:primary=[c for c in carrier_info if not c['isCursed']]
        fixed_sets=[{f['attachEffectId'] for f in c['fixedEffects']} for c in primary]
        selected_attaches=direct_attaches | (set.intersection(*fixed_sets) if fixed_sets else set())
        for aid in sorted(attach_ids):
            ad=self.rows.get('AttachEffectParam',{}).get(aid)
            if not ad:
                if aid in selected_attaches:runtime_only.append(aid)
                continue
            refs=[]
            for k in ('onHitSpEffect','passiveSpEffectId_1','passiveSpEffectId_2','passiveSpEffectId_3','permanentSpEffectId'):
                v=ad['cells'].get(k,0)
                if v>0:
                    (roots if aid in selected_attaches else alternative_roots).append(('命中效果' if k=='onHitSpEffect' else '持有效果',v,'AttachEffectParam:'+str(aid)+':'+k));refs.append(v)
            if not refs and aid in selected_attaches:runtime_only.append(aid)
        facts=[];missing=[];visited=set();queue=[(role,rid,field,rid,'selected') for role,rid,field in roots]+[(role,rid,field,rid,'alternative') for role,rid,field in alternative_roots]
        while queue:
            role,rid,via,root,scope=queue.pop(0)
            if (scope,role,rid) in visited:continue
            visited.add((scope,role,rid));effect=self.d['effects'].get(str(rid),{})
            if not effect or effect.get('missing'):
                if scope=='selected':missing.append(rid)
                continue
            ec=effect['cells']
            for field,(label,neutral) in FEATURES.items():
                if field not in ec:continue
                value=ec[field]
                if abs(value-neutral)<0.000001:continue
                normalized=round(value/10 if self.d['game']=='ER' and field in NORMALIZE_TENTH else value,6)
                facts.append({'role':role,'rootId':root,'effectId':rid,'via':via,'field':field,'label':label,'comparisonScope':scope,
                              'rawValue':value,'normalizedValue':normalized,'normalizedByTen':self.d['game']=='ER' and field in NORMALIZE_TENTH,
                              'duration':ec.get('effectEndurance'),'interval':ec.get('motionInterval'),
                              'stateInfo':ec.get('stateInfo'),
                              'conditionHp':ec.get('conditionHp'),'conditionHpRate':ec.get('conditionHpRate')})
            for k in CHAINS:
                if ec.get(k,-1)>0:queue.append((role,ec[k],k,root,scope))
        return {'roots':[{'role':r,'id':n,'field':f} for r,n,f in roots],'facts':[f for f in facts if f['comparisonScope']=='selected'],
                'alternativeFacts':[f for f in facts if f['comparisonScope']=='alternative'],'missingDefinitions':sorted(set(missing)),
                'attachEffectId':attached,'attachDefinition':attach,
                'carrierEffects':carrier_info,'runtimeOnlyAttachmentIds':runtime_only,
                'selectedCarrierIds':[c['carrierId'] for c in primary],'carrierSelectionMethod':carrier_method,
                'carrierBoundary':'固定词条按每个生成载体／品质记录；只把单一确定结果的池纳入效果特征。随机词条不冒充固有能力。',
                'attachText':self.attach_text['zh'].get(attach['cells'].get('attachTextId')) if attach else None}

def field_diff(a,b,fields,category):
    return [{'category':category,'field':f,'label':label,'nr':b[f],'err':a[f],'evidence':'ACTUAL_PARAM_FIELD'}
            for f,label in fields.items() if f in a and f in b and abs(a[f]-b[f])>0.000001]

def compare(item,source,target,match,source_profile):
    if not match['row']:return None
    table=item['table'];a=source.rows[table][item['sourceId']]['cells'];b=match['row']['cells']
    result={'targetId':match['rowId'],'differences':[],'tags':[],
            'boundary':'已核对参数入口；未把相同 ID 当成相同动作或相同效果，未判定完整运行时等价。'}
    if table=='EquipParamWeapon':
        result['differences']+=field_diff(a,b,MOTION,'motion')
        result['differences']+=field_diff(a,b,NUMBERS,'numbers')
        result['differences']+=field_diff(a,b,{'equipModelId':'模型入口编号'},'model')
        for flag,label in (('enableSorcery','可作魔法触媒'),('enableMiracle','可作祷告触媒')):
            result['differences']+=field_diff(a,b,{flag:label},'casting')
        err_art=a.get('swordArtsParamId');nr_art=b.get('swordArtsParamId')
        ename=source.names['SwordArtsParam']['zh'].get(err_art) or source.names['SwordArtsParam']['en'].get(err_art)
        nname=target.names['SwordArtsParam']['zh'].get(nr_art) or target.names['SwordArtsParam']['en'].get(nr_art)
        result['arts']={'errId':err_art,'errName':ename,'nrId':nr_art,'nrName':nname,'nrPoolId':b.get('swordArtsTableId')}
        if ename and nname and norm(ename)!=norm(nname):
            result['differences'].append({'category':'skill','label':'默认战技','field':'swordArtsParamId',
                                          'nr':nname+' / '+str(nr_art),'err':ename+' / '+str(err_art),'evidence':'ACTUAL_PARAM_AND_FMG'})
        target_profile=target.effect_profile(match['row'])
        def signatures(profile):
            values=collections.defaultdict(set)
            for fact in profile['facts']:values[fact['field']].add(fact['normalizedValue'])
            return {k:sorted(v) for k,v in values.items()}
        av,bv=signatures(source_profile),signatures(target_profile)
        alternatives=signatures({'facts':target_profile['alternativeFacts']})
        for field in sorted(av.keys()|bv.keys()):
            if av.get(field)!=bv.get(field):
                # An unresolved unrelated branch must not erase facts already
                # decoded in this narrow feature scope. Absence needs a complete
                # observed chain on the side where the feature was not found.
                uncertain=bool((field not in av and source_profile['missingDefinitions']) or (field not in bv and (target_profile['missingDefinitions'] or target_profile['runtimeOnlyAttachmentIds'])))
                result['differences'].append({'category':'effect_variant' if field not in bv and field in alternatives else 'effect_review' if uncertain else 'extra_effect' if field not in bv else 'effect',
                    'field':field,'label':FEATURES[field][0]+'字段', 'nr':bv.get(field,[]),'err':av.get(field,[]),
                    'errEffectIds':sorted({f['effectId'] for f in source_profile['facts'] if f['field']==field}),
                    'nrEffectIds':sorted({f['effectId'] for f in target_profile['facts'] if f['field']==field}),
                    'nrOtherCarrierValues':alternatives.get(field,[]),
                    'evidence':'DECODED_DIRECT_AND_REFERENCED_SPEFFECT_FIELDS',
                    'boundary':'仅代表武器已查效果链内的参数特征差异；触发时机、受体、HKS 和随机附加词条未完整比较。'})
        result['nrEffects']=target_profile
        result['motionStatus']='配置存在差异；具体出招与动画资源待逐项核对' if any(d['category']=='motion' for d in result['differences']) else '已查动作入口同值；同号动作资源与 HKS 分支仍待核对'
    elif table=='Magic':
        for f,label in (('mp','FP 消耗（NR 量纲）'),('stamina','耐力消耗（NR 量纲）')):
            if f in a and f in b and abs(a[f]/10-b[f])>0.000001:
                result['differences'].append({'category':'numbers','field':f,'label':label,'nr':b[f],'err':a[f]/10,'errRaw':a[f],
                                              'evidence':'ACTUAL_PARAM_NORMALIZED_ERR_DIV10'})
        result['differences']+=field_diff(a,b,{'requirementIntellect':'智力需求','requirementFaith':'信仰需求','requirementLuck':'感应需求'},'numbers')
        result['boundary']='法术已比较入口存在性与所列消耗／需求；动作、Bullet 和效果闭包尚未全量比较。'
    else:result['boundary']='此类别本次核对名称与参数定义是否存在；具体动作和效果差异尚未展开。'
    result['tags']=sorted({d['category'] for d in result['differences']})
    return result

def historical_wiki_hints(out):
    path=out/'weapon-hints.json'
    if not path.is_file():return {}
    old=json.loads(path.read_text(encoding='utf-8-sig'));result={}
    for row in old.get('items',[]):
        text=(row.get('wikiChangeRaw','')+' '+row.get('wikiChange','')).casefold()
        tags=[]
        for tag,pattern in [('motion',r'moveset|animation|动作|招式'),('effect',r'heal|recover|restore|regenerat|buildup|passive|回血|回蓝|额外|异常'),('casting',r'catalyst|cast sorcer|cast incant|触媒'),('model',r'model|appearance|模型')]:
            if re.search(pattern,text):tags.append(tag)
        if tags:result[row['id']]={'tags':tags,'expectedEnglish':row.get('enName'),
                                  'snapshotGeneratedAt':old['meta'].get('generatedAt'),
                                  'versionBoundary':old['meta'].get('wikiVersionNote'),
                                  'path':path.as_posix()}
    return result

def enrich(items,out,current_package):
    datasets={role:json.loads((out/f'comparison-{role}.json').read_text(encoding='utf-8')) for role in ('err','native','current')}
    assert datasets['current']['packageId']==current_package['packageId'],'Comparison cache belongs to an older current package; refresh comparison first.'
    source=Index(datasets['err']);native=Index(datasets['native']);current=Index(datasets['current'])
    count=collections.Counter();wiki='https://err.fandom.com/wiki/Vanilla_Weapons_Changes';hints=historical_wiki_hints(out)
    for item in items:
        if item['sourceId'] not in source.rows.get(item['table'],{}):continue
        nm=native.match(item);cm=current.match(item)
        attach_replacement_target(current,item)
        sp=source.effect_profile(source.rows[item['table']][item['sourceId']]) if item['table']=='EquipParamWeapon' else None
        nd=compare(item,source,native,nm,sp);cd=compare(item,source,current,cm,sp)
        item['nrComparison']={'native':{k:v for k,v in nm.items() if k!='row'},'current':{k:v for k,v in cm.items() if k!='row'},
                              'vsNative':nd,'vsCurrent':cd,'errEffects':sp,
                              'existenceBoundary':'同类型的名称与实际参数定义吻合；不等于每条掉落入口已验证，也不代表 ERR 改动已移植。'}
        item['nativeLabel']='NR 原生已有' if nm['state']=='matched' else 'NR 有同名候选' if nm['exists'] else '原生同 ID 待核对' if nm['state']=='id_collision' else 'NR 原生未匹配'
        item['currentLabel']='当前包已有定义' if cm['state']=='matched' else '当前包有同名候选' if cm['exists'] else '当前包同 ID 待核对' if cm['state']=='id_collision' else '当前包未匹配'
        item['changeTags']=nd['tags'] if nd else []
        item['currentDifferenceTags']=cd['tags'] if cd else []
        if item['table']=='EquipParamWeapon':
            item['wikiReference']={'url':wiki,'baseline':'相对原版 Elden Ring，不是相对 Nightreign',
                                   'status':'当前全文获取受限；未把 Wiki 描述批量转成已验证差异。',
                                   'searchHint':item['english']}
            hint=hints.get(item['sourceId'])
            if hint and norm(hint['expectedEnglish'])==norm(item['english']):
                item['wikiReference']['historicalHint']=hint
        count[item['nativeLabel']]+=1
    return {'nativeCounts':dict(count),'byKind':{kind:dict(collections.Counter(i['nativeLabel'] for i in items if i['kind']==kind)) for kind in sorted({i['kind'] for i in items})},
            'weaponChangeCounts':dict(collections.Counter(tag for i in items if i['table']=='EquipParamWeapon' for tag in i['changeTags'])),
            'sourceFiles':{r:datasets[r]['sourceFiles'] for r in datasets},
            'readAt':{r:datasets[r]['readAt'] for r in datasets},
            'regulationVersions':{r:datasets[r]['regulationVersion'] for r in datasets},
            'wikiUrl':wiki,'wikiBaseline':'原版 ER → ERR；本目录的 NR 对照独立从实际文件计算。',
            'motionBoundary':'动作配置比较已完成；未将 TAE/HKX/HKS 全量语义比较伪装成完成。'}
