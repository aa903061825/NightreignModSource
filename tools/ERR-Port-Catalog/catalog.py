"""ERR content lookup. Source facts and port evidence are kept separate."""
import argparse
import collections
import datetime as dt
import hashlib
import html
import json
import re
import sys
from pathlib import Path
from compare import enrich

sys.stdout.reconfigure(encoding='utf-8')
ROOT = Path(__file__).resolve().parents[2]
HERE = Path(__file__).resolve().parent
OUT = ROOT / 'Catalogs/ERR'
STATUS = {'unknown':'未查到移植记录', 'accepted':'已有验收', 'partial':'部分已移植',
          'snapshot':'已有验收 · 组件待核对', 'working':'制作中', 'not_started':'确认未移植',
          'review':'记录待核对', 'deferred':'暂缓', 'excluded':'不考虑'}

def read(path):
    return json.loads(Path(path).read_text(encoding='utf-8-sig'))

def write(path, data):
    path = Path(path)
    temp = path.with_suffix(path.suffix + '.tmp')
    temp.write_text(json.dumps(data, ensure_ascii=False, indent=2), encoding='utf-8')
    temp.replace(path)

def rel(path):
    path = Path(path)
    try: return path.relative_to(ROOT).as_posix()
    except ValueError: return path.as_posix()

def norm(text):
    return re.sub(r'\s+', ' ', str(text or '')).strip().casefold()

def meaningful(text):
    return bool(text and not re.fullmatch(r'\s*(\[ERROR\]|ERROR|\[DUMMY\]|\[\]|-+|%null%)\s*', text, re.I))

def readable(text):
    text=re.sub(r'<img\b[^>]*>', '· ', text or '', flags=re.I)
    text=re.sub(r'<br\s*/?>', '\n', text, flags=re.I)
    return html.unescape(re.sub(r'</?[A-Za-z][^>]*>', '', text)).strip()

def text_map(source, lang, base):
    values = {}
    for key in [base, base+'_dlc01', base+'_dlc02']:
        for row in source['texts'][lang].get(key, {}).get('entries', []):
            if meaningful(row['text']): values[row['id']] = {'text':row['text'], 'member':key+'.fmg'}
    return values

