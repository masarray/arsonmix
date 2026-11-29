"""Deterministic original teaching signals; never product DSP or a recording."""
import math
import struct
import wave

RATE = 24000
FRAMES = RATE * 3

def write(path, samples):
    assert len(samples) == FRAMES and max(map(abs,samples)) <= .5
    with wave.open(str(path), "wb") as f:
        f.setparams((1,2,RATE,FRAMES,"NONE","not compressed"))
        f.writeframes(struct.pack("<"+"h"*len(samples),*(round(s*32767) for s in samples)))

def build_audio(out):
    out.mkdir(parents=True,exist_ok=True)
    def envelope(t):
        return max(0,min(1,t/.012,(3-t)/.012))
    def tone(t):
        return math.sin(2*math.pi*220*t)*.75+math.sin(2*math.pi*440*t)*.25
    levels=[]
    level=.045
    for i in range(FRAMES):
        target=.30 if (i//6000)%2 else .045
        level += (target-level)*.004
        levels.append(level)
    carrier=[envelope(i/RATE)*tone(i/RATE) for i in range(FRAMES)]
    source=[s*a for s,a in zip(carrier,levels)]
    # Ideal envelope mappings; not an RMS detector or native processing.
    comp=[s*(a if a<=.09 else .09*(a/.09)**.25) for s,a in zip(carrier,levels)]
    expanded=[s*(a if a>=.09 else .09*(a/.09)**2) for s,a in zip(carrier,levels)]
    dry=[.28*tone(i/RATE)*max(0,min(1,(i/RATE)/.008,(.24-i/RATE)/.025)) for i in range(FRAMES)]
    echo=dry.copy()
    for k in range(1,6):
        offset=k*RATE//2
        for i in range(offset,FRAMES):
            echo[i]+=dry[i-offset]*(.55**k)
    for key,before,after in (("compression",source,comp),("expansion",source,expanded),("echo",dry,echo)):
        write(out/(key+"-dry.wav"),before)
        write(out/(key+"-wet.wav"),after)
