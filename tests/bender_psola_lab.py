# SPDX-License-Identifier: AGPL-3.0-only
"""Offline source-epoch TD-PSOLA comparator, not an admitted realtime core.
Pitch-only; uses FLUX's detector trace. Centered grains use future samples.
No production dependency or state. Unvoiced PCM is preserved.
"""
import numpy as np

def _runs(mask):
    edges = np.flatnonzero(np.diff(np.r_[False, mask, False]))
    return zip(edges[::2], edges[1::2])

def _epochs(x, hz, start, end, fs):
    p = fs / hz[start]
    mark = start + int(np.argmax(abs(x[start:min(end,start+max(1,round(p)))])))
    marks = [mark]
    while True:
        p = fs/hz[mark]
        predicted = mark+p
        if predicted>=end:
            break
        radius = max(1,round(.12*p))
        half = max(4,round(.23*p))
        center = round(predicted)
        if mark-half<start or center-radius-half<start or center+radius+half>=end:
            nxt = center
        else:
            ref = x[mark-half:mark+half+1]
            ref = ref-ref.mean()
            candidates = np.arange(max(mark+1,center-radius),center+radius+1)
            windows = np.lib.stride_tricks.sliding_window_view(x[candidates[0]-half:candidates[-1]+half+1],len(ref))
            windows = windows-windows.mean(axis=1,keepdims=True)
            scores = np.sum(windows*ref,axis=1)/(np.sqrt(np.sum(windows*windows,axis=1)*np.sum(ref*ref))+1e-12)
            scores -= .025*((candidates-predicted)/radius)**2
            nxt = int(candidates[np.argmax(scores)])
        if nxt>=end or nxt<=mark:
            break
        marks.append(nxt)
        mark=nxt
    return np.asarray(marks,dtype=int)

def render(x,hz,semitones,fs):
    if len(x)!=len(hz) or not np.isfinite(x).all() or not np.isfinite(hz).all():
        raise ValueError("Invalid source or pitch trace")
    mask=(hz>=65)&(hz<=900)
    if semitones==0:
        return x.copy(),dict(voiced_samples=int(mask.sum()),covered_samples=int(mask.sum()),grains=0)
    ratio=2**(semitones/12)
    result=x.astype(np.float64).copy()
    grains=covered=0
    for start,end in _runs(mask):
        if end-start<fs*.025:
            continue
        marks=_epochs(x,hz,start,end,fs)
        if len(marks)<3:
            continue
        phase=np.cumsum(hz[start:end],dtype=np.float64)*ratio/fs
        centers=start+np.searchsorted(phase,np.arange(1,int(phase[-1])+1))
        acc=np.zeros(end-start,dtype=np.float64)
        weights=np.zeros_like(acc)
        for center in centers:
            k=min(max(int(np.searchsorted(marks,center)),1),len(marks)-1)
            if abs(marks[k-1]-center)<abs(marks[k]-center):
                k-=1
            source=marks[k]
            left=source-marks[k-1] if k else round(fs/hz[source])
            right=marks[k+1]-source if k+1<len(marks) else round(fs/hz[source])
            expansion=min(1.25,max(1.,1./(2*ratio)+.12))
            left=max(1,round(left*expansion))
            right=max(1,round(right*expansion))
            lo=max(-left,start-source,start-center)
            hi=min(right,end-1-source,end-1-center)
            if hi<lo:
                continue
            offset=np.arange(lo,hi+1)
            q=np.where(offset<0,offset/left,offset/right)
            win=.5+.5*np.cos(np.pi*q)
            dst=center+offset-start
            acc[dst]+=win*x[source+offset]
            weights[dst]+=win
            grains+=1
        valid=weights>.025
        wet=np.zeros_like(acc)
        np.divide(acc,weights,out=wet,where=valid)
        n=end-start
        fade=min(n//2,max(1,round(fs*.008)))
        alpha=np.ones(n)
        ramp=.5-.5*np.cos(np.pi*np.arange(fade)/fade)
        alpha[:fade]=ramp
        alpha[-fade:]=ramp[::-1]
        result[start:end]=(1-alpha)*x[start:end]+alpha*wet
        covered+=int(valid.sum())
    return result.astype(np.float32),dict(voiced_samples=int(mask.sum()),covered_samples=covered,grains=grains)

def self_test(fs=48000):
    t=np.arange(fs*2)/fs
    hz=np.full(len(t),150.,dtype=np.float32)
    x=((.15+.03*np.sin(2*np.pi*3*t))*np.sin(2*np.pi*150*t)+.06*np.sin(2*np.pi*300*t)+.025*np.sin(2*np.pi*450*t)).astype(np.float32)
    neutral,_=render(x,hz,0,fs)
    assert np.array_equal(neutral,x)
    for st in (-7,7):
        y,report=render(x,hz,st,fs)
        assert len(y)==len(x) and np.isfinite(y).all()
        assert report["covered_samples"]/len(x)>.95,report
        z=y[fs//2:3*fs//2]
        spec=abs(np.fft.rfft(z*np.hanning(len(z))))
        f=np.fft.rfftfreq(len(z),1/fs)
        target=150*2**(st/12)
        local=(f>target-10)&(f<target+10)
        observed=f[local][np.argmax(spec[local])]
        assert abs(1200*np.log2(observed/target))<35,observed
        assert spec[local].max()>3*spec[(f>145)&(f<155)].max()
    print("TD-PSOLA offline synthetic contract PASS",flush=True)
