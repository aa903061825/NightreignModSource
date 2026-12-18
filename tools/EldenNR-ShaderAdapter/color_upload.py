"""Optional source Unity color upload semantics, separate from raw material data."""
import math
POLICY='unity-linear-source-v1'

def linear(x):
    if not math.isfinite(x):raise ValueError('Non-finite source color')
    return x/12.92 if x<=.04045 else ((x+.055)/1.055)**2.4

def upload(profile,field,values,buffer,policy=None):
    if policy is None:return values,None
    if policy!=POLICY:raise ValueError('Unknown source color upload policy')
    runtime=profile.get('runtimeParameters',{}).get(field)
    definition=next((x for x in profile['textureProperties'] if x['m_Name']==field),None)
    flags=definition.get('m_Flags',0) if definition else None
    kind=definition.get('m_Type') if definition else None
    if definition and (isinstance(flags,bool) or not isinstance(flags,int)):
        raise ValueError('Original numeric Shader property flags required')
    color=(runtime and runtime['kind']=='m_Colors') or field in profile.get('runtimeEffectiveProperties',profile['savedProperties'])['m_Colors']
    if runtime and runtime['kind']=='m_Colors':
        if runtime.get('isBlock') not in [0,1]:raise ValueError('Unreviewed source color setter')
        if runtime['isBlock']==1:convert=True;route='MaterialPropertyBlock.SetColor/Linear'
        else:
            if definition is None:raise ValueError('Material.SetColor requires original Shader property definition')
            convert=(kind==0 and not flags&16) or bool(flags&32)
            route='Material.SetColor/Linear/Shader-flags'
    elif buffer=='UnityPerMaterial' and definition is not None:
        convert=(kind==0 and not flags&16) or bool(flags&32)
        route='Material serialized property/Linear/Shader-flags'
    else:return values,None
    if not color and not (flags is not None and flags&32):return values,None
    gpu=[linear(x) if i<3 and convert else x for i,x in enumerate(values)]
    return gpu,dict(policy=POLICY,route=route,propertyType=kind,propertyFlags=flags,rawValue=values,
        linearConversionApplied=convert,alphaPreserved=True,sourceSerializedAndRuntimeValuesUnchanged=True)
