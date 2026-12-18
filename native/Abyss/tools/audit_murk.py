"""Read-only evidence for the deliberately unconnected phase-1 Murk multiplier."""
from pathlib import Path
import argparse,hashlib,json,re
import struct
from prepare_inputs import Param,TYPES

def load(p):return json.loads(p.read_text(encoding='utf-8-sig'))
def sha(p):return hashlib.sha256(p.read_bytes()).hexdigest()
def main():
 ap=argparse.ArgumentParser();ap.add_argument('--work',type=Path,required=True);a=ap.parse_args();w=a.work
 schemas=load(w/'schema-layout.json')['schemas'];tables={}
 for name in ('SessionRewardByModeRankParam','SessionRewardCommonParam','SpEffectParam','EquipParamGoods','ItemLotParam_enemy','ItemLotParam_map','ItemTableParam'):
  p=w/'raw-param'/(name+'.param');tables[name]=Param(p,schemas[name])
 rewards={}
 for name in ('SessionRewardByModeRankParam','SessionRewardCommonParam'):
  fields=[f for f,v in schemas[name]['fields'].items() if v['type']=='f32']
  table=tables[name]
  rewards[name]=dict(fields=[dict(name=f,**schemas[name]['fields'][f]) for f in fields],rows=[dict(id=row,values=table.record(row,fields)) for row in table.rows])
 source_rates=[dict(id=row,**tables['SpEffectParam'].record(row,['soulRate','haveSoulRate'])) for row in (877001,877002,877003,877004,877005,7000)]
 text=load(w/'currency-and-entry-text.json')
 identity=[dict(source=item['source'],sourceSha256=item['sha256'],**entry) for item in text['inputs'] for entry in item['matches'] if entry['member']=='AntiqueName.fmg' and entry['id']==10]
 if not any(x['text']=='暗痕' for x in identity) or not any(x['text']=='Murk' for x in identity):raise RuntimeError('Bilingual Murk identity evidence disappeared')
 goods=load(w/'goods-name-readback.json')
 goods_named_murk=[x for x in goods if re.search(r'暗痕|\bmurk\b',x['text'],re.I)]
 # Log numeric categories verbatim: an item ID alone is NOT a proof of its item class.
 # No conversion to a "Goods" or "Antique" category is invented here.
 lot_hits=[];depth_chain=[]
 for name in ('ItemLotParam_enemy','ItemLotParam_map'):
  p=tables[name];fields=schemas[name]['fields']
  for row in p.rows:
   for i in range(1,9):
    suffix=f'{i:02}';id_field='lotItemId'+suffix
    if id_field not in fields:continue
    item=int(p.value(row,id_field))
    if item!=10:continue
    related=[f for f in fields if f.endswith(suffix) and any(k in f for k in ('ItemId','Category','BasePoint','Num','Quantity'))]
    lot_hits.append(dict(table=name,row=row,slot=i,values=p.record(row,related),categoryProven=False))
  for reward_row in (5100,5200,5300,5400,5500):
   source=tables['SessionRewardByModeRankParam']
   for i in range(1,5):
    key=f'itemLotId_{i}';lot=int(source.value(reward_row,key))
    found=[row for row in p.rows if lot<=row<lot+10]
    entries=[]
    for row in found:
     related=[f for f in fields if re.match(r'lotItem(Id|Category|BasePoint|Num)',f)]
     entries.append(dict(id=row,values=p.record(row,related)))
    depth_chain.append(dict(rewardRow=reward_row,field=key,lotId=lot,table=name,entries=entries))
 table=tables['ItemTableParam'];fields=schemas['ItemTableParam']['fields']
 item_fields=['itemCategory','itemId','chanceWeight','quantity']
 table_hits=[];physical_entries=0
 for row,first_offset in table.rows.items():
  for occurrence,offset in enumerate(table.duplicates.get(row,[first_offset])):
   physical_entries+=1
   values={f:struct.unpack_from('<'+TYPES[fields[f]['type']][0],table.data,offset+fields[f]['offset'])[0] for f in item_fields}
   if int(values['itemId'])==10:table_hits.append(dict(row=row,occurrence=occurrence,dataOffset=offset,values=values,categoryProven=False))
 if physical_entries!=table.count:raise RuntimeError('Composite ItemTable directory entries were lost')
 inputs=[dict(path=str(w/'raw-param'/(name+'.param')),sha256=sha(w/'raw-param'/(name+'.param')),rows=len(table.rows)) for name,table in tables.items()]
 report=dict(status='BLOCKED_CURRENCY_CONSUMER_UNPROVEN',murkConnected=False,gameLaunched=False,networkUsed=False,
  inputIdentity=inputs,allTypedRewardFloatFields=rewards,depthSpEffectRates=source_rates,
  confirmedTextIdentity=identity,goodsNameEntriesChecked=len(goods),goodsNamedMurk=goods_named_murk,
  itemId10LotReferences=lot_hits,depthRewardLotChains=depth_chain,itemTableId10References=table_hits,
  conclusion='Murk is named by AntiqueName.fmg ID 10, not a matched GoodsName entry. Reward float names are unknown, depth correlations and numeric item IDs do not identify the settlement consumer or amount. Do not alter reward tables, soulRate, haveSoulRate or item quantities on that basis.')
 (w/'murk-source.json').write_text(json.dumps(report,ensure_ascii=False,indent=2),encoding='utf-8')
 lines=['# 暗痕倍率来源核查','', '**结论：暗痕倍率未接入。没有写入奖励表、灵魂倍率或物品数量。**','',
 '## 已确认的证据',
 '- 冻结有效中文文本与本地英文文本的 `AntiqueName.fmg:10` 分别是“暗痕”和“Murk”。5148 条 GoodsName 记录中没有匹配的暗痕物品名，不能把 ID 10 直接当作 EquipParamGoods。',
 '- 已按当前 NR XML 的真实类型读取 SessionRewardByModeRankParam、SessionRewardCommonParam 的全部 f32 字段和全部行；完整值、偏移、输入 SHA-256 见 murk-source.json。',
 '- 深夜 5100→5500 行的九个未命名 f32 同步递增，不能仅凭随深度增长认定哪个字段控制暗痕；SessionRewardCommonParam 也没有可确认的暗痕消费者字段名。',
 '- SpEffect 877001…877005 及锚点 7000 的 soulRate/haveSoulRate 已逐行回读。它们不足以证明暗痕结算链，不能用战斗卢恩倍率替代暗痕倍率。',
 '- 已记录两套 ItemLot 的 ID 10 引用、五个深度奖励行的 itemLotId1…4 及邻接子行，以及 ItemTable 中的 ID 10 线索；原始类别数值保留，未擅自解释为暗痕类别。',
 '', '## 卡点',
 '尚缺“已识别的暗痕结算消费者 → PARAM/物品数量字段 → 奖励页实际金额”的闭合证据。Antique 文本身份只证明名称，不证明奖励算法。这里按 PROMPT 第 9 条停止；界面继续展示设计倍率并明确提示未接入，独立深渊积分照常保留。',
 '', '## 续接入口',
 '`tools/audit_murk.py --work <phase1>`。优先核对 AntiqueName:10、CL_MenuText:138255（暗痕获得量）对应的本地结算调用；输入未变时复用现有回读，不再重复遍历。',
 '', '本报告是离线研究记录，不是实机测试记录，也不是交付回执。']
 (w/'murk-source.md').write_text('\n'.join(lines)+'\n',encoding='utf-8')
 print(json.dumps(dict(status=report['status'],murkConnected=False,rewardFloatFields={k:len(v['fields']) for k,v in rewards.items()},goodsNames=len(goods),lotId10References=len(lot_hits),itemTableId10References=len(table_hits),depthChains=len(depth_chain)),ensure_ascii=False))
if __name__=='__main__':main()
