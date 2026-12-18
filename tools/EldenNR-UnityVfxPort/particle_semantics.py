"""Deterministic source-field particle IR for a fixed Unity effect-root demonstration.

This exports source timing, transforms, Hermite/weighted curves, gradients and
all enabled modules. It explicitly labels the unavailable Unity random/noise
implementation and the authored numerical dynamics policy. It does not claim
native Unity CPU or NR rendered equivalence. All time fields are seconds.
"""
from __future__ import annotations
import argparse
import bisect
import collections
import hashlib
import json
import math
from pathlib import Path


def read(path): return json.loads(Path(path).read_text(encoding="utf-8-sig"))
def sha(path): return hashlib.sha256(Path(path).read_bytes()).hexdigest()
def write(path, value):
    Path(path).parent.mkdir(parents=True, exist_ok=True)
    Path(path).write_text(json.dumps(value, ensure_ascii=False, indent=2, allow_nan=False), encoding="utf-8")
def uniform(seed, tag):
    return int.from_bytes(hashlib.sha256(f"{seed}|{tag}".encode()).digest()[:8], "little") / 18446744073709551616
def clamp(v, lo=0., hi=1.): return max(lo, min(hi, v))
def lerp(a,b,t): return a+(b-a)*t
def vec(v): return [v[a] for a in "xyz"]
def add(a,b): return [a[i]+b[i] for i in range(3)]
def sub(a,b): return [a[i]-b[i] for i in range(3)]
def mul(a,b): return [a[i]*(b[i] if isinstance(b,(list,tuple)) else b) for i in range(3)]
def dot(a,b): return sum(x*y for x,y in zip(a,b))
def length(a): return math.sqrt(dot(a,a))
def norm(a): return mul(a,1/length(a)) if length(a)>1e-12 else [0.,0.,1.]
def cross(a,b): return [a[1]*b[2]-a[2]*b[1],a[2]*b[0]-a[0]*b[2],a[0]*b[1]-a[1]*b[0]]
def qm(a,b):
    x,y,z,w=a;X,Y,Z,W=b
    return [w*X+x*W+y*Z-z*Y,w*Y-x*Z+y*W+z*X,w*Z+x*Y-y*X+z*W,w*W-x*X-y*Y-z*Z]
def qnorm(q):
    n=math.sqrt(sum(v*v for v in q));return [v/n for v in q]
def qr(q,v):
    q=qnorm(q);return add(v,mul(cross(q[:3],add(cross(q[:3],v),mul(v,q[3]))),2))
def qe(e):
    # Unity Quaternion.Euler applies local Z, then X, then Y.
    x,y,z=[v/2 for v in e]
    return qm(qm([0,math.sin(y),0,math.cos(y)],[math.sin(x),0,0,math.cos(x)]),[0,0,math.sin(z),math.cos(z)])
def qi(q): return [-q[0],-q[1],-q[2],q[3]]
def frame(chain):
    p=[0.,0.,0.];q=[0.,0.,0.,1.];s=[1.,1.,1.]
    for f in chain:
        p=add(p,qr(q,mul(vec(f["m_LocalPosition"]),s)))
        q=qnorm(qm(q,[f["m_LocalRotation"][a] for a in "xyzw"]))
        s=mul(s,vec(f["m_LocalScale"]))
    return p,q,s


def animation_curve(c,t):
    keys=c.get("m_Curve",[])
    if not keys: return 0.
    if t<=keys[0]["time"]:return keys[0]["value"]
    if t>=keys[-1]["time"]:return keys[-1]["value"]
    j=bisect.bisect_right([k["time"] for k in keys],t)-1;a,b=keys[j:j+2]
    dt=b["time"]-a["time"]
    if dt<=0:return b["value"]
    m0=float(a["outSlope"]);m1=float(b["inSlope"])
    if not math.isfinite(m0) or not math.isfinite(m1):return a["value"]
    u=(t-a["time"])/dt
    if a.get("weightedMode",0)&2 or b.get("weightedMode",0)&1:
        w0=a.get("outWeight",1/3) if a.get("weightedMode",0)&2 else 1/3
        w1=b.get("inWeight",1/3) if b.get("weightedMode",0)&1 else 1/3
        w0=clamp(w0);w1=clamp(w1)
        def bez(p0,p1,p2,p3,k):return (1-k)**3*p0+3*(1-k)**2*k*p1+3*(1-k)*k*k*p2+k**3*p3
        lo,hi=0.,1.
        for _ in range(42):
            k=(lo+hi)/2
            if bez(0,w0,1-w1,1,k)<u:lo=k
            else:hi=k
        u=(lo+hi)/2
        return bez(a["value"],a["value"]+m0*w0*dt,b["value"]-m1*w1*dt,b["value"],u)
    return (2*u**3-3*u*u+1)*a["value"]+(u**3-2*u*u+u)*dt*m0+(-2*u**3+3*u*u)*b["value"]+(u**3-u*u)*dt*m1


def curve(c,t,u):
    if not c:return 0.
    mode=c["minMaxState"]
    if mode==0:return c["scalar"]
    if mode==1:return c["scalar"]*animation_curve(c["maxCurve"],t)
    if mode==2:return c["scalar"]*lerp(animation_curve(c["minCurve"],t),animation_curve(c["maxCurve"],t),u)
    if mode==3:return lerp(c["minScalar"],c["scalar"],u)
    raise ValueError("Unknown source MinMaxCurve mode")


