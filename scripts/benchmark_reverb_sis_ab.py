#!/usr/bin/env python3
"""Non-gating timing, same-runner A/B of real core with identical settings."""
import argparse
import math
import cmath
import hashlib
import pathlib
import statistics
import subprocess
import tempfile

ROOT = pathlib.Path(__file__).resolve().parents[1]
CORE = pathlib.Path("third_party/arsonverb")
SOURCES = ("src/Reverb.cpp", "src/Presets.cpp", "src/dsp/Primitives.hpp", "include/arverb/Reverb.hpp")

def git(*args):
    return subprocess.check_output(["git", *args], cwd=ROOT)

def compile_core(base, binary, album=False, signature=False, anchor=False, studio=False, singer=False, silk=False):
    subprocess.run(["g++", "-std=c++17", "-O2", "-fno-fast-math",
                    "-I" + str(base / "include"), str(base / "src/Reverb.cpp"),
                    str(base / "src/Presets.cpp"), str(ROOT / CORE / "tests/benchmark_live.cpp"),
                    "-o", str(binary)] + (["-DARVERB_ALBUM_BENCHMARK"] if album else []) + (["-DARVERB_SIGNATURE_BENCHMARK"] if signature else []) + (["-DARVERB_ANCHOR_BENCHMARK"] if anchor else []) + (["-DARVERB_STUDIO_BENCHMARK"] if studio else []) + (["-DARVERB_SINGER_BENCHMARK"] if singer else []) + (["-DARVERB_SILK_PROBE"] if silk else []), check=True)

def run(binary, *args):
    rows = {}
    for line in subprocess.check_output([str(binary), *args], text=True).splitlines():
        fs, block, mode, count, median, p99, p999, worst = line.split(",")
        rows[tuple(map(int, (fs, block, mode, count)))] = tuple(map(float, (median,p99,p999,worst)))
    if len(rows) != 48:
        raise RuntimeError("incomplete benchmark")
    return rows

