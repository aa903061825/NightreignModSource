"""Opt-in animation coverage for exact per-hand constant CMSG consumers.

The default category-based gate remains unchanged. This profile binds actual
candidate inputs, re-evaluates its HKS producer, checks the recipe's complete
named postimage and compares unchanged source/NR transcode values. It cannot
turn file presence or a caller-provided selector result into route evidence.
"""
from pathlib import Path
from collections import defaultdict
import importlib.util, re, sys
import port_gates as g


class BoundRoutes:
    def __init__(self, pk, profile_path, cand, roots, src, nodes, work):
        p=g.read(profile_path)
        if p.get('schema')!='EldenNR.ConstantWeaponRoutes.v1':raise ValueError('Unknown constant route profile')
        self.p=p;self.nodes=nodes;self.roots=roots;self.work=Path(work);self.pk=pk
        inputs={'regulation':Path(cand.path),'sourceRegulation':Path(src.path),
                'hks':g.effective_file(roots,'action/script/c0000.hks'),
                'behavior':g.effective_file(roots,'chr/c0000.behbnd.dcx')}
        for key,path in inputs.items():
            if path is None or g.digest(path)!=p['inputs'][key]:raise ValueError('Constant route input differs: '+key)
        r=p['recipe'];recipe_path=Path(r['path'])
        if g.digest(recipe_path)!=r['sha256']:raise ValueError('Constant route recipe changed')
        self.recipe=g.read(recipe_path)
        if any(s['kind']!='constant' for s in self.recipe['steps']):raise ValueError('Only exact constant route stages are supported')
        # graph_inventory has already extracted this exact graph member.
        graph=Path(work)/g.digest(inputs['behavior'])/'7000500_c0000.hkx'
        if not graph.is_file():raise ValueError('Exact graph inventory input is absent')
        selection=self.work/'constant-route-selection.json';post=self.work/'constant-route-postimage.json'
        g.save(selection,self.recipe['selection'])
        tool=g.PROJECT/'tools/HavokGraphMergeTool/bin/Release/net8.0/HavokGraphMergeTool.exe'
        g.run([tool,'inspect-route-contract',g.NRREG,graph,selection,post])
        if g.read(post)!=self.recipe['after']:raise ValueError('Actual constant route postimage differs')
        producer=p['producer'];text=inputs['hks'].read_text('utf-8-sig').replace('\r\n','\n')
        sys.path.insert(0,str(g.PROJECT/'tools/HksSemanticAdapter'))
        import SourceFunctionPatch as sf
        _,decls=sf.parse(text)
        for u in producer['units']:
            source=u['source'].replace('\r\n','\n')
            if u['kind']=='function':
                found=[d for d in decls if d['name']==u['name'] and d['parentFunctionId'] is None]
                if len(found)!=1 or text[found[0]['start']:found[0]['end']]!=source:raise ValueError('HKS producer function differs: '+u['name'])
            elif u['kind']=='local':
                if not source.startswith('local '+u['name']+' = ') or text.count(source)!=1:raise ValueError('HKS producer literal differs: '+u['name'])
            else:raise ValueError('Unsupported producer unit')
        self.producer=producer
        self.proofs={};self.cache={}
        spec=importlib.util.spec_from_file_location('constant_route_havok_values',g.PROJECT/'tools/HavokAnimationMirror/Bake-AnimationMirror.py')
        self.semantic=importlib.util.module_from_spec(spec);spec.loader.exec_module(self.semantic)
        for x in p['transcodes']:
            key=(tuple(x['source']),tuple(x['target']))
            if key in self.proofs:raise ValueError('Duplicate transcode identity')
            self.proofs[key]=x

    def weapon(self, wid, cells):
        entry=next((x for x in self.p['weapons'] if x['id']==wid),None)
        if entry is None:raise ValueError('Weapon missing from constant route profile: '+str(wid))
        if cells['spAtkcategory']!=entry['special'] or cells['wepType']!=entry['wepType']:raise ValueError('Weapon route PARAM differs')
        from lupa.lua51 import LuaRuntime
        lua=LuaRuntime();lua.execute('os=nil;io=nil;package=nil;debug=nil;dofile=nil;loadfile=nil;require=nil')
        values=self.producer['constants'];lua.execute('\n'.join(f'{n}={int(v)}' for n,v in values.items()))
        lua.execute('''TRUE=1;FALSE=0;GetEquipWeaponSpecialCategoryNumber="special";GetEquipWeaponCategory="category";
equip={};vars={};c_Style=HAND_RIGHT;c_SwordArtsHand=HAND_RIGHT;c_SwordArtsID=0;
function env(k,v) return equip[v][k] end
function SetVariable(k,v) vars[k]=v end
function weapon(h,s,c) equip[h]={special=s,category=c} end''')
        lua.execute('\n'.join(u['source'] for u in self.producer['units']));v=lua.globals()
        selected=[];logical=defaultdict(set)
        route_variables=self.producer.get('routeVariables',{'right':'NRAXRightRoute','left':'NRAXLeftRoute','both':'NRAXBothRoute'})
        refresh_function=self.producer.get('refreshFunction','NRAXRefreshRoutes')
        if (set(route_variables)!={'right','left','both'} or len(set(route_variables.values()))!=3
                or any(not re.fullmatch(r'[A-Za-z_][A-Za-z0-9_]*',n) for n in [refresh_function,*route_variables.values()])
                or not any(u['kind']=='function' and u['name']==refresh_function for u in self.producer['units'])):
            raise ValueError('Invalid declared per-hand route producer')
        for hand,style,variable in [(values['HAND_RIGHT'],values['HAND_RIGHT'],route_variables['right']),
                                    (values['HAND_LEFT'],values['HAND_LEFT'],route_variables['left']),
                                    (values['HAND_RIGHT'],values['HAND_RIGHT_BOTH'],route_variables['both'])]:
            v.weapon(values['HAND_RIGHT'],-1,-1);v.weapon(values['HAND_LEFT'],-1,-1)
            v.weapon(hand,entry['special'],entry['runtimeCategory']);v.c_Style=style;v[refresh_function]()
            selector=v.vars[variable]
            if not isinstance(selector,(int,float)) or selector<=0:raise ValueError('Actual HKS producer does not select weapon route')
            policies=[s['policy'] for s in self.recipe['steps'] if s['policy']['VariableName']==variable]
            if len(policies)!=1:raise ValueError('Route variable policy missing or ambiguous')
            policy=policies[0]
            count=0
            for node in policy['Nodes']:
                route=next((r for r in node['Routes'] if r['Selector']==selector),None)
                if route is None:continue
                name=node['Name']+policy['NameSuffix']+'_ExactRoute_'+str(int(selector))
                actual=[n for n in self.nodes if n['Name']==name]
                if len(actual)!=1:raise ValueError('Actual selected CMSG missing or ambiguous: '+name)
                match=re.fullmatch(r'a(\d{3})_(\d{6})',route['LogicalAnimation'])
                if not match:raise ValueError('Selected animation has invalid native encoding')
                pair=tuple(map(int,match.groups()))
                if actual[0]['m_animId']!=pair[0]*1000000+pair[1]:raise ValueError('Actual selected logical stage differs')
                selected+=actual;logical[pair[1]].add(pair);count+=1
            if not count:raise ValueError('Selected hand has no actual consumers')
        return selected,dict(logical)

    def equivalent(self, source, target):
        key=(source,target)
        if key in self.cache:return self.cache[key]
        x=self.proofs.get(key)
        if x is None:self.cache[key]=False;return False
        # XML is existing decode evidence for unchanged conversion inputs;
        # every binary and XML preimage is locked again before reuse.
        for label in ['sourceBinary','targetBinary','sourceXml','targetXml']:
            ref=x[label]
            if g.digest(ref['path'])!=ref['sha256']:raise ValueError('Transcode evidence changed: '+label)
        members=g.memberlist(x['sourceBinder']['path'],self.work)
        if g.digest(x['sourceBinder']['path'])!=x['sourceBinder']['sha256'] or members.get(g.clip_name(source)+'.hkx',{}).get('Sha256','').lower()!=x['sourceBinary']['sha256'].lower():
            raise ValueError('Actual source physical member differs')
        banks={}
        for root in reversed(self.roots):
            banks.update({p.name:p for p in (Path(root)/'chr').glob('c0000*.anibnd.dcx')})
        found=[m[g.clip_name(target)+'.hkx'] for bank in banks.values() for m in [g.memberlist(bank,self.work)] if g.clip_name(target)+'.hkx' in m]
        if len(found)!=1 or found[0]['Sha256'].lower()!=x['targetBinary']['sha256'].lower():raise ValueError('Actual target physical member differs')
        same=self.semantic.semantic(Path(x['sourceXml']['path']))==self.semantic.semantic(Path(x['targetXml']['path']))
        self.cache[key]=same;return same
