"""Keep an explicit inclusive frame interval without changing sampled channels.

Use when the native animation is born after the source action's start. The
caller keeps that source-clock offset in its real TAE/FXR consumer; this entry
does not guess visibility, seek, animation identities or root motion.
"""
import argparse, copy, hashlib, json, pathlib
import numpy as np

def read(p):return json.loads(pathlib.Path(p).read_text(encoding='utf-8-sig'))
def sha(p):return hashlib.sha256(pathlib.Path(p).read_bytes()).hexdigest()
def need(ok,text):
 if not ok:raise ValueError(text)
def save(p,d):pathlib.Path(p).write_text(json.dumps(d,ensure_ascii=False,indent=2),encoding='utf-8')
def main():
 ap=argparse.ArgumentParser();ap.add_argument('--request',required=True);r=read(ap.parse_args().request)
 need(r['schema']=='EldenNR.SampledTransformFrameSlice.v1','Wrong schema')
 pin=r['samples'];source=pathlib.Path(pin['path']).resolve();need(sha(source)==pin['sha256'],'Stale sampled input')
 d=read(source);need(d['schema']=='EldenNR.SampledTransforms.v1','Wrong sample schema')
 a,b,fps=r['firstFrame'],r['lastFrame'],r['fps'];need(type(a) is int and type(b) is int and type(fps) is int and 0<=a<b<d['frames'] and 1<=fps<=120,'Explicit inclusive frame interval required')
 need(abs(d['duration']-(d['frames']-1)/fps)<1e-6,'Sample clock does not match declared FPS')
 count=len(d['boneIndices']);v=np.asarray(d['transforms'],dtype='<f4');need(v.shape==(d['frames']*count,10) and np.isfinite(v).all(),'Complete finite transform frames required')
 out=pathlib.Path(r['output']).resolve();report=pathlib.Path(r['report']).resolve();need(out!=report and not out.exists() and not report.exists(),'Fresh distinct output/report required')
 need(out!=source and report!=source,'Output cannot overwrite input')
 cropped=copy.deepcopy(d);cropped['frames']=b-a+1;cropped['duration']=(b-a)/fps;cropped['transforms']=copy.deepcopy(d['transforms'][a*count:(b+1)*count])
 out.parent.mkdir(parents=True,exist_ok=True);report.parent.mkdir(parents=True,exist_ok=True);save(out,cropped);fresh=read(out)
 need(fresh==cropped,'Fresh sample readback differs')
 before=v.reshape(d['frames'],count,10);after=np.asarray(fresh['transforms'],dtype='<f4').reshape(cropped['frames'],count,10)
 need(np.array_equal(after.view('<u4'),before[a:b+1].view('<u4')),'Selected transform float32 bits changed')
 inverse=copy.deepcopy(d);inverse['transforms'][a*count:(b+1)*count]=fresh['transforms'];need(inverse==d,'Inverse selected range differs')
 need(sha(source)==pin['sha256'],'Input changed during writing')
 save(report,dict(schema=r['schema'],status='EXPLICIT_SOURCE_FRAME_SLICE_READBACK_PASS',input=pin,output=dict(path=str(out),sha256=sha(out),bytes=out.stat().st_size),firstSourceFrame=a,lastSourceFrame=b,sourceStartSeconds=a/fps,sourceEndSeconds=b/fps,nativeDurationSeconds=cropped['duration'],frames=cropped['frames'],fps=fps,tracks=count,valuesPreserved=after.size,selectedFloat32BitsExact=True,allNonTransformMetadataExceptClockExact=True,inverseSelectedRangeExact=True,consumerBoundary='Caller must offset real birth to sourceStartSeconds; this entry does not create a native animation seek or visibility event.'))
 print('EXPLICIT_SOURCE_FRAME_SLICE_READBACK_PASS',cropped['frames'],count)
if __name__=='__main__':main()