def gradient(g,t):
    def channel(kind,count,channels):
        pairs=sorted((g[f"{kind}time{i}"]/65535,[g[f"key{i}"][k] for k in channels]) for i in range(count))
        if not pairs:return [1.]*len(channels)
        if t<=pairs[0][0]:return pairs[0][1]
        if t>=pairs[-1][0]:return pairs[-1][1]
        j=bisect.bisect_right([p[0] for p in pairs],t)-1
        a,b=pairs[j:j+2]
        if g.get("m_Mode",0)==1:return a[1]
        factor=(t-a[0])/(b[0]-a[0]) if b[0]>a[0] else 1
        return [lerp(x,y,factor) for x,y in zip(a[1],b[1])]
    return channel("c",g["m_NumColorKeys"],"rgb")+channel("a",g["m_NumAlphaKeys"],"a")


def color(g,t,u):
    mode=g["minMaxState"]
    if mode==0:return [g["maxColor"][k] for k in "rgba"]
    if mode==1:return gradient(g["maxGradient"],t)
    if mode==2:return [lerp(g["minColor"][k],g["maxColor"][k],u) for k in "rgba"]
    if mode==3:return [lerp(a,b,u) for a,b in zip(gradient(g["minGradient"],t),gradient(g["maxGradient"],t))]
    if mode==4:return gradient(g["maxGradient"],u)
    raise ValueError("Unknown source MinMaxGradient mode")


def shape(f,emitter_time,seed,index,total):
    if not f["enabled"]:return [0.,0.,0.],[0.,0.,1.]
    typ=f["type"];u=uniform(seed,"shape-radius");a=uniform(seed,"shape-angle");b=uniform(seed,"shape-depth")
    radius=f["radius"]["value"];thick=f["radiusThickness"];inner=max(0,1-thick)*radius
    arc=math.radians(f["arc"]["value"]);mode=f["arc"]["mode"]
    if mode==3:theta=arc*index/max(1,total)
    elif mode==0:theta=arc*a
    else:
        phase=emitter_time*curve(f["arc"]["speed"],0,a)
        theta=arc*(phase%1 if mode==1 else 1-abs((phase%2)-1))
    r=math.sqrt(lerp(inner*inner,radius*radius,u))
    if typ==10:pos=[r*math.cos(theta),r*math.sin(theta),0.];direction=norm(pos)
    elif typ in (4,8):
        z=f["length"]*b if typ==8 else 0.;slope=math.tan(math.radians(f["angle"]))
        rad=r+z*slope;pos=[rad*math.cos(theta),rad*math.sin(theta),z]
        direction=norm([slope*math.cos(theta),slope*math.sin(theta),1])
    elif typ==0:
        zz=2*b-1;phi=2*math.pi*a;d=[math.sqrt(max(0,1-zz*zz))*math.cos(phi),math.sqrt(max(0,1-zz*zz))*math.sin(phi),zz]
        pos=mul(d,(lerp(inner**3,radius**3,u))**(1/3));direction=d
    elif typ==5:pos=[uniform(seed,"box"+str(k))-.5 for k in range(3)];direction=[0,0,1]
    else:raise ValueError("Unsupported enabled shape enum: "+str(typ))
    if f["randomDirectionAmount"]:
        rd=norm([uniform(seed,"randomDir"+str(k))*2-1 for k in range(3)])
        direction=norm([lerp(v,w,f["randomDirectionAmount"]) for v,w in zip(direction,rd)])
    if f["sphericalDirectionAmount"]:direction=norm([lerp(v,w,f["sphericalDirectionAmount"]) for v,w in zip(direction,norm(pos))])
    pos=add(pos,[f["randomPositionAmount"]*(uniform(seed,"randomPos"+str(k))*2-1) for k in range(3)])
    rot=qe([math.radians(v) for v in vec(f["m_Rotation"])])
    return add(qr(rot,mul(pos,vec(f["m_Scale"]))),vec(f["m_Position"])),qr(rot,direction)


def value_noise(p,seed):
    base=[math.floor(v) for v in p];frac=[v-b for v,b in zip(p,base)];fade=[f*f*f*(f*(f*6-15)+10) for f in frac]
    total=0.
    for x in (0,1):
        for y in (0,1):
            for z in (0,1):
                weight=(fade[0] if x else 1-fade[0])*(fade[1] if y else 1-fade[1])*(fade[2] if z else 1-fade[2])
                total+=(2*uniform(seed,f"noise:{base[0]+x},{base[1]+y},{base[2]+z}")-1)*weight
    return total


def noise(f,position,age_sim,life,u,seed):
    if not f["enabled"]:return [0.,0.,0.],0.,0.
    age=clamp(age_sim/life);frequency=f["frequency"];scroll=curve(f["scrollSpeed"],age,u)*age_sim
    amounts=[]
    for axis in range(3):
        strength=curve(f[["strength","strengthY","strengthZ"][axis] if f["separateAxes"] else "strength"],age,u)
        n=0.;amplitude=1.;freq=frequency
        for octave in range(f["octaves"]):
            pp=add(mul(position,freq),[scroll,scroll,scroll]);n+=value_noise(pp,str(seed)+":"+str(axis)+":"+str(octave))*amplitude
            amplitude*=f["octaveMultiplier"];freq*=f["octaveScale"]
        if f["remapEnabled"]:n=2*curve(f[["remap","remapY","remapZ"][axis] if f["separateAxes"] else "remap"],(n+1)/2,u)-1
        amounts.append(n*strength/(max(frequency,1e-12) if f["damping"] else 1))
    return mul(amounts,curve(f["positionAmount"],age,u)),sum(amounts)/3*curve(f["rotationAmount"],age,u),sum(amounts)/3*curve(f["sizeAmount"],age,u)


