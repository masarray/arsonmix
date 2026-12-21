#!/usr/bin/env python3
# SPDX-License-Identifier: AGPL-3.0-only
"""Opt-in CC BY corpus diagnostic. It does not download data or rate listening quality."""
import argparse
import hashlib
import io,zipfile,wave,pathlib,subprocess,json,random
import numpy as np
parser=argparse.ArgumentParser(description="Compare the Harmony V2 note anchor on annotated Vocadito v3 recordings.")
parser.add_argument("--archive",type=pathlib.Path,required=True)
parser.add_argument("--beta",type=pathlib.Path,required=True)
parser.add_argument("--candidate",type=pathlib.Path,required=True)
parser.add_argument("--out",type=pathlib.Path,required=True)
parser.add_argument("--retain-pcm",action="store_true")
parser.add_argument("--audition-clips", help="Optional comma-separated clip IDs (1..40) for blind, RMS-matched stereo WAV pairs.")
args=parser.parse_args()
try:
 audition_ids={int(i) for i in args.audition_clips.split(",")} if args.audition_clips is not None else set()
except ValueError:
 parser.error("--audition-clips must be comma-separated integers")
if any(i<1 or i>40 for i in audition_ids):
 parser.error("--audition-clips values must be between 1 and 40")
with args.archive.open("rb") as f:
 assert hashlib.file_digest(f,"md5").hexdigest()=="dea40fd18f14d899643c4ba221b33a46", "Use exact Vocadito v3 archive"
archive=zipfile.ZipFile(args.archive)
out=args.out
out.mkdir(exist_ok=True,parents=True)
executables={v:getattr(args,v).resolve() for v in ("beta","candidate")}
def read(name):
 return np.loadtxt(io.BytesIO(archive.read(name)), delimiter=',',ndmin=2)
def midi(x):
 return 69+12*np.log2(np.maximum(x,1)/440)
def raw(name):
 with wave.open(io.BytesIO(archive.read(name))) as f:
  assert f.getsampwidth()==2 and f.getnchannels()==1
  return f.getframerate(),np.frombuffer(f.readframes(f.getnframes()),dtype='<i2').astype(np.float32)
def tone(points):
 pcs=np.zeros(12)
 for a,f,d in points:
  if f>0: pcs[int(np.rint(midi(f)))%12]+=d
 return max((sum(pcs[(key+off)%12] for off in steps)+.065*pcs[key],key,k) for key in range(12) for k,steps in enumerate(((0,2,4,5,7,9,11),(0,2,3,5,7,8,10))))[1:]
def notes_at(t,notes):
 index=np.searchsorted(notes[:,0],t,side='right')-1
 row=notes[np.clip(index,0,len(notes)-1)]
 ok=(index>=0)&(t>=row[:,0]+.13)&(t<=row[:,0]+row[:,2]-.04)&(row[:,1]>0)
 return np.rint(midi(row[:,1])).astype(int),ok
def measure(i,name,rate,source,ann1,ann2,f0):
 data=np.genfromtxt(out/f'{i}-{name}.csv',delimiter=',',skip_header=1)
 t=(data[:,0]+128)/rate-.045
 r1,m1=notes_at(t,ann1);r2,m2=notes_at(t,ann2)
 refhz=np.interp(t,f0[:,0],f0[:,1],left=0,right=0)
 valid=m1&m2&(r1==r2)&(refhz>0)&(np.abs(midi(refhz)-r1)<1.20)
 active=(data[:,1]>0)&(data[:,2]>=0)
 both=valid&active
 render=np.fromfile(out/f'{i}-{name}.f32',dtype='<f4').reshape(-1,2)
 assert len(render)==len(source) and np.isfinite(render).all() and np.max(np.abs(render))<1.
 delta=render.mean(axis=1)-source
 fp=np.count_nonzero((refhz<=0)&active)
 return dict(reference=int(valid.sum()),tracked=int(both.sum()),note=int(np.count_nonzero(both&(r1==data[:,2]))),false_voiced=int(fp),octaves=int(np.count_nonzero(both&(np.abs(midi(data[:,1])-midi(refhz))>10))),wet=float(np.sqrt(np.mean(delta**2))),peak=float(np.max(np.abs(render))))
def audition_pcm(path, length):
 pcm=np.fromfile(path,dtype='<f4').reshape(-1,2)
 if pcm.shape!=(length,2) or not np.isfinite(pcm).all():
  raise ValueError(f"Invalid stereo render: {path}")
 return pcm