def source_items(source):
    maps = {(lang, base):text_map(source, lang, base) for lang in ('zh','en')
            for base in ('WeaponName','WeaponCaption','WeaponInfo','WeaponEffect','GoodsName','GoodsInfo','GoodsCaption',
                         'ArtsName','ArtsCaption','AccessoryName','AccessoryInfo','ProtectorName','ProtectorInfo')}
    categories = {1:'短剑',3:'直剑',5:'大剑',7:'特大剑',9:'曲剑',11:'大曲剑',13:'刀',14:'双头剑',
                  15:'刺剑',16:'重刺剑',17:'斧',19:'大斧',21:'锤',23:'大锤',24:'连枷',25:'矛',28:'大矛',
                  29:'戟',31:'镰刀',35:'拳',37:'爪',41:'特大武器',43:'鞭',50:'轻弓',51:'弓',53:'大弓',
                  55:'弩',56:'弩炮',57:'手杖',61:'圣印记',65:'小盾',67:'中盾',69:'大盾',
                  81:'箭',83:'大箭',85:'弩箭',86:'弩炮箭',87:'火把',88:'格斗术',89:'调香瓶',90:'决斗盾',
                  91:'投掷剑',92:'逆手剑',93:'轻大剑',94:'大刀',95:'兽爪'}
    goods_categories = {0:'消耗品',1:'关键道具',2:'制作材料',3:'追忆',5:'魔法',7:'骨灰',8:'骨灰',
                        9:'灵药',10:'结晶露滴',11:'制作容器',12:'情报与配方',14:'强化与成长',15:'大卢恩',
                        16:'祷告',17:'魔法',18:'祷告'}
    result = []
    table_config = [('EquipParamWeapon','Weapon','武器'), ('Magic','Goods','法术'),
                    ('EquipParamGoods','Goods','道具'), ('SwordArtsParam','Arts','战技'),
                    ('EquipParamAccessory','Accessory','护符'), ('EquipParamProtector','Protector','防具')]
    goods_rows = {r['id']:r for r in source['tables']['EquipParamGoods']}
    magic_ids = {r['id'] for r in source['tables']['Magic']}
    weapon_variants = collections.defaultdict(list)
    for row in source['tables']['EquipParamWeapon']:
        weapon_variants[row['id']//10000*10000].append(row['id'])
    excluded = collections.Counter()
    for table, prefix, kind in table_config:
        for row in source['tables'][table]:
            rid, cells = row['id'], row['cells']
            zh = maps['zh',prefix+'Name'].get(rid, {})
            en = maps['en',prefix+'Name'].get(rid, {})
            name, english = zh.get('text',''), en.get('text','')
            if not name and not english:
                excluded[table+':无可读名称'] += 1; continue
            if table=='EquipParamWeapon' and rid%10000:
                excluded[table+':强化或质变行折叠'] += 1; continue
            if table=='EquipParamGoods' and rid in magic_ids:
                excluded[table+':与Magic合并展示'] += 1; continue
            if table=='EquipParamGoods' and cells.get('goodsType') in (7,8) and re.search(r'\s\+\d+$',english):
                excluded[table+':骨灰强化行折叠'] += 1; continue
            category = kind
            if table=='EquipParamWeapon': category=categories.get(cells.get('wepType'), '武器类别 '+str(cells.get('wepType')))
            if table=='Magic': category='祷告' if cells.get('ezStateBehaviorType')==1 else '魔法'
            if table=='EquipParamGoods': category=goods_categories.get(cells.get('goodsType'), '道具类别 '+str(cells.get('goodsType')))
            key=f'{table}:{rid}:{row["occurrence"]}'
            info = readable(maps.get(('zh',prefix+'Info'),{}).get(rid,{}).get('text',''))
            caption = readable(maps.get(('zh',prefix+'Caption'),{}).get(rid,{}).get('text',''))
            effect = readable(maps.get(('zh',prefix+'Effect'),{}).get(rid,{}).get('text',''))
            source_fmg = {'zh':zh.get('member'), 'en':en.get('member'), 'textId':rid}
            item = {'key':key, 'name':name or english, 'english':english, 'kind':kind,'category':category,
                    'table':table,'sourceId':rid,'occurrence':row['occurrence'],'sourceFile':source['sourceFiles'][0]['path'],
                    'sourceFmg':source_fmg,'summary':info or effect or caption.split('\n')[0],
                    'description':caption,'effectText':effect, 'sourceFields':cells,
                    'status':'unknown','statusLabel':STATUS['unknown'],'ports':[], 'integration':'未关联',
                    'internal':bool(re.search(r'(?i)\b(unused|dummy|debug|test)\b|未使用|测试|废弃',name+' '+english)),
                    'note':'此状态只表示尚未关联证据，不等于确认未移植。'}
            if table=='Magic' and rid in goods_rows:
                item['sourceGoodsId']=rid
                item['sourceGoodsFields']=goods_rows[rid]['cells']
            if table=='Magic' and goods_rows.get(rid,{}).get('cells',{}).get('goodsType') not in (5,16,17,18):
                item['internal']=True
            if table=='EquipParamWeapon':
                item['variantIds']=sorted(set(weapon_variants[rid]))
            result.append(item)
    return result, dict(excluded)

def current_context():
    config = read(Path(__file__).with_name('comparison-sources.json'))
    return {'currentVersion': config['packageId'], 'currentPackage': {'packageId': config['packageId']}}


def build():
    source=read(OUT/'source-content.json'); version=current_context()
    items,excluded=source_items(source); bykey={x['key']:x for x in items}
    links=read(OUT/'port-links.json') if (OUT/'port-links.json').exists() else {'bindings': []}
    comps=links.get('components', {})
    for cid,label in links.get('componentLabels',{}).items():
        if cid in comps:comps[cid]['label']=label
    warnings=[]
    for binding in links['bindings']:
        item=bykey.get(binding['sourceKey'])
        if not item: warnings.append('源项已不存在: '+binding['sourceKey']);continue
        if norm(binding.get('expectedEnglish'))!=norm(item['english']):
            warnings.append('源名称已变化，暂停关联: '+binding['sourceKey']);item['status']='review';continue
        comp=comps.get(binding['componentId'])
        if not comp: warnings.append('组件未找到: '+binding['componentId']);continue
        port={**comp,'scope':binding['scope'],'coverage':binding['coverage'],
              'targetRefs':binding.get('targetRefs',[]),'mappingEvidence':binding['evidence']}
        # Never promote missing files, raw Work, or partial patches into a full port.
        missing_evidence=[p for p in binding['evidence'] if not (ROOT/p).is_file()]
        if missing_evidence: port['mappingWarning']='关联证据缺失'; warnings.extend(missing_evidence)
        item['ports'].append(port)
    for item in items:
        ports=item['ports']
        if ports:
            full=[p for p in ports if p['coverage']=='full' and p['accepted'] and not p.get('mappingWarning')]
            partial=[p for p in ports if p['accepted'] and not p.get('mappingWarning')]
            snapshots=[p for p in ports if p.get('archivePath') and (ROOT/p['archivePath']/'package.json').is_file()]
            item['status']='accepted' if full else 'partial' if partial else 'snapshot' if snapshots else 'review'
            item['note']='按关联组件的验收范围记录；不等于已同步当前 ERR 的全部差异。'
            included=[p for p in ports if p.get('addedInVersion')]
            if included:
                item['integration']='已加入 '+','.join(sorted({p['addedInVersion'] for p in included}))
                if len(included)<len(ports):item['integration']='部分范围已加入'
            else:item['integration']='未加入当前包' if all(p['integration']=='未加入当前包' for p in ports) else '加入登记待核对'
            item['defaultExcluded']=all(p.get('reason') in ('USER_DECLINED','TEST_ONLY','SUPERSEDED') for p in ports)
        item['statusLabel']=STATUS[item['status']]
    # Explicit human decisions only. Acceptance remains manifest-derived.
    decisions=read(OUT/'decisions.json') if (OUT/'decisions.json').exists() else {}
    for key,decision in decisions.get('items',{}).items():
        if key not in bykey: warnings.append('人工决定的源项已不存在: '+key);continue
        item=bykey[key]; item['decision']=decision
        if decision['status'] in ('not_started','deferred','excluded') and item['status']=='unknown':
            item['status']=decision['status'];item['statusLabel']=STATUS[decision['status']];item['note']=decision['note']
    comparison_meta=enrich(items,OUT,version['currentPackage'])
    meta={'schemaVersion':1,'title':'ERR 移植目录','generatedAt':dt.datetime.now().astimezone().isoformat(),
          'sourceVersion':source['sourceVersion']['components']['eldenRingReforged'],
          'sourceProjectVersion':source['sourceVersion']['displayVersion'], 'sourceExtractedAt':source['extractedAt'],
          'sourceFiles':source['sourceFiles'],'sourceIdentity':hashlib.sha256(source['identityKey'].encode()).hexdigest(),
          'currentVersion':version['currentVersion'],'currentPackage':version['currentPackage'],
          'coverage':'当前 ERR 中具有可读名称的装备、战技、法术与道具；包含沿用的原版内容。武器强化／质变和骨灰强化行折叠；地图、敌人、动作与 DLL 系统尚不属于全量源清单。',
          'statusBoundary':'未查到移植记录 ≠ 确认未移植；已有验收 ≠ 已加入当前包；部分修复 ≠ 整项移植。',
          'portCoverage':'当前正式组件与 VERSION 登记的显式关联；尚未逐项关联的历史或活动任务显示为未查到记录，不从协调条目推断完成。',
          'comparison':comparison_meta,
          'counts':dict(collections.Counter(x['kind'] for x in items)),
          'statusCounts':dict(collections.Counter(x['statusLabel'] for x in items)),
          'excludedSourceRows':excluded,'warnings':sorted(set(warnings)), 'itemCount':len(items)}
    data={'meta':meta,'items':items,'components':list(comps.values()),'statusLabels':STATUS}
    write(OUT/'catalog.json',data)
    template=(HERE/'template.html').read_text(encoding='utf-8')
    comparison_ui=(HERE/'comparison-ui.js').read_text(encoding='utf-8')
    template=template.replace('</body>', '<script>'+comparison_ui+'</script></body>')
    packed=json.dumps(data,ensure_ascii=False,separators=(',',':')).replace('<','\\u003c').replace('\u2028','\\u2028').replace('\u2029','\\u2029')
    (OUT/'index.html').write_text(template.replace('__CATALOG_JSON__',packed),encoding='utf-8')
    print(json.dumps({'items':len(items),'counts':meta['counts'],'statuses':meta['statusCounts'],'nativeWeapons':comparison_meta['byKind']['武器'],'weaponChanges':comparison_meta['weaponChangeCounts'],'warnings':len(warnings),'output':str(OUT/'index.html')},ensure_ascii=False))
    return data

def main():
    parser=argparse.ArgumentParser(description='ERR live-content catalog and port-evidence lookup')
    parser.add_argument('--build',action='store_true');parser.add_argument('--query','-q',default='')
    parser.add_argument('--kind',default='');parser.add_argument('--status',default='');parser.add_argument('--limit',type=int,default=20)
    parser.add_argument('--nr',choices=['present','unmatched','review']);parser.add_argument('--change',default='')
    parser.add_argument('--compare-to',choices=['native','current'],default='native')
    parser.add_argument('--details',action='store_true',help='Include full source fields, effect chains and carrier records; default output is compact.')
    parser.add_argument('--set-decision');parser.add_argument('--decision',choices=['not_started','deferred','excluded'])
    parser.add_argument('--note')
    args=parser.parse_args()
    if args.set_decision:
        if not args.decision or not args.note:parser.error('--set-decision requires --decision and --note')
        data=read(OUT/'catalog.json')
        if args.set_decision not in {i['key'] for i in data['items']}:parser.error('Unknown source key')
        decisions=read(OUT/'decisions.json') if (OUT/'decisions.json').exists() else {}
        decisions['items'][args.set_decision]={'status':args.decision,'note':args.note,'at':dt.datetime.now().astimezone().isoformat()}
        write(OUT/'decisions.json',decisions);args.build=True
    data=build() if args.build else read(OUT/'catalog.json')
    if args.query or args.status or args.kind or args.nr or args.change:
        tokens=norm(args.query).split()
        matches=[i for i in data['items'] if all(t in norm(json.dumps(i,ensure_ascii=False)) for t in tokens)
                 and (not args.kind or args.kind in (i['kind'],i['category']))
                 and (not args.status or args.status in (i['status'],i['statusLabel']))]
        def comparison_match(i):
            comparison=i.get('nrComparison',{}); match=comparison.get(args.compare_to,{})
            delta=comparison.get('vsNative' if args.compare_to=='native' else 'vsCurrent') or {}
            if args.nr=='present' and match.get('state')!='matched':return False
            if args.nr=='unmatched' and match.get('state')!='unmatched':return False
            if args.nr=='review' and match.get('state') not in ('ambiguous','id_collision'):return False
            if args.change and args.change not in delta.get('tags',[]):return False
            return True
        matches=[i for i in matches if comparison_match(i)]
        selected=matches[:args.limit]
        if not args.details:
            selected=[{'key':i['key'],'name':i['name'],'english':i['english'],'category':i['category'],
                       'sourceId':i['sourceId'],'table':i['table'],'sourceFile':i['sourceFile'],
                       'status':i['statusLabel'],'integration':i['integration'],
                       'native':{k:v for k,v in i.get('nrComparison',{}).get('native',{}).items() if k in ('state','rowId','candidateIds')},
                       'current':{k:v for k,v in i.get('nrComparison',{}).get('current',{}).items() if k in ('state','rowId','candidateIds')},
                       'changeTags':i.get('changeTags',[]),'currentDifferenceTags':i.get('currentDifferenceTags',[]),
                       'ports':[{'componentId':p['componentId'],'scope':p['scope'],'targetRefs':p['targetRefs']} for p in i['ports']],
                       'detailsHint':'Add --details for full fields and effect/carrier IDs.'} for i in selected]
        print(json.dumps({'total':len(matches),'sourceVersion':data['meta']['sourceVersion'],'generatedAt':data['meta']['generatedAt'],
                          'items':selected},ensure_ascii=False,indent=2))

if __name__=='__main__':main()
