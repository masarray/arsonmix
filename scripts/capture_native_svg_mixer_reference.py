#!/usr/bin/env python3
"""Development-only geometry oracle for the assembled approved /preview/.
No publish, native transport, or runtime mutation. Requires Playwright Chromium.
Build first: python scripts/build_pages.py --out dist-pages --sha <commit>
Run: python scripts/capture_native_svg_mixer_reference.py dist-pages/preview --out <outside-repo>
"""
import argparse
import itertools
import hashlib
import platform
from datetime import datetime, timezone
import json
from pathlib import Path
from playwright.sync_api import sync_playwright

SELECTORS = [
    ".app", ".command-bar", ".mixer-title", ".console-body", ".section-rail",
    ".rail-cell", "#viewport", "#tracks", "#master", ".strip", ".strip-identity-top",
    ".route-section", ".route-field", ".route-select", ".fx-section", ".fxslot-row",
    ".gain-view-body", ".gain-dial", ".send-section", ".send-header", ".wire-node-in",
    ".wire-node-out", ".wire-pin", ".wire-arrow", ".pan-section", ".trim-section",
    ".switch-section", ".mx-hw-key", ".fader-section", ".fader-workspace",
    ".fader-box", ".fader-travel", ".cap", ".gain-scale-travel", ".gain-tick",
    ".meter-section", ".footer-label", "#wireLayer", "#wireLayer path"
]
MEASURE = """selectors => {
  const box = el => {const r=el.getBoundingClientRect();
    return {x:r.x,y:r.y,width:r.width,height:r.height};};
  const style = (el,pseudo=null) => {
    const s=getComputedStyle(el,pseudo);
    return Object.fromEntries(['display','visibility','opacity','backgroundColor',
      'backgroundImage','backgroundSize','backgroundPosition','border','borderRadius',
      'boxShadow','filter','fontFamily','fontSize','fontWeight','lineHeight','color',
      'transform','transformOrigin','overflow','zIndex','stroke','strokeWidth',
      'strokeDasharray','strokeDashoffset','fill','animationName','animationDuration',
      'transitionDuration','content'].map(k=>[k,s[k]]));
  };
  return {viewport:[innerWidth,innerHeight],dpr:devicePixelRatio,
    bodyClass:document.querySelector('.console-body').className,
    sections:Object.fromEntries(selectors.map(selector=>[selector,
      [...document.querySelectorAll(selector)].map(el=>({
        rect:box(el), tag:el.tagName, id:el.id, classes:el.getAttribute('class'),
        channel:el.closest('.strip')?.dataset.id ?? null,
        action:el.getAttribute('data-action'), kind:el.getAttribute('data-hw-kind'),
        pressed:el.getAttribute('aria-pressed'), expanded:el.getAttribute('aria-expanded'),
        text:el.childElementCount===0 ? el.textContent.trim() : null,
        style:style(el), before:style(el,'::before'), after:style(el,'::after'),
        path:el.getAttribute('d')
      })).filter(n=>n.rect.width>0&&n.rect.height>0)]))};
}"""