SUPPORTED={"InitialModule","ShapeModule","EmissionModule","SizeModule","RotationModule","ColorModule","UVModule",
           "VelocityModule","InheritVelocityModule","ClampVelocityModule","NoiseModule","LightsModule","SubModule","CustomDataModule"}


class Scene:
    def __init__(self,recipe,inventory,profile=None):
        self.recipe=recipe;self.source=inventory;self.ps={p["id"]:p for p in inventory["particles"]}
        self.particles=[];self.instances=[];self.dropped=[];self.edges=[]
        self.control=inventory["control"];self.sample_hz=recipe.get("sampleHz",30);self.dt=1/recipe.get("integrationHz",240)
        self.gravity=recipe.get("gravityWorld",[0,-9.81,0]);self.root_speed=recipe.get("rootInputSpeed",1.)
        self.speed_map={str(q["m_PathID"]):self.control["particleSystemSimulationSpeeds"][i]*self.root_speed for i,q in enumerate(self.control["particleSystemArr"])}
        self.frames={p["id"]:frame(p["transformChain"]) for p in inventory["particles"]}
        self.light_fields={}
        if profile:
            root=Path(inventory["sourceRoot"])
            for obj in profile["components"]:
                if obj["type"]=="Light":self.light_fields[obj["id"]]=read(root/obj["original_fields_file"])
        for p in inventory["particles"]:
            unknown={k for k,v in p["settings"].items() if isinstance(v,dict) and v.get("enabled")}-SUPPORTED
            if unknown:raise ValueError("Enabled module has no implementation: "+str(unknown))
            if p["settings"]["looping"]:raise ValueError("Looping emitter needs an explicit finite demo policy")
            submodule=p["settings"]["SubModule"]
            if submodule["enabled"]:
                for entry in submodule["subEmitters"]:
                    if entry["type"]!=0:raise ValueError("This source demo implements actual Birth edges only")
                    self.edges.append(dict(parent=p["id"],child=str(entry["emitter"]["m_PathID"]),source=entry))

    def emitter_position(self,instance,t):
        if instance["parentParticle"] is None:return self.frames[instance["sourceId"]][0]
        parent=instance["parentParticle"];psp=self.frames[parent["emitterId"]][0];child=self.frames[instance["sourceId"]][0]
        return add(self.sample_at(parent,t)["position"],sub(child,psp))

    def emitter_velocity(self,instance,t):
        if instance["parentParticle"] is None:return [0.,0.,0.]
        return self.sample_at(instance["parentParticle"],t)["velocity"]

    @staticmethod
    def sample_at(p,t):
        samples=p["_integration"]
        if t<=samples[0]["time"]:return samples[0]
        if t>=samples[-1]["time"]:return {**samples[-1],"velocity":[0.,0.,0.]}
        times=p["_times"];j=bisect.bisect_right(times,t)-1;a,b=samples[j:j+2];u=(t-a["time"])/(b["time"]-a["time"])
        return dict(time=t,position=[lerp(x,y,u) for x,y in zip(a["position"],b["position"])],velocity=[lerp(x,y,u) for x,y in zip(a["velocity"],b["velocity"])],rotation=[lerp(x,y,u) for x,y in zip(a["rotation"],b["rotation"])])

    def velocity(self,f,rel,base,age,life,u,quaternion,inherit_current):
        a=clamp(age/life);v=base[:];m=f["VelocityModule"]
        if m["enabled"]:
            linear=[curve(m[k],a,u) for k in "xyz"]
            omega=[curve(m["orbital"+k],a,u) for k in "XYZ"]
            center=[curve(m["orbitalOffset"+k],a,u) for k in "XYZ"]
            if not m["inWorldSpace"]:linear=qr(quaternion,linear);omega=qr(quaternion,omega);center=qr(quaternion,center)
            v=add(v,add(linear,add(cross(omega,sub(rel,center)),mul(norm(sub(rel,center)),curve(m["radial"],a,u)))))
            v=mul(v,curve(m["speedModifier"],a,u))
        inherit=f["InheritVelocityModule"]
        if inherit["enabled"] and inherit["m_Mode"]==1:v=add(v,mul(inherit_current,curve(inherit["m_Curve"],a,u)))
        return v

    def limit(self,f,v,age,life,u,size,dt_sim):
        m=f["ClampVelocityModule"]
        if not m["enabled"]:return v
        a=clamp(age/life);dampen=1-(1-m["dampen"])**(dt_sim*60)
        if m["separateAxis"]:
            limited=[clamp(v[i],-abs(curve(m[k],a,u)),abs(curve(m[k],a,u))) for i,k in enumerate("xyz")]
        else:
            maximum=max(0,curve(m["magnitude"],a,u));speed=length(v);limited=mul(v,maximum/speed) if speed>maximum and speed>0 else v
        v=[lerp(x,y,dampen) for x,y in zip(v,limited)]
        drag=curve(m["drag"],a,u)
        if m["multiplyDragByParticleSize"]:drag*=max(abs(x) for x in size)
        if m["multiplyDragByParticleVelocity"]:drag*=length(v)
        return mul(v,math.exp(-max(0,drag)*dt_sim))

    def attributes(self,f,initial,age,life,u,seed,pos,speed):
        a=clamp(age/life);size=initial["size"][:]
        m=f["SizeModule"]
        if m["enabled"]:
            scales=[curve(m[k],a,u) for k in ("curve","y","z")] if m["separateAxes"] else [curve(m["curve"],a,u)]*3
            size=mul(size,scales)
        nm=f["NoiseModule"];_,noise_rotation,noise_size=noise(nm,pos,age,life,u,seed)
        if nm["enabled"]:size=mul(size,1+noise_size)
        over=color(f["ColorModule"]["gradient"],a,u) if f["ColorModule"]["enabled"] else [1.]*4
        rgba=[x*y for x,y in zip(initial["color"],over)]
        custom=[];m=f["CustomDataModule"]
        for channel in range(2):
            mode=m[f"mode{channel}"] if m["enabled"] else 0
            if mode==1:values=[curve(m[f"vector{channel}_{k}"],a,u) for k in range(m[f"vectorComponentCount{channel}"])]
            elif mode==2:values=color(m[f"color{channel}"],a,u)
            else:values=[]
            custom.append(dict(mode=mode,components=values))
        uv=f["UVModule"];sheet=dict(enabled=uv["enabled"],frame=0,scale=[1,1],offset=[0,0])
        if uv["enabled"]:
            if uv["mode"]!=0:raise ValueError("Source sprite-list UV animation requires exact Sprite objects")
            count=uv["tilesX"]*uv["tilesY"]
            if uv["timeMode"]==0:phase=curve(uv["frameOverTime"],a,u)*uv["cycles"]
            elif uv["timeMode"]==1:phase=age*uv["fps"]/count
            else:phase=curve(uv["frameOverTime"],clamp((speed-uv["speedRange"]["x"])/max(1e-9,uv["speedRange"]["y"]-uv["speedRange"]["x"])),u)*uv["cycles"]
            phase+=curve(uv["startFrame"],initial["emitterNormalizedTime"],u)
            frame_index=int(math.floor((phase%1)*count))
            if uv["animationType"]==1:
                row=int(uniform(seed,"uv-row")*uv["tilesY"]) if uv["rowMode"]==1 else uv["rowIndex"]
                frame_index=row*uv["tilesX"]+frame_index%uv["tilesX"]
            sheet.update(frame=frame_index,scale=[1/uv["tilesX"],1/uv["tilesY"]],offset=[(frame_index%uv["tilesX"])/uv["tilesX"],(frame_index//uv["tilesX"])/uv["tilesY"]],sourcePhase=phase,source=uv)
        return dict(size=size,colorStart=initial["color"],colorOverLife=over,vertexRGBA=rgba,custom0=custom[0],custom1=custom[1],uvSheet=sheet,noiseRotationRadians=noise_rotation)

    def particle(self,instance,simulation_birth,index,total,cause):
        pid=instance["sourceId"];ps=self.ps[pid];f=ps["settings"];ini=f["InitialModule"];seed=f"{instance['seed']}:{index}";u=uniform(seed,"birth")
        emit=clamp(simulation_birth/f["lengthInSec"]);life=curve(ini["startLifetime"],emit,u)
        if life<=0:return None
        birth=instance["start"]+simulation_birth/instance["speed"];death=birth+life/instance["speed"]
        if sum(p["birthTimeSeconds"]<=birth<p["deathTimeSeconds"] for p in instance["particles"])>=ini["maxNumParticles"]:
            self.dropped.append(dict(emitterId=pid,instanceId=instance["id"],timeSeconds=birth,reason="SOURCE_MAX_NUM_PARTICLES"));return None
        p0,q,world_scale=self.frames[pid];shape_pos,shape_dir=shape(f["ShapeModule"],simulation_birth,seed,index,total)
        rel=qr(q,mul(shape_pos,world_scale));direction=norm(qr(q,shape_dir));base=mul(direction,curve(ini["startSpeed"],emit,u))
        size=[curve(ini[k],emit,u) for k in ("startSize","startSizeY","startSizeZ")] if ini["size3D"] else [curve(ini["startSize"],emit,u)]*3
        rot=[curve(ini[k],emit,u) for k in ("startRotationX","startRotationY","startRotation")] if ini["rotation3D"] else [0,0,curve(ini["startRotation"],emit,u)]
        if uniform(seed,"rotation-sign")<ini["randomizeRotationDirection"]:rot[2]*=-1
        initial=dict(size=size,rotationEulerRadians=rot[:],color=color(ini["startColor"],emit,u),emitterNormalizedTime=emit,
            sourceLifetimeSimulationSeconds=life,sourceSpeed=curve(ini["startSpeed"],emit,u),sourceShapePosition=shape_pos,sourceShapeDirection=shape_dir)
        inherited=f["InheritVelocityModule"];emitter_velocity=self.emitter_velocity(instance,birth)
        if inherited["enabled"] and inherited["m_Mode"]==0:base=add(base,mul(emitter_velocity,curve(inherited["m_Curve"],0,u)/instance["speed"]))
        initial["inheritedEmitterVelocityWorld"]=emitter_velocity
        uid=f"{instance['id']}:p{len(instance['particles'])}";p=dict(uid=uid,emitterId=pid,emitterName=ps["name"],instanceId=instance["id"],parentParticleUid=instance.get("parentUid"),
            cause=cause,birthTimeSeconds=birth,deathTimeSeconds=death,lifetimeSeconds=life/instance["speed"],simulationLifetimeSeconds=life,simulationSpeed=instance["speed"],birthRandom=u,birthSeed=seed,
            initial=initial,sourceSimulationSpace=f["moveWithTransform"],render=bool(ps["rendererEnabled"] and ps["renderer"]["m_RenderMode"]!=5),renderer=ps["renderer"],materials=ps["materials"],meshes=ps["meshes"],lodGroup=ps["group"],samples=[])
        integration=[];age=0.;birth_origin=self.emitter_position(instance,birth);steps=int(math.ceil((death-birth)/self.dt))
        previous_world=None
        for step in range(steps+1):
            time=birth+(death-birth)*step/max(1,steps);next_age=(time-birth)*instance["speed"];dt_sim=next_age-age
            a=clamp((age+next_age)/(2*life))
            if step:
                base=add(base,mul(self.gravity,curve(ini["gravityModifier"],a,u)*dt_sim))
                inh=mul(self.emitter_velocity(instance,time),1/instance["speed"])
                # Fourth-order integration of actual linear/radial/orbital fields.
                def vel(r,t):return self.velocity(f,r,base,t,life,u,q,inh)
                k1=vel(rel,age);k2=vel(add(rel,mul(k1,dt_sim/2)),age+dt_sim/2)
                k3=vel(add(rel,mul(k2,dt_sim/2)),age+dt_sim/2);k4=vel(add(rel,mul(k3,dt_sim)),next_age)
                v=[(k1[j]+2*k2[j]+2*k3[j]+k4[j])/6 for j in range(3)]
                attrs=self.attributes(f,initial,a*life,life,u,seed,rel,length(v))
                limited=self.limit(f,v,a*life,life,u,attrs["size"],dt_sim)
                if f["ClampVelocityModule"]["enabled"]:base=add(base,sub(limited,v));v=limited
                rel=add(rel,mul(v,dt_sim))
                m=f["RotationModule"]
                if m["enabled"]:
                    spin=[curve(m[k],a,u) for k in ("x","y","curve")] if m["separateAxes"] else [0,0,curve(m["curve"],a,u)]
                    rot=add(rot,mul(spin,dt_sim))
            else:v=self.velocity(f,rel,base,0,life,u,q,[0,0,0])
            age=next_age;origin=self.emitter_position(instance,time) if f["moveWithTransform"]==0 else birth_origin
            base_world=add(origin,rel);n,_,_=noise(f["NoiseModule"],base_world,age,life,u,seed)
            world=add(base_world,n)
            world_velocity=mul(v,instance["speed"])
            if previous_world is not None:world_velocity=mul(sub(world,previous_world),1/((death-birth)/max(1,steps)))
            integration.append(dict(time=time,position=world,velocity=world_velocity,rotation=rot[:]))
            previous_world=world
        p["_integration"]=integration;p["_times"]=[s["time"] for s in integration]
        sample_times={0.,p["lifetimeSeconds"]}
        sample_times.update(min(p["lifetimeSeconds"],j/self.sample_hz) for j in range(1,math.ceil(p["lifetimeSeconds"]*self.sample_hz)))
        # Keep actual over-life keys in addition to the fixed time lattice.
        def times(v):
            if isinstance(v,dict):
                if isinstance(v.get("m_Curve"),list):
                    for key in v["m_Curve"]:
                        if 0<=key["time"]<=1:sample_times.add(key["time"]*p["lifetimeSeconds"])
                for value in v.values():times(value)
            elif isinstance(v,list):
                for value in v:times(value)
        for module in ("SizeModule","RotationModule","ColorModule","UVModule","VelocityModule","InheritVelocityModule","ClampVelocityModule","NoiseModule","CustomDataModule"):
            if f[module]["enabled"]:times(f[module])
        for age_world in sorted(sample_times):
            time=birth+age_world;state=self.sample_at(p,time);attrs=self.attributes(f,initial,age_world*instance["speed"],life,u,seed,state["position"],length(state["velocity"]))
            angle=state["rotation"][:];angle[2]+=attrs["noiseRotationRadians"];world_q=qnorm(qm(q,qe(angle)))
            scale=mul(attrs["size"],world_scale if f["scalingMode"]==0 else vec(ps["transformChain"][-1]["m_LocalScale"]) if f["scalingMode"]==1 else [1,1,1])
            renderer=ps["renderer"];stretch=None
            if renderer["m_RenderMode"]==1:
                stretch=dict(width=scale[0],signedLength=scale[1]*renderer["m_LengthScale"]+length(state["velocity"])*renderer["m_VelocityScale"],sourceLengthScale=renderer["m_LengthScale"],sourceVelocityScale=renderer["m_VelocityScale"],cameraVelocityScale=renderer["m_CameraVelocityScale"],freeform=renderer["m_FreeformStretching"],rotateWithDirection=renderer["m_RotateWithStretchDirection"],worldDirection=norm(state["velocity"]))
            sample=dict(timeSeconds=time,ageSeconds=age_world,simulationAgeSeconds=age_world*instance["speed"],normalizedAge=clamp(age_world/p["lifetimeSeconds"]),
                emitterNormalizedTime=emit,position=state["position"],velocity=state["velocity"],rotationEulerRadians=angle,rotationQuaternion=world_q,scale=scale,
                colorStart=attrs["colorStart"],colorOverLife=attrs["colorOverLife"],vertexRGBA=attrs["vertexRGBA"],custom0=attrs["custom0"],custom1=attrs["custom1"],uvSheet=attrs["uvSheet"],stretch=stretch,
                shaderBridge=dict(offsetU=u,offsetV=clamp(age_world/p["lifetimeSeconds"]),rawAgeSeconds=age_world))
            sample["rotationEulerDegrees"]=[math.degrees(v) for v in angle]
            sample["randomSeed"]=u
            light=f["LightsModule"]
            if light["enabled"]:
                source=self.light_fields.get(str(light["light"]["m_PathID"]));sample["pointLight"]=dict(source=source,sourceLightId=str(light["light"]["m_PathID"]),enabled=uniform(seed,"light")<light["ratio"],rangeMultiplier=curve(light["rangeCurve"],sample["normalizedAge"],u),intensityMultiplier=curve(light["intensityCurve"],sample["normalizedAge"],u),useParticleColor=light["color"],useParticleSize=light["range"],useParticleAlpha=light["intensity"],maxLights=light["maxLights"])
                if source:
                    light_color=[source["m_Color"][k] for k in "rgba"]
                    sample["pointLight"].update(color=[light_color[j]*(attrs["vertexRGBA"][j] if light["color"] else 1) for j in range(4)],
                        intensity=source["m_Intensity"]*sample["pointLight"]["intensityMultiplier"]*(attrs["vertexRGBA"][3] if light["intensity"] else 1),
                        range=source["m_Range"]*sample["pointLight"]["rangeMultiplier"]*(max(abs(v) for v in scale) if light["range"] else 1))
            p["samples"].append(sample)
        instance["particles"].append(p);self.particles.append(p)
        p.update(sourcePsId=pid,birthSeconds=birth,lifeSeconds=p["lifetimeSeconds"],rendererMode=ps["renderer"]["m_RenderMode"],
            sourceEmitterQuaternion=q,sourceFrameScale=world_scale)
        return p

    def start_instance(self,pid,start=0.,parent=None,edge=None):
        ps=self.ps[pid];f=ps["settings"]
        if not ps["active"]:return
        groups=self.recipe.get("enabledGroups")
        if groups is not None and ps["group"] not in groups:return
        speed=self.speed_map.get(pid,f["simulationSpeed"]*self.root_speed)
        seed=f["randomSeed"] if not f["autoRandomSeed"] else int(uniform(self.recipe.get("demoSeed",300),pid+str(len(self.instances)))*4294967296)
        delay=curve(f["startDelay"],0,uniform(seed,"start-delay"))/speed
        instance=dict(id=f"e{len(self.instances)}",sourceId=pid,start=start+delay,speed=speed,seed=seed,parentParticle=parent,parentUid=parent["uid"] if parent else None,particles=[],edge=edge)
        self.instances.append(instance);events=[];duration=f["lengthInSec"]/speed
        # Birth-triggered attached sub-systems use the moving parent while it
        # exists; already-born independent child particles keep full lifetimes.
        if parent is not None:duration=min(duration,max(0,parent["deathTimeSeconds"]-instance["start"]))
        em=f["EmissionModule"]
        if not em["enabled"]:return
        for burst_index,burst in enumerate(em["m_Bursts"]):
            for cycle in range(burst["cycleCount"]):
                local=burst["time"]+cycle*burst["repeatInterval"]
                if local/speed>duration+1e-10:continue
                if uniform(seed,f"burst:{burst_index}:{cycle}")>burst["probability"]:continue
                count=max(0,math.floor(curve(burst["countCurve"],local/f["lengthInSec"],uniform(seed,f"burst-count:{burst_index}:{cycle}"))+.5))
                for j in range(count):events.append((local,"burst",j,count))
        accumulator_time=0.;accumulator_distance=0.;previous=self.emitter_position(instance,instance["start"]);time=0.;ordinal=0
        while time<duration-1e-12:
            after=min(duration,time+self.dt);mid=(time+after)/2;world=self.emitter_position(instance,instance["start"]+after);normalized=clamp(mid*speed/f["lengthInSec"])
            contributions=[("rateOverTime",max(0,curve(em["rateOverTime"],normalized,uniform(seed,"rate-time")))*(after-time)*speed,accumulator_time),
                           ("rateOverDistance",max(0,curve(em["rateOverDistance"],normalized,uniform(seed,"rate-distance")))*length(sub(world,previous)),accumulator_distance)]
            for name,amount,previous_acc in contributions:
                total_acc=previous_acc+amount;n=int(math.floor(total_acc+1e-10))
                for j in range(1,n+1):
                    phase=clamp((j-previous_acc)/amount) if amount else 1;local=(time+phase*(after-time))*speed
                    events.append((local,name,ordinal,1));ordinal+=1
                if name=="rateOverTime":accumulator_time=total_acc-n
                else:accumulator_distance=total_acc-n
            previous=world;time=after
        for index,(simulation_time,cause,burst_particle_index,burst_particle_total) in enumerate(sorted(events)):
            p=self.particle(instance,simulation_time,index,burst_particle_total,cause)
            if p is None:continue
            for subedge in (e for e in self.edges if e["parent"]==pid):
                if uniform(p["birthSeed"],"sub-prob:"+subedge["child"])<=subedge["source"]["emitProbability"]:
                    self.start_instance(subedge["child"],p["birthTimeSeconds"],p,subedge)

    def build(self):
        for q in self.control["particleSystemArr"]:self.start_instance(str(q["m_PathID"]))
        definitions=[]
        for ps in self.source["particles"]:
            f=ps["settings"];definitions.append(dict(id=ps["id"],name=ps["name"],lodGroup=ps["group"],active=ps["active"],sourceControlDirectStart=ps["id"] in self.speed_map,
                sourceSimulationSpeed=f["simulationSpeed"],effectiveSimulationSpeed=self.speed_map.get(ps["id"],f["simulationSpeed"]*self.root_speed),
                sourceFrame=dict(position=self.frames[ps["id"]][0],quaternion=self.frames[ps["id"]][1],scale=self.frames[ps["id"]][2]),
                enabledModules=[k for k,v in f.items() if isinstance(v,dict) and v.get("enabled")],sourceSettings=f,renderer=ps["renderer"],sourceMaterials=ps["materials"],sourceMeshes=ps["meshes"]))
        clean_instances=[{k:v for k,v in i.items() if k not in ("parentParticle","particles")} | {"particleUids":[p["uid"] for p in i["particles"]]} for i in self.instances]
        for p in self.particles:p.pop("_integration");p.pop("_times")
        return dict(schema="UnityVfxPort.ParticleScene.v1",state="DETERMINISTIC_SOURCE_FIELD_IR",timeUnit="seconds",normalizedAgeUnit="dimensionless [0,1]",
            fixedRootDemo=True,actorRootMotionApplied=False,sourceProfile=self.source["profile"],sourceCab=self.source["cab"],definitions=definitions,emitterInstances=clean_instances,
            particles=self.particles,subEmitterEdges=self.edges,droppedParticleBirths=self.dropped,
            durationSeconds=max((p["deathTimeSeconds"] for p in self.particles),default=0),
            cleanup=dict(endFreeMode=self.control["endFreeMode"],fadeDuration=self.control["fadeDuration"],scope="Full particle lifetime tails retained; no truncation to the .666-second source event. Caller ToFree mode2 AutoFade is separate from final OnFree StopEmittingAndClear; no source actor movement in this demo."),
            lodSelection=dict(source=self.source["lod"],appliedGroups=self.recipe.get("enabledGroups"),scope="Only serialized GameObject active flags and an explicit caller group filter; unproven ChooseGroupMode0/LODQuality3 selection is never inferred."),
            randomPolicy=dict(algorithm="SHA256 keyed uniform [0,1) per birth; one shared birthRandom scalar for all MinMax choices",demoSeed=self.recipe.get("demoSeed",300),sourceFixedSeedsPreserved=True,
                nativeUnitySequenceEquivalent=False,sourceDistribution="Uniform source min/max and gradient ranges preserved; source field correlations and Unity PRNG sequence are not established."),
            dynamicsPolicy=dict(integration="RK4 orbital/radial/linear velocity, gravity accumulation; source particle simulation clock",integrationHz=1/self.dt,sampleHz=self.sample_hz,
                gravityWorld=self.gravity,gravitySource="EXPLICIT_DEMO_SCENE_SETTING; source scene Physics.gravity was not captured",noise="Deterministic continuous quintic value-noise, source strength/frequency/octaves/scroll/remap/amount retained; not Unity native noise",
                clamp="Source drag flags applied; exponential drag and dampen interpreted per 1/60 simulation second; native solver/order equivalence not established",
                subEmitter="Birth starts attached system; motion and distance emissions follow parent until parent death, while each born child keeps its own full lifetime; native internal attachment timing equivalence not established"),
            targetContract=dict(nodeTranslationTime="ActiveTime seconds",particleTime="ParticleAge seconds, never normalized source keytime directly",shaderOffsetV="normalizedAge linear keys at [0, actual lifetimeSeconds]",shaderOffsetU="birthRandom uniform scalar",renderer="RichModel for original source meshes; CameraPlane procedural unit quad for Stretch; PointLight for source light_c with builtin material; renderer None parents simulate only"))


def validations(scene,inventory):
    definitions={d["id"]:d for d in scene["definitions"]};counts=collections.Counter(p["emitterId"] for p in scene["particles"]);checks=[]
    for p in scene["particles"]:
        if not abs(p["deathTimeSeconds"]-p["birthTimeSeconds"]-p["lifetimeSeconds"])<1e-9:raise ValueError("Particle time unit mismatch")
        if p["samples"][0]["normalizedAge"]!=0 or p["samples"][-1]["normalizedAge"]!=1:raise ValueError("Particle full lifetime not sampled")
        if not math.isclose(p["lifetimeSeconds"]*p["simulationSpeed"],p["simulationLifetimeSeconds"],abs_tol=1e-9):raise ValueError("Simulation-speed lifetime mismatch")
        if p["parentParticleUid"] is not None and p["emitterId"] in {str(q["m_PathID"]) for q in inventory["control"]["particleSystemArr"]}:raise ValueError("Child was also forced to direct startup")
        for sample in p["samples"]:
            values=sample["position"]+sample["velocity"]+sample["scale"]+sample["vertexRGBA"]+sample["rotationQuaternion"]
            if not all(math.isfinite(v) for v in values):raise ValueError("Nonfinite particle sample")
            if abs(sum(q*q for q in sample["rotationQuaternion"])-1)>1e-8:raise ValueError("World rotation quaternion not normalized")
    for d in scene["definitions"]:
        expected=[k for k,v in d["sourceSettings"].items() if isinstance(v,dict) and v.get("enabled")]
        if d["enabledModules"]!=expected:raise ValueError("Enabled source module was omitted")
        if d["id"] in counts:checks.append(dict(id=d["id"],name=d["name"],particles=counts[d["id"]],enabledModules=d["enabledModules"]))
    # Distinct numeric controls, including source key endpoints and weighted interpolation.
    c={"m_Curve":[dict(time=0,value=0,inSlope=1,outSlope=1,weightedMode=0),dict(time=1,value=1,inSlope=1,outSlope=1,weightedMode=0)]}
    for t in (0,.125,.5,.875,1):
        if abs(animation_curve(c,t)-t)>1e-12:raise ValueError("Linear Hermite control failed")
    weighted={"m_Curve":[dict(time=0,value=0,inSlope=1,outSlope=1,weightedMode=2,outWeight=.1),dict(time=1,value=1,inSlope=1,outSlope=1,weightedMode=1,inWeight=.7)]}
    if abs(animation_curve(weighted,.42)-.42)>1e-11:raise ValueError("Weighted Bezier x inversion failed")
    for ps in inventory["particles"]:
        f=ps["settings"]
        def endpoints(v):
            if isinstance(v,dict):
                if isinstance(v.get("m_Curve"),list):
                    for key in v["m_Curve"]:
                        if abs(animation_curve(v,key["time"])-key["value"])>1e-5:raise ValueError("Actual source curve key does not read back")
                for x in v.values():endpoints(x)
            elif isinstance(v,list):
                for x in v:endpoints(x)
        endpoints(f)
    return dict(status="PASS",particles=len(scene["particles"]),emitterInstances=len(scene["emitterInstances"]),sourceParticleSystems=len(scene["definitions"]),sourceDirectStartSystems=len(inventory["control"]["particleSystemArr"]),
        sourceBirthSubEmitterEdges=len(scene["subEmitterEdges"]),durationSeconds=scene["durationSeconds"],perSource=checks,
        sourceCurveKeysExact=True,weightedBezierControl=True,sourceModulesAllRetained=True,secondsAndNormalizedAgeSeparate=True,fullLifetimeTailsRetained=True,
        nativeUnityCpuEquivalence="NOT_CLAIMED",rendering="NOT_RUN")


def run(recipe_path):
    recipe=read(recipe_path)
    if recipe.get("schema")!="UnityVfxPort.ParticleSceneRecipe.v1":raise ValueError("Unknown recipe")
    output=Path(recipe["output"]);report=Path(recipe["report"])
    if output.exists() or report.exists():raise FileExistsError("Choose fresh scene and report")
    pin=recipe["inventory"]
    if sha(pin["path"])!=pin["sha256"]:raise ValueError("Stale source inventory")
    inventory=read(pin["path"]);profile=read(recipe["profile"]["path"]) if recipe.get("profile") else None
    if recipe.get("profile") and sha(recipe["profile"]["path"])!=recipe["profile"]["sha256"]:raise ValueError("Stale source profile")
    scene=Scene(recipe,inventory,profile).build();scene["sourceInventory"]=pin;scene["recipe"]=recipe
    validation=validations(scene,inventory);write(output,scene);reloaded=read(output)
    if reloaded!=scene:raise ValueError("Written particle IR differs on readback")
    if sha(pin["path"])!=pin["sha256"]:raise ValueError("Source changed during export")
    validation.update(scene=str(output),sha256=sha(output),jsonReadbackExact=True,sourceUnchanged=True);write(report,validation)
    print(json.dumps({k:validation[k] for k in ("status","particles","emitterInstances","sourceParticleSystems","durationSeconds","scene")}))


def unit_quad(output):
    """Procedural renderer geometry, expressly separate from source Mesh bytes."""
    if Path(output).exists():raise FileExistsError("Choose fresh procedural quad output")
    value=dict(schema="UnityVfxPort.SourceGeometry.v1",identity=dict(cab="PROCEDURAL-ParticleSystemRenderer",id="unit-quad"),
        name="ParticleSystemRenderer unit quad",vertexCount=4,vertices=[[-.5,-.5,0],[.5,-.5,0],[.5,.5,0],[-.5,.5,0]],
        normals=[[0,0,-1]]*4,tangents=[[1,0,0,-1]]*4,colors=None,uv0=[[0,0],[1,0],[1,1],[0,1]],
        uv1=None,uv2=None,uv3=None,uv4=None,uv5=None,uv6=None,uv7=None,skin=None,
        indices=[0,2,1,0,3,2],triangles=[[0,2,1],[0,3,2]],
        boneMetadata=dict(m_BindPose=[],m_BoneNameHashes=[],m_RootBoneNameHash=0,m_BonesAABB=[],m_VariableBoneCountWeights={"m_Data":[]}),
        scope="Procedural geometry authored from the particle renderer's unit width/length contract. No source serialized Mesh exists for Stretch; no character or native donor geometry is copied. Source dynamic particle sizes, stretch signs, camera-plane alignment, pivot and roll remain in the particle IR.")
    write(output,value)
    if read(output)!=value:raise ValueError("Procedural quad readback differs")
    return value


if __name__=="__main__":
    parser=argparse.ArgumentParser(description=__doc__);parser.add_argument("recipe");parser.add_argument("--unit-quad",action="store_true")
    args=parser.parse_args()
    if args.unit_quad:unit_quad(args.recipe)
    else:run(args.recipe)
