#!/usr/bin/env python3
"""Physical WIRE endpoint accuracy across Windows-like viewport resize sequences.

The exact generated /preview/ page is exercised in real Chromium. No mocked
routing or PCM authority, no screenshot-only judgement and no idle polling.
"""
from __future__ import annotations

import re
import subprocess
import sys
import tempfile
from pathlib import Path

from playwright.sync_api import sync_playwright
from approved_publication_fixture import published_console

ROOT = Path(__file__).resolve().parents[1]
NUMBER = re.compile(r"-?\d+(?:\.\d+)?")


def center(locator):
    b = locator.bounding_box()
    assert b and b["width"] > 0 and b["height"] > 0, ("missing socket", b)
    return b["x"] + b["width"] / 2, b["y"] + b["height"] / 2


def path_points(locator):
    d = locator.get_attribute("d") or ""
    numbers = [float(v) for v in NUMBER.findall(d)]
    assert len(numbers) >= 4 and d.startswith("M") and (" C" in d or " L" in d), ("no committed WIRE path", d)
    return (numbers[0], numbers[1]), (numbers[-2], numbers[-1])


# A matching viewBox width does not prove that the coalesced rAF geometry
# pass has run: the SVG can retain its width while bank cells and socket
# positions change. Read path and sockets in one browser evaluation and
# require pin accuracy on two consecutive animation-frame observations.
# Keep the original subpixel tolerances and fail on persistent detachment.
PIN_SAMPLE = """() => {
  const src=document.querySelector('#tracks .strip[data-id="5"] .wire-node-out .wire-pin');
  const dst=document.querySelector('#tracks .strip[data-id="3"] .wire-node-in .wire-arrow');
  const paths=document.querySelectorAll('#wireLayer path.wire-outgoing-line[data-from="5"][data-to="3"]');
  const vp=document.querySelector('#viewport'),svg=document.querySelector('#wireLayer');
  const main=document.querySelector('#tracks .strip[data-id="5"] .wire-main-fragment path.wire-main-jacket');
  const center=n=>{
    const b=n?.getBoundingClientRect();
    return b?.width&&b?.height?[b.x+b.width/2,b.y+b.height/2]:null;
  };
  const point=(p,d)=>{
    const v=p.getPointAtLength(d),m=p.getScreenCTM();
    if(!m)return null;
    const t=new DOMPoint(v.x,v.y).matrixTransform(m);
    return [t.x,t.y];
  };
  const near=(a,b,tol)=>!!a&&!!b&&a.every((v,i)=>Math.abs(v-b[i])<tol);
  const actual=[center(src),center(dst)];
  const p=paths[0],ends=paths.length===1?[point(p,0),point(p,p.getTotalLength())]:[];
  const arrival=dst?.closest('.wire-node-in')?.dataset.wireArrival;
  const mainEnds=main?[point(main,0),center(src)]:null;
  const viewBoxOK=!!svg&&Math.abs(svg.viewBox.baseVal.width-svg.getBoundingClientRect().width)<.01;
  const ok=!!vp?.getBoundingClientRect().width&&viewBoxOK&&paths.length===1&&
    near(ends[0],actual[0],.6)&&near(ends[1],actual[1],.6)&&arrival==='true'&&
    (!mainEnds||near(mainEnds[0],mainEnds[1],.65));
  return {ok,viewBoxOK,count:paths.length,ends,actual,arrival,mainEnds};
}"""


def assert_pinned(page, width):
    result=page.evaluate("""async ()=>{
      const sample=("""+PIN_SAMPLE+""");
      const started=performance.now();
      let consecutive=0,last=sample();
      while(performance.now()-started<500){
        await new Promise(resolve=>requestAnimationFrame(resolve));
        last=sample();
        consecutive=last.ok?consecutive+1:0;
        if(consecutive===2)return {...last,elapsedMs:performance.now()-started};
      }
      return {...last,ok:false,elapsedMs:performance.now()-started};
    }""")
    assert result["ok"], (width,"WIRE endpoints did not settle within 500ms",result)
    print("WIRE_GEOMETRY",width,round(result["elapsedMs"],2),"ms")