def main():
    parser = argparse.ArgumentParser()
    parser.add_argument("--reference", required=True)
    parser.add_argument("--verify-pcm", action="store_true")
    parser.add_argument("--album", action="store_true")
    parser.add_argument("--signature", action="store_true")
    parser.add_argument("--preserve-signature", action="store_true", help="reference already has Signature; compare identical steady algorithms")
    parser.add_argument("--anchor", action="store_true")
    parser.add_argument("--studio", action="store_true")
    parser.add_argument("--singer", action="store_true")
    parser.add_argument("--angelic", action="store_true")
    args = parser.parse_args()
    if args.angelic and not args.singer:
        parser.error("--angelic requires --singer")
    if args.singer and not args.studio:
        parser.error('--singer requires --studio')
    if args.studio and not args.anchor:
        parser.error('--studio requires --anchor')
    if args.anchor and not args.preserve_signature:
        parser.error("--anchor requires --preserve-signature")
    if args.preserve_signature and not (args.signature and args.verify_pcm):
        parser.error('--preserve-signature requires --signature and --verify-pcm')
    if len(args.reference) != 40 or any(c not in "0123456789abcdef" for c in args.reference):
        parser.error("reference must be full SHA")
    try:
        git("cat-file", "-e", args.reference + "^{commit}")
    except subprocess.CalledProcessError:
        git("fetch", "--no-tags", "--depth=1", "origin", args.reference)
    with tempfile.TemporaryDirectory(prefix="reverb-ab-") as temp:
        work = pathlib.Path(temp)
        old = work / "reference"
        for name in SOURCES:
            p = old / name
            p.parent.mkdir(parents=True, exist_ok=True)
            p.write_bytes(git("show", args.reference + ":" + str(CORE / name)))
        ref, new = work / "ref", work / "new"
        compile_core(old, ref, args.signature, args.preserve_signature, args.studio, args.singer)
        compile_core(ROOT / CORE, new, args.album or args.signature, args.signature, args.anchor, args.studio, args.singer, args.angelic)
        # Exact sound-preservation gate on a separate, untimed render.
        # Only enable for topology-equivalent optimization references.
        if args.verify_pcm:
            a = subprocess.check_output([str(ref), "--pcm"], text=True)
            b = subprocess.check_output([str(new), "--pcm"], text=True)
            old_rows, new_rows = a.splitlines(), b.splitlines()
            if len(old_rows) != 40 or len(new_rows) != 40 or a != b:
                for old, new_row in zip(old_rows, new_rows):
                    if old != new_row:
                        print(f"PCM mismatch reference={old} candidate={new_row}", flush=True)
                raise RuntimeError("cross-build PCM fingerprint mismatch")
            print("PASS Reverb-Sis cross-build PCM fingerprints: 40 profile/rate/mode cases")
            if args.signature:
                a = subprocess.check_output([str(ref), "--pcm-album"], text=True)
                b = subprocess.check_output([str(new), "--pcm-album"], text=True)
                if len(a.splitlines()) != 40 or a != b:
                    raise RuntimeError("historical Album PCM fingerprint mismatch")
                print("PASS historical Album PCM fingerprints: 40 profile/rate/mode cases")
            if args.preserve_signature:
                a = subprocess.check_output([str(ref), "--pcm-signature"], text=True)
                b = subprocess.check_output([str(new), "--pcm-signature"], text=True)
                if len(a.splitlines()) != 20 or a != b:
                    for old_row, new_row in zip(a.splitlines(), b.splitlines()):
                        if old_row != new_row:
                            print(f"Signature PCM mismatch reference={old_row} candidate={new_row}", flush=True)
                    raise RuntimeError("Signature steady-algorithm PCM fingerprint mismatch")
                print("PASS Signature steady-algorithm PCM fingerprints: 20 rate/mode cases, all 13 controls automated")
            if args.studio:
                a=subprocess.check_output([str(ref),'--pcm-anchor'],text=True)
                b=subprocess.check_output([str(new),'--pcm-anchor'],text=True)
                if len(a.splitlines())!=20 or a!=b:
                    raise RuntimeError('Vocal Anchor PCM fingerprint mismatch')
                print('PASS Vocal Anchor PCM fingerprints: 20 cases including algorithm retarget')
            if args.singer:
                a=subprocess.check_output([str(ref),'--pcm-studio'],text=True)
                b=subprocess.check_output([str(new),'--pcm-studio'],text=True)
                if len(a.splitlines())!=20 or a!=b:
                    raise RuntimeError('Studio Finish PCM fingerprint mismatch')
                print('PASS Studio Finish PCM fingerprints: 20 cases')
        if args.angelic:
            # Exact pre-Silk candidate, not the obsolete pre-Angelic main.
            silk_sha = "2da4c028f7578b95254e0be4e62edd58392d4c3e"
            try:
                git("cat-file", "-e", silk_sha + "^{commit}")
            except subprocess.CalledProcessError:
                git("fetch", "--no-tags", "--depth=1", "origin", silk_sha)
            silk_core = work / "pre-silk"
            for name in SOURCES:
                p = silk_core / name
                p.parent.mkdir(parents=True, exist_ok=True)
                p.write_bytes(git("show", silk_sha + ":" + str(CORE / name)))
            silk_bin = work / "silk-reference"
            compile_core(silk_core, silk_bin, True, True, True, True, True, True)
            def probe(binary):
                result = {}
                for line in subprocess.check_output([str(binary), "--sparkle-probe"], text=True).splitlines():
                    fs, p, energy, peak = line.split(",")
                    result[int(fs), int(p)] = (float(energy), float(peak))
                if len(result) != 24 or any(not math.isfinite(v) or v <= 0 for row in result.values() for v in row):
                    raise RuntimeError("invalid sparkle probe")
                return result
            old, fresh = probe(silk_bin), probe(new)
            print('Silk source digest reference='+hashlib.sha256((silk_core/'src/Reverb.cpp').read_bytes()).hexdigest()+' candidate='+hashlib.sha256((ROOT/CORE/'src/Reverb.cpp').read_bytes()).hexdigest(), flush=True)
            failures=[]
            for fs in (44100, 48000, 96000):
                delta = [10 * math.log10(fresh[fs,p][0]/old[fs,p][0]) for p in range(8)]
                # Keep dark cutoff authoritative, body substantially intact,
                # and seek bounded rather than maximal top-end lift.
                print(f"Silk fs={fs} body250={delta[0]:.3f} body1k={delta[1]:.3f} presence={delta[2]:.3f} ess={delta[3]:.3f} air10k={delta[4]:.3f} air12k5={delta[5]:.3f} activeEss={delta[6]:.3f} dark={delta[7]:.6f}", flush=True)
                # With Duck/ModDepth zero, identical stereo linear stages
                # commute with the common shelf. Compare measured delta to
                # independent discrete-time transfer, not only a broad bound.
                base_lift=.90*(.72+.28*(10500-800)/17200)*1.12
                def shelf(hz, pivot, lift):
                    a=1-math.exp(-2*math.pi*min(pivot,.44*fs)/fs)
                    z=cmath.exp(-2j*math.pi*hz/fs)
                    return 1+lift*(1-a/(1-(1-a)*z))
                for p,hz in enumerate((250,1000,3500,7500,10000,12500)):
                    predicted=20*math.log10(abs(shelf(hz,6500,1.45*base_lift)/shelf(hz,7800,base_lift)))
                    print(f"Silk raw fs={fs} probe={p} ref={old[fs,p][0]:.12g} new={fresh[fs,p][0]:.12g} expectedDb={predicted:.4f} actualDb={delta[p]:.4f}", flush=True)
                    if abs(delta[p]-predicted)>.25:
                        failures.append(f"{fs}/{hz} integrated shelf transfer mismatch")
                if abs(delta[7]) > 1e-6 or max(abs(delta[0]), abs(delta[1])) > .7:
                    failures.append(f"{fs} dark/body authority regression")
                if not (.25 <= delta[4] <= 3.0 and .25 <= delta[5] <= 3.0):
                    failures.append(f"{fs} air tilt outside bounded target")
                # The newly integrated de-esser must provide measurable
                # additional reduction relative to the shelf-only gain.
                if delta[6] > delta[3]-.5:
                    failures.append(f"{fs} active sibilant attenuation insufficient")
            if failures:
                raise RuntimeError("Silk: "+"; ".join(failures))
            print("PASS Silk: 24 exact-source spectral/duck/cutoff probes and analytical shelf transfer")
        # Counterbalance run order to reduce thermal / scheduling bias.
        a1, b1, b2, a2 = run(ref), run(new), run(new), run(ref)
        print("Reverb-Sis same-runner core benchmark (microseconds; p99 wall time, non-gating)")
        speedups = []
        for key in sorted(a1):
            fs, block, mode, count = key
            a = statistics.mean([a1[key][0], a2[key][0]])
            b = statistics.mean([b1[key][0], b2[key][0]])
            p99 = max(b1[key][1], b2[key][1])
            budget = block / fs * 1e6
            speedups.append(a / b)
            print(f"Reverb-Sis perf fs={fs} block={block} mode={mode} instances={count} "
                  f"refP50={a:.2f} newP50={b:.2f} speedup={a/b:.3f} "
                  f"newP99={p99:.2f} callbackBudgetPct={100*p99/budget:.2f}")
        print(f"Reverb-Sis perf median speedup={statistics.median(speedups):.3f} "
              "(portable core only; not whole mixer/physical ASIO)")
        if args.album:
            # Same candidate binary/settings, change only the new profile.
            on1, off1, off2, on2 = run(new, "--album"), run(new), run(new), run(new, "--album")
            overheads = []
            for key in sorted(on1):
                fs, block, mode, count = key
                off = statistics.mean([off1[key][0], off2[key][0]])
                on = statistics.mean([on1[key][0], on2[key][0]])
                p99 = max(on1[key][1], on2[key][1])
                overheads.append(on / off)
                print(f"Reverb-Sis album perf fs={fs} block={block} mode={mode} instances={count} "
                      f"offP50={off:.2f} onP50={on:.2f} ratio={on/off:.3f} "
                      f"onP99={p99:.2f} callbackBudgetPct={100*p99/(block/fs*1e6):.2f}")
            print(f"Reverb-Sis album perf median cost ratio={statistics.median(overheads):.3f}")
        if args.signature:
            reference_mode = "--signature" if args.preserve_signature else "--album"
            a1, b1, b2, a2 = run(ref, reference_mode), run(new, "--signature"), run(new, "--signature"), run(ref, reference_mode)
            ratios = []
            for key in sorted(a1):
                fs, block, mode, count = key
                a = statistics.mean([a1[key][0], a2[key][0]])
                b = statistics.mean([b1[key][0], b2[key][0]])
                ratios.append(b/a)
                p99 = max(b1[key][1], b2[key][1])
                p999 = max(b1[key][2], b2[key][2])
                worst = max(b1[key][3], b2[key][3])
                print(f"Signature perf fs={fs} block={block} mode={mode} instances={count} refP50={a:.2f} signatureP50={b:.2f} ratio={b/a:.3f} signatureP99={p99:.2f} signatureP999={p999:.2f} worst={worst:.2f} budgetPct={100*p99/(block/fs*1e6):.2f} p999BudgetPct={100*p999/(block/fs*1e6):.2f}")
            label = "previous Signature" if args.preserve_signature else "historical Album"
            print(f"Signature median cost ratio vs {label}={statistics.median(ratios):.3f} (48 configurations, 2048 measured blocks per run; wall-clock non-gating)")
        if args.anchor:
            a1,b1,b2,a2=run(new,"--signature"),run(new,"--anchor"),run(new,"--anchor"),run(new,"--signature")
            ratios=[(b1[key][0]+b2[key][0])/(a1[key][0]+a2[key][0]) for key in a1]
            print(f"Vocal Anchor median cost ratio vs Signature={statistics.median(ratios):.3f} (same binary, 48 cases)")
        if args.studio:
            a1,b1,b2,a2=run(new,"--anchor"),run(new,"--studio"),run(new,"--studio"),run(new,"--anchor")
            ratios=[(b1[key][0]+b2[key][0])/(a1[key][0]+a2[key][0]) for key in a1]
            print(f"Studio Finish median cost ratio vs Vocal Anchor={statistics.median(ratios):.3f} (48 cases)")
        if args.singer:
            a1,b1,b2,a2=run(new,"--studio"),run(new,"--singer"),run(new,"--singer"),run(new,"--studio")
            ratios=[(b1[key][0]+b2[key][0])/(a1[key][0]+a2[key][0]) for key in a1]
            print(f"Singer Feel median cost ratio vs Studio Finish={statistics.median(ratios):.3f} (48 cases)")
        if args.angelic:
            # Profile 5 baseline predates profile 6. Use a separate binary
            # from exact main, not the older Studio-only comparison above.
            singer_sha = "cc1e1b3fda62e3e5e1ea16a955424381c01f300b"
            try:
                git("cat-file", "-e", singer_sha + "^{commit}")
            except subprocess.CalledProcessError:
                git("fetch", "--no-tags", "--depth=1", "origin", singer_sha)
            singer_core = work / "singer-baseline"
            for name in SOURCES:
                p = singer_core / name
                p.parent.mkdir(parents=True, exist_ok=True)
                p.write_bytes(git("show", singer_sha + ":" + str(CORE / name)))
            singer_bin = work / "singer"
            compile_core(singer_core, singer_bin, True, True, True, True, True)
            before = subprocess.check_output([str(singer_bin), "--pcm-singer"], text=True)
            after = subprocess.check_output([str(new), "--pcm-singer"], text=True)
            if len(before.splitlines()) != 20 or before != after:
                raise RuntimeError("Singer Feel PCM fingerprint mismatch")
            print("PASS Singer Feel PCM fingerprints: 20 cases")
            a1,b1,b2,a2=run(new,"--singer"),run(new,"--angelic"),run(new,"--angelic"),run(new,"--singer")
            ratios=[]
            for key in sorted(a1):
                fs,block,mode,count=key
                a=statistics.mean([a1[key][0],a2[key][0]])
                b=statistics.mean([b1[key][0],b2[key][0]])
                p99=max(b1[key][1],b2[key][1])
                ratios.append(b/a)
                print(f"Angelic perf fs={fs} block={block} mode={mode} instances={count} singerP50={a:.2f} angelicP50={b:.2f} ratio={b/a:.3f} angelicP99={p99:.2f} budgetPct={100*p99/(block/fs*1e6):.2f}")
            print(f"Angelic median cost ratio vs Singer Feel={statistics.median(ratios):.3f} (48 cases, non-gating)")
            a1,b1,b2,a2=run(silk_bin,"--angelic"),run(new,"--angelic"),run(new,"--angelic"),run(silk_bin,"--angelic")
            ratios=[(b1[k][0]+b2[k][0])/(a1[k][0]+a2[k][0]) for k in a1]
            print(f"Silk median cost ratio vs pre-Silk Angelic={statistics.median(ratios):.3f} (48 cases, non-gating)")
            # Missing profile-7 cost evidence: compare both profiles in the
            # SAME binary, same runner, with counterbalanced order.
            a1,b1,b2,a2=run(new,"--angelic"),run(new,"--coherent"),run(new,"--coherent"),run(new,"--angelic")
            ratios=[]
            for k in sorted(a1):
                fs,block,mode,instances=k
                ratio=(b1[k][0]+b2[k][0])/(a1[k][0]+a2[k][0])
                ratios.append(ratio)
                p99=max(b1[k][1],b2[k][1])
                print(f"Coherent perf fs={fs} block={block} mode={mode} instances={instances} ratio={ratio:.3f} P99us={p99:.2f} budgetPct={100*p99/(block/fs*1e6):.2f}")
            print(f"Coherent median cost ratio vs Angelic Silk={statistics.median(ratios):.3f} (48 cases, non-gating)")
            a1,b1,b2,a2=run(new,"--coherent"),run(new,"--fresh"),run(new,"--fresh"),run(new,"--coherent")
            ratios=[(b1[k][0]+b2[k][0])/(a1[k][0]+a2[k][0]) for k in a1]
            print(f"Fresh median cost ratio vs Coherent Silk={statistics.median(ratios):.3f} (48 cases, non-gating)")
if __name__ == "__main__":
    main()
