# SPDX-License-Identifier: AGPL-3.0-only
"""Optional local A/B diagnostic; no dependency on native product or FAST CI.
Usage: python tests/bender_m1c_diagnostics.py BASE_CORE_DIR CANDIDATE_CORE_DIR
       [--speech1 mono48k-f32le.raw --speech2 mono48k-f32le.raw]
Requires numpy, scipy, g++; no corpus downloads or redistributed audio.
"""
import argparse
from pathlib import Path
import subprocess
import tempfile

import numpy as np
from scipy import signal

FS = 48000
PROBE = r'''#include "Core.h"
#include <cstdio>
#include <cstdlib>
using namespace arsonmix::bender;
int main(int argc,char**argv){
    if(argc!=5)return 1;
    Core c;if(!c.prepare(48000)||!c.setParameters({float(atof(argv[3])),float(atof(argv[4])),1,50,false}))return 2;
    auto in=fopen(argv[1],"rb"),out=fopen(argv[2],"wb");if(!in||!out)return 3;
    float x;unsigned count=0,first=0;
    while(fread(&x,4,1,in)){c.process(&x,1);++count;if(!first&&c.capturedPeriodSamples()>0)first=count;
        float row[2]={x,c.detectedHz()};if(fwrite(row,4,2,out)!=2)return 4;}
    fclose(in);fclose(out);printf("%.3f %.3f\n",c.firstLockSamples()/48.,first/48.);
}'''


def pitch_oracle(x):
    """Independent 6 kHz normalized autocorrelation; local peak interpolation.
    Fixed 40 ms frame and 20 ms hop; misses remain in coverage denominator.
    Not a gold phoneme annotation or proof of perceptual quality.
    """
    x = signal.resample_poly(x, 1, 8)
    out = []
    for i in range(0, len(x) - 239, 120):
        a = x[i:i+240] - x[i:i+240].mean()
        if np.sqrt(np.mean(a*a)) < .001:
            out.append(0.)
            continue
        scores = np.zeros(101)
        for k in range(8, 101):
            u, v = a[k:], a[:-k]
            scores[k] = np.dot(u, v)/(np.linalg.norm(u)*np.linalg.norm(v)+1e-12)
        best, hz = max(scores), 0.
        for k in range(9, 100):
            if scores[k] > .8 and scores[k] > .9*best and scores[k] >= scores[k-1] and scores[k] > scores[k+1]:
                d = .5*(scores[k-1]-scores[k+1])/(scores[k-1]-2*scores[k]+scores[k+1])
                hz = 6000/(k+d)
                break
        out.append(hz)
    return np.asarray(out)


def envelope_correlation(x, y):
    out = []
    n = len(x)//480*480
    for lo, hi in [(300, 1000), (1000, 3000), (3000, 6500)]:
        sos = signal.butter(3, [lo, hi], fs=FS, btype='bandpass', output='sos')
        a, b = [np.sqrt(np.mean(signal.sosfilt(sos, z)[:n].reshape(-1, 480)**2, axis=1)) for z in (x, y)]
        out.append(round(float(np.corrcoef(a, b)[0, 1]), 3))
    return out


