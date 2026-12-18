"""Prove playback-graph equality using typed links and exact media bytes."""
import copy
import hashlib


def compare_events(current_index,source_index,current_media,source_media,current_id,source_id):
    mapping={};reverse={};visited=set();media_pairs=[]
    class Different(ValueError):pass
    def require(ok,reason):
        if not ok:raise Different(reason)
    def first_difference(a,b,path=''):
        if isinstance(a,dict) and isinstance(b,dict):
            if set(a)!=set(b):return path+'/keys'
            for key in a:
                if a[key]!=b[key]:return first_difference(a[key],b[key],path+'/'+key)
        if isinstance(a,list) and isinstance(b,list):
            if len(a)!=len(b):return path+'/length'
            for i,(x,y) in enumerate(zip(a,b)):
                if x!=y:return first_difference(x,y,path+'/'+str(i))
        return path+': '+str(a)[:100]+' != '+str(b)[:100]
    def pair(left,right,parent_only=False):
        require((left in current_index)==(right in source_index),'Missing graph node')
        if left not in current_index:
            require(left==right==0,'Unresolved external node');return
        require(mapping.get(left,right)==right and reverse.get(right,left)==left,'Different graph sharing topology')
        mapping[left]=right;reverse[right]=left
        key=(left,right,parent_only)
        if key in visited:return
        visited.add(key)
        a=copy.deepcopy(current_index[left]);b=copy.deepcopy(source_index[right]);a.pop('id');b.pop('id')
        ka,ba=next(iter(a['body'].items()));kb,bb=next(iter(b['body'].items()))
        require(ka==kb,'Different node types')
        require(ka in ('Event','Action','Sound','RandomSequenceContainer','LayerContainer','ActorMixer'),'Unsupported graph node type: '+ka)
        if ka=='Event':
            require(len(ba['actions'])==len(bb['actions']),'Different event action counts')
            for x,y in zip(ba['actions'],bb['actions']):pair(x,y)
            bb['actions']=ba['actions']
        elif ka=='Action':
            require(ba['is_bus']==bb['is_bus']==0,'Bus action needs separate equivalence')
            require(set(ba['params']) in ({'Play'},{'StopE'},{'StopEO'}),'Unsupported action semantics')
            require(set(bb['params'])==set(ba['params']),'Different action semantics')
            pair(ba['external_id'],bb['external_id']);bb['external_id']=ba['external_id']
        else:
            na,nb=ba['node_base_params'],bb['node_base_params']
            pair(na['direct_parent_id'],nb['direct_parent_id'],True);nb['direct_parent_id']=na['direct_parent_id']
            if parent_only:
                ba.pop('children',None);bb.pop('children',None);a.pop('size',None);b.pop('size',None)
                # Ancestors contribute inherited properties. Their playlists
                # route other Play entrypoints and are checked when traversed
                # as playable nodes, not while following the parent chain.
                ba.pop('playlist',None);bb.pop('playlist',None)
            elif ka!='Sound':
                ca,cb=ba['children']['items'],bb['children']['items']
                require(len(ca)==len(cb),'Different playback child counts')
                for x,y in zip(ca,cb):pair(x,y)
                bb['children']['items']=ca
                if ka=='RandomSequenceContainer':
                    pa,pb=ba['playlist']['items'],bb['playlist']['items']
                    require(len(pa)==len(pb),'Different playlist lengths')
                    for x,y in zip(pa,pb):
                        require(mapping.get(x['play_id'])==y['play_id'],'Different playlist references')
                        y['play_id']=x['play_id']
                if ka=='LayerContainer':require(not ba['layers'] and not bb['layers'],'Layer associations need explicit support')
            if ka=='Sound':
                ma=ba['bank_source_data']['media_information'];mb=bb['bank_source_data']['media_information'];x,y=ma['source_id'],mb['source_id']
                require(x in current_media and y in source_media,'Missing exact media bytes')
                require(current_media[x]==source_media[y],'Different media bytes')
                media_pairs.append((x,y));mb['source_id']=x
        require(a==b,'Different non-reference semantics at '+str(left)+'/'+str(right)+' '+ka+' '+first_difference(a,b))
    try:pair(current_id,source_id)
    except Different as error:return {'equal':False,'reason':str(error),'comparedNodes':len(mapping)}
    return {'equal':True,'resolution':'EXACT_TYPED_PLAYBACK_GRAPH_AND_MEDIA_EQUIVALENCE','nodeMap':mapping,'mediaPairs':sorted(set(media_pairs))}