def main():
    parser=argparse.ArgumentParser(description=__doc__)
    parser.add_argument("preview",type=Path)
    parser.add_argument("--out",type=Path,required=True)
    parser.add_argument("--expected-sha",required=True,help="Exact source SHA declared by assembled build.json")
    parser.add_argument("--dpr",type=float,default=1.0)
    parser.add_argument("--all",action="store_true",help="all 144 viewport/density/view/fold combinations")
    args=parser.parse_args()
    preview=args.preview.resolve()
    index=preview/"index.html"
    assert index.is_file() and (preview/"assets"/"mixer-keys-thin-flat-v9-approved-off-shadow-57x30.png").is_file(), "Use assembled /preview/, not internal seed."
    build=json.loads((preview/"build.json").read_text(encoding="utf-8"))
    if build.get("kind")!="APPROVED_SINGLE_GUI" or build.get("canonical_url")!="/preview/" or build.get("sha")!=args.expected_sha or build.get("live_audio") is not False:
        raise RuntimeError("Assembled preview identity mismatch")
    if len(args.expected_sha)!=40 or any(c not in "0123456789abcdef" for c in args.expected_sha):
        raise ValueError("Exact 40-digit source commit required")
    if args.out.exists() and any(args.out.iterdir()):
        raise RuntimeError("Capture output must be empty; stale captures cannot qualify")
    args.out.mkdir(parents=True,exist_ok=True)
    def digest(path): return hashlib.sha256(path.read_bytes()).hexdigest()
    inventory={p.relative_to(preview).as_posix():{"sha256":digest(p),"bytes":p.stat().st_size} for p in sorted(preview.rglob("*")) if p.is_file()}
    cases=[]
    manifest={"schema":"arsonmix.native-reference-capture.v1","status":"INCOMPLETE","referenceUrl":"https://masarray.github.io/arsonmix/preview/","sourceCommit":args.expected_sha,"assembledBuild":build,"assembledFiles":inventory,"captureStartedUtc":datetime.now(timezone.utc).isoformat(),"environment":platform.platform(),"dpr":args.dpr,"cases":cases,"liveComparison":"NOT_RUN","visualLock":"NOT_QUALIFIED"}
    manifest_path=args.out/"capture-manifest.json"
    def save_manifest(): manifest_path.write_text(json.dumps(manifest,indent=2),encoding="utf-8")
    save_manifest()
    widths=[(1366,768),(1680,900),(1920,1080)] if args.all else [(1680,900)]
    densities=["comfort","standard","compact"] if args.all else ["comfort"]
    folds=list(itertools.product((False,True),repeat=3)) if args.all else [(True,True,False),(True,True,True),(False,False,False)]
    count=0
    with sync_playwright() as p:
        browser=p.chromium.launch()
        manifest["browserVersion"]=browser.version
        save_manifest()
        for (w,h),density,view,expanded in itertools.product(widths,densities,("fx","gain"),folds):
            page=browser.new_page(viewport={"width":w,"height":h},device_scale_factor=args.dpr)
            errors=[]
            failed=[]
            page.on("pageerror",lambda e:errors.append(str(e)))
            page.on("requestfailed",lambda r:failed.append({"url":r.url,"failure":r.failure}))
            try:
                page.goto(index.as_uri(),wait_until="load")
                page.locator("#tracks .strip").first.wait_for()
                page.locator("#densitySelect").select_option(density)
                page.locator("#gainView" if view=="gain" else "#fxView").click()
                for section,wanted in zip(("route","fx","send"),expanded):
                    rail=page.locator(f'.section-rail [data-section="{section}"]')
                    actual=rail.get_attribute("aria-expanded")
                    if actual not in ("true","false"):
                        raise RuntimeError(f"missing expansion state: {section}")
                    if (actual=="true")!=wanted:
                        rail.click()
                page.evaluate("document.fonts.ready")
                page.evaluate("Promise.all([...document.images].filter(i=>i.getAttribute('src')).map(i=>i.decode().catch(()=>{})))")
                page.evaluate("new Promise(r=>requestAnimationFrame(()=>requestAnimationFrame(r)))")
                page.screenshot(path=str(args.out/f"{w}x{h}-{density}-{view}-{''.join(str(int(x)) for x in expanded)}.png"),animations="disabled")
                data=page.evaluate(MEASURE,SELECTORS)
                data["requested"]={"density":density,"view":view,"expanded":expanded}
                data["observedExpanded"]={s:page.locator(f'.section-rail [data-section="{s}"]').get_attribute("aria-expanded") for s in ("route","fx","send")}
                data["observedView"]={s:page.locator(f"#{s}View").get_attribute("aria-pressed") for s in ("fx","gain")}
                data["pageErrors"]=errors
                data["failedRequests"]=failed
                data["fonts"]=page.evaluate("() => [...document.fonts].map(f=>({family:f.family,style:f.style,weight:f.weight,status:f.status}))")
                data["resources"]=page.evaluate("() => performance.getEntriesByType('resource').map(e=>({name:e.name,initiatorType:e.initiatorType}))")
                data["observedDensity"]=page.locator("#densitySelect").input_value()
                data["fixtureMatches"]=(data["observedDensity"]==density and data["observedView"][view]=="true" and all(data["observedExpanded"][s]==str(v).lower() for s,v in zip(("route","fx","send"),expanded)))
                name=f"{w}x{h}-{density}-{view}-{''.join(str(int(x)) for x in expanded)}"
                (args.out/f"{name}.json").write_text(json.dumps(data,indent=2),encoding="utf-8")
                cases.append({"id":name,"fixtureMatches":data["fixtureMatches"],"requested":data["requested"],"observedExpanded":data["observedExpanded"],"observedView":data["observedView"],"observedDensity":data["observedDensity"],"pngSha256":digest(args.out/f"{name}.png"),"geometrySha256":digest(args.out/f"{name}.json"),"pageErrors":errors,"failedRequests":failed})
                save_manifest()
                if errors or failed:
                    raise RuntimeError(f"{name}: page errors={errors}, request failures={failed}")
                count+=1
            finally:
                page.close()
        browser.close()
    manifest["status"]="CAPTURED"
    manifest["capturedCount"]=count
    manifest["matchingFixtureCount"]=sum(c["fixtureMatches"] for c in cases)
    manifest["captureFinishedUtc"]=datetime.now(timezone.utc).isoformat()
    save_manifest()
    if not manifest["matchingFixtureCount"]:
        raise RuntimeError("No requested fixture was reached")
    print(f"Captured {count} references; {manifest['matchingFixtureCount']} matched requested fixture. Live comparison and visual lock remain unqualified.")

if __name__=="__main__":
    main()