def main():
    parser = argparse.ArgumentParser(description=__doc__)
    parser.add_argument('baseline', type=Path)
    parser.add_argument('candidate', type=Path)
    parser.add_argument('--speech1', type=Path)
    parser.add_argument('--speech2', type=Path)
    args = parser.parse_args()
    t = np.arange(FS*3)/FS
    f = 105*2**((6*np.sin(2*np.pi*.33*t)+.65*np.sin(2*np.pi*5.2*t))/12)
    phase = np.cumsum(f)*2*np.pi/FS
    glide = (.13*np.sin(phase)+.06*np.sin(2*phase)+.035*np.sin(3*phase)).astype('f4')
    rng = np.random.default_rng(1123)
    t2 = np.arange(FS*2)/FS
    phase = 2*np.pi*150*t2
    noise = signal.sosfilt(signal.butter(3, [5000, 8000], fs=FS, btype='bandpass', output='sos'), rng.standard_normal(len(t2)))
    noise = noise/np.std(noise)*.025
    pulse = ((t2>.4)&(t2<.52))|((t2>.9)&(t2<1.05))|((t2>1.5)&(t2<1.65))
    mixed = (.12*np.sin(phase)+.04*np.sin(2*phase)+noise*pulse).astype('f4')
    with tempfile.TemporaryDirectory(prefix='bender-m1c-') as tmp:
        work = Path(tmp)
        probe = work/'probe.cpp'
        probe.write_text(PROBE)
        for label, directory in [('baseline', args.baseline), ('candidate', args.candidate)]:
            exe = work/'probe'
            subprocess.run(['g++', '-std=c++17', '-O3', '-I'+str(directory.resolve()), str(probe), '-o', str(exe)], check=True)
            def render(x, pitch, formant):
                raw, result = work/'in.raw', work/'out.raw'
                x.astype('f4').tofile(raw)
                timing = subprocess.check_output([str(exe), str(raw), str(result), str(pitch), str(formant)], text=True).strip()
                y, h = np.fromfile(result, 'f4').reshape(-1, 2).T
                if len(y) != len(x) or not np.all(np.isfinite(y)):
                    raise RuntimeError('Invalid PCM output')
                return y, h, timing
            print(label)
            for hz in (65, 80, 110, 220, 440, 900):
                p = 2*np.pi*hz*np.arange(FS)/FS
                _, _, timing = render(.15*np.sin(p)+.07*np.sin(2*p)+.03*np.sin(3*p), 7, 0)
                print('lock / first cycle ms', hz, timing)
            y, h, _ = render(glide, 7, 0)
            valid = (t>.1)&(h>0)
            e = 1200*np.log2(h[valid]/f[valid])
            print('glide tracker coverage, median/p95 cents', np.sum(valid)/np.sum(t>.1), np.percentile(abs(e), [50, 95]))
            target = f*2**(7/12)
            fil = signal.sosfiltfilt(signal.butter(4, [75, 260], fs=FS, btype='bandpass', output='sos'), y)
            freq = np.diff(np.unwrap(np.angle(signal.hilbert(fil))))*FS/(2*np.pi)
            freq = signal.sosfiltfilt(signal.butter(2, 25, fs=FS, output='sos'), freq)
            valid = (t[1:]>.15)&(t[1:]<2.85)&(freq>0)
            e = 1200*np.log2(freq[valid]/target[1:][valid])
            print('glide output median/p95 cents', np.percentile(abs(e), [50, 95]))
            y, _, _ = render(mixed, -7, -4)
            fil = signal.sosfilt(signal.butter(3, [5000, 8000], fs=FS, btype='bandpass', output='sos'), y)
            inside = ((t2>.43)&(t2<.50))|((t2>.94)&(t2<1.03))|((t2>1.54)&(t2<1.63))
            outside = ((t2>.2)&(t2<.35))|((t2>.65)&(t2<.8))|((t2>1.2)&(t2<1.4))
            a, b = np.sqrt(np.mean(fil[inside]**2)), np.sqrt(np.mean(fil[outside]**2))
            print('mixed HF pulse / off RMS, contrast dB', a, b, 20*np.log10(a/b))
            for name, path, st, formant in [('speech1', args.speech1, 7, 4), ('speech2', args.speech2, -7, -4)]:
                if path is None:
                    continue
                x = np.fromfile(path, 'f4')
                y, _, _ = render(x, st, formant)
                f0, g = pitch_oracle(x), pitch_oracle(y)
                valid = (f0>0)&(g>0)
                e = 1200*np.log2(g[valid]/f0[valid])-st*100
                print(name, 'input/resolved/hits/original hits', np.sum(f0>0), np.sum(valid), np.sum(abs(e)<=100), np.sum(abs(e+st*100)<=100), 'median/p95 cents', np.percentile(abs(e), [50, 95]), 'envelope correlations', envelope_correlation(x, y))


if __name__ == '__main__':
    main()