def matched_pair(pair):
 # Reduce to the quieter arm rather than boosting quiet backing.
 # RMS on the same full window is a matcher, not LUFS certification.
 rms=[float(np.sqrt(np.mean(x*x,dtype=np.float64))) for x in pair]
 if min(rms)<1.e-6:
  raise ValueError("An audition arm has effectively no signal")
 target=min(rms)
 scaled=[x*(target/r) for x,r in zip(pair,rms)]
 ceiling=max(float(np.max(np.abs(x))) for x in scaled)
 common=min(1.,.95/max(ceiling,1.e-6))
 return [x*common for x in scaled]

def save_pair(dirpath, rate, seed, name, a, b):
 order=[0,1]
 random.Random(seed).shuffle(order)
 sources=["beta","candidate"]
 matched=matched_pair([a,b])
 for index,label in zip(order,("A","B")):
  with wave.open(str(dirpath/f'{name}-{label}.wav'),"wb") as w:
   w.setparams((2,2,rate,0,"NONE","not compressed"))
   w.writeframes(np.rint(matched[index]*32767).astype('<i2').tobytes())
 return dict(zip(("A","B"),[sources[index] for index in order]))

def export_audition(i,rate,src,raw_input,key,mode,mixes3):
 root=out/'audition'
 root.mkdir(exist_ok=True)
 dry=src[:,None]
 mixed={3:mixes3,1:{}}
 for v in ('beta','candidate'):
  tmp=out/f'{i}-{v}-1voice.f32'
  stats=out/f'{i}-{v}-1voice.csv'
  subprocess.run([executables[v],raw_input,str(rate),str(key),tmp,stats,str(mode),'1'],check=True,timeout=30)
  mixed[1][v]=audition_pcm(tmp,len(src))
  tmp.unlink()
  stats.unlink()
 result={}
 for voices,pair in mixed.items():
  for which in ('backing','with-lead'):
   a,b=(pair[v]-dry if which=='backing' else pair[v] for v in ('beta','candidate'))
   name=f'{i:02d}-{voices}voice-{which}'
   result[name]=save_pair(root,rate,i*100+voices*3+int(which=='with-lead'),name,a,b)
 return result

rows=[]
listen_index={}
for i in range(1,41):
 stem=f'vocadito_{i}'
 p=read(f'Annotations/Notes/{stem}_notesA1.csv');q=read(f'Annotations/Notes/{stem}_notesA2.csv');f0=read(f'Annotations/F0/{stem}_f0.csv')
 rate,src=raw(f'Audio/{stem}.wav');src*=.28/max(np.max(np.abs(src)),1)
 raw_input=out/'input.f32'
 src.astype('<f4').tofile(raw_input)
 key,mode=tone(p)
 pair={}
 listener_stems={}
 for v in ('beta','candidate'):
  subprocess.run([executables[v],raw_input,str(rate),str(key),out/f'{i}-{v}.f32',out/f'{i}-{v}.csv',str(mode)],check=True,timeout=30)
  pair[v]=measure(i,v,rate,src,p,q,f0)
  if i in audition_ids: listener_stems[v]=audition_pcm(out/f'{i}-{v}.f32',len(src))
  if not args.retain_pcm: (out/f'{i}-{v}.f32').unlink()
 if listener_stems: listen_index.update(export_audition(i,rate,src,raw_input,key,mode,listener_stems))
 rows.append(dict(clip=i,key=key,mode=mode,**pair))
 if i%10==0:print('clips',i,flush=True)
(out/'input.f32').unlink()
if listen_index:
 (out/'audition'/'REVEAL.json').write_text(json.dumps(dict(
  source="Vocadito v3, Bittner et al., CC BY 4.0, https://zenodo.org/records/5578807",
  level_match="clip-wide stereo RMS attenuation, shared peak ceiling; not LUFS",
  pairs=listen_index),indent=2),encoding='utf-8')
(out/'summary.json').write_text(json.dumps(rows,indent=2),encoding='utf-8')
agreement={}
for v in ('beta','candidate'):
 sums={k:sum(row[v][k] for row in rows) for k in ('reference','tracked','note','false_voiced','octaves')}
 agreement[v]=sums['note']/sums['tracked']
 print(v,sums,'agreement',round(sums['note']/sums['tracked'],4),'peak',max(row[v]['peak'] for row in rows))
print('largest gain or loss by controlled note agreement:')
delta=[]
for row in rows:
 vals=[row[v]['note']/max(1,row[v]['tracked']) for v in ('beta','candidate')]
 delta.append((round(vals[1]-vals[0],4),row['clip'],row['candidate']['reference']))
print(sorted(delta)[:5],sorted(delta)[-5:])

if agreement["candidate"] < agreement["beta"]-.01:
 raise SystemExit("Candidate lost more than one percentage point of agreed settled-note evidence.")