def main():
    with tempfile.TemporaryDirectory(prefix="arsonmix-caption-wire-") as td:
        dist = Path(td) / "dist"
        subprocess.run([sys.executable, str(ROOT / "scripts/build_pages.py"),
                        "--out", str(dist), "--sha", "caption-wire-resize",
                        "--branch", "native-caption"], cwd=ROOT,
                       text=True, capture_output=True, check=True)
        public = published_console(dist)
        with sync_playwright() as pw:
            browser = pw.chromium.launch(headless=True)
            page = browser.new_page(viewport={"width": 1680, "height": 900})
            errors = []
            page.on("pageerror", lambda error: errors.append(str(error)))
            page.goto(public.as_uri())
            page.locator('#tracks .strip[data-id="5"] .strip-identity-top').click()
            body = page.locator(".console-body")
            if "collapsed-send" in (body.get_attribute("class") or ""):
                page.locator('.section-rail [data-section="send"]').click()

            src = page.locator('#tracks .strip[data-id="5"] .wire-node-out .wire-pin')
            dst = page.locator('#tracks .strip[data-id="3"] .wire-node-in .wire-arrow')
            x0, y0 = center(src)
            x1, y1 = center(dst)
            page.mouse.move(x0, y0)
            page.mouse.down()
            page.mouse.move((x0+x1)/2, y0+52, steps=7)
            page.mouse.move(x1, y1, steps=7)
            page.mouse.up()
            page.mouse.move(x0, y0-65)
            page.wait_for_function("""()=>!!document.querySelector(
                '#wireLayer path.wire-outgoing-line[data-from="5"][data-to="3"]')""")
            # Exercise both within-bank resize and actual bank-capacity change.
            for width, height in ((1680, 900), (1366, 900), (1920, 1080),
                                  (1280, 760), (1680, 820)):
                page.set_viewport_size({"width": width, "height": height})
                assert_pinned(page, width)
                page.screenshot(path=f"wire-geometry-{width}-{height}.png")

            # Same viewport dimensions but different rendered SVG origin:
            # reproduce compositor/border/scroll offset independently of resize.
            page.locator("#wireLayer").evaluate("el=>el.style.transform='translate(7px, 3px)'")
            page.evaluate("()=>window.dispatchEvent(new Event('resize'))")
            assert_pinned(page, "overlay translated")
            page.locator("#wireLayer").evaluate("el=>el.style.transform=''")
            page.evaluate("()=>window.dispatchEvent(new Event('resize'))")
            assert_pinned(page, "overlay restored")
            page.locator('.section-rail [data-section="send"]').click()
            page.wait_for_function("()=>!document.querySelector('#wireLayer path.wire-outgoing-line')")
            page.locator('.section-rail [data-section="send"]').click()
            page.wait_for_function("()=>!!document.querySelector('#wireLayer path.wire-outgoing-line')")
            assert_pinned(page, "WIRE re-expanded")
            page.screenshot(path="wire-geometry-reexpanded.png")

            # Changing a row above WIRE can move its jacks without changing
            # their size. No explicit resize event is sent in this case.
            route_row = page.locator('#tracks .strip[data-id="5"] .route-section')
            _, before_row_change = center(src)
            route_row.evaluate("""el=>{
              el.style.setProperty('min-height',(el.offsetHeight+20)+'px','important');
            }""")
            _, after_row_change = center(src)
            assert after_row_change > before_row_change + 10
            assert_pinned(page, "routing row expanded")
            route_row.evaluate("el=>el.style.removeProperty('min-height')")
            assert_pinned(page, "routing row restored")

            # Exercise a real CSS zoom change without assuming a viewport origin.
            page.locator("html").evaluate("el=>el.style.zoom='1.10'")
            page.evaluate("()=>window.dispatchEvent(new Event('resize'))")
            assert_pinned(page, "zoom 110%")
            page.screenshot(path="wire-geometry-zoom110.png")
            page.locator("html").evaluate("el=>el.style.zoom=''")
            page.evaluate("()=>window.dispatchEvent(new Event('resize'))")
            assert_pinned(page, "zoom restored")

            # Start an OUT gesture, then force a bank remount via narrow resize.
            # The pointer-capture owner gets detached; the gesture must be
            # cancelled fail-closed, not turned into an unintended route.
            before = page.locator('#tracks .strip[data-id="2"] .wire-node-in').get_attribute(
                "data-wire-arrival")
            loose = page.locator('#tracks .strip[data-id="6"] .wire-node-out .wire-pin')
            x, y = center(loose)
            page.mouse.move(x, y)
            page.mouse.down()
            page.mouse.move(x+35, y+32, steps=5)
            assert "wire-dragging" in (body.get_attribute("class") or ""), (
                "test never activated a cable drag")
            prior_capacity = page.evaluate("""()=>Number(document.querySelector('.console-body')
                ?.style.getPropertyValue('--bank-capacity'))""")
            assert prior_capacity >= 7, ("test needs an expanded bank", prior_capacity)
            page.set_viewport_size({"width": 1200, "height": 760})
            page.wait_for_function("""prior => {
                const root=document.querySelector('.console-body');
                const next=Number(root?.style.getPropertyValue('--bank-capacity'));
                return next>0&&next<prior;
            }""", arg=prior_capacity)
            page.mouse.up()
            assert "wire-dragging" not in (body.get_attribute("class") or ""), (
                "orphaned WIRE drag after remount")
            assert page.locator('#wireLayer path.wire-drag-line').count() == 0, (
                "stale cable survived structural resize")
            after = page.locator('#tracks .strip[data-id="2"] .wire-node-in').get_attribute(
                "data-wire-arrival")
            assert before == after, ("resize unexpectedly connected CH06 to CH02", before, after)
            assert not errors, ("JavaScript errors during restore/resize", errors)
            page.close()
            browser.close()
    print("PASS desktop WIRE: pin-accurate resize, safe bank remount, no phantom route")


if __name__ == "__main__":
    main()
