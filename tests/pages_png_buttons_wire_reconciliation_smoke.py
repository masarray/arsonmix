"""Approved PNG buttons follow the latest *published* WIRE console without drift.

Checks generated GitHub Pages, not an obsolete copied HTML snapshot. WIRE
source, structure, CSS, JavaScript and knob mask must remain exactly identical
to the canonical source; the physical MUTE/SOLO/PFL renderer uses the approved PNG artwork.
This is reference GUI evidence, never proof of native Windows PCM.
"""
import hashlib
import json
import struct
import subprocess
import sys
import tempfile
from pathlib import Path
from playwright.sync_api import sync_playwright
from approved_publication_fixture import published_console
from operator_wire_menu import open_wire_config

ROOT=Path(__file__).resolve().parents[1]
REFERENCE=ROOT/"site/preview-v2"
OWNER=ROOT/"site/preview-buttons/assets"
SPECIAL=("mixer-control-keys.css","mixer-control-keys.js")
SPRITE="mixer-keys-thin-flat-v9-approved-off-shadow-57x30.png"


def verify_bundle(dist):
    generated=dist/"preview"
    entry=(dist/"preview/index.html").read_text(encoding="utf-8")
    assert "<iframe" not in entry, "Only one direct public preview GUI is allowed"
    assert (dist/"preview-buttons/index.html").is_file(), "Legacy button URL must redirect"
    original=(REFERENCE/"index.html").read_text(encoding="utf-8")
    html=(generated/"index.html").read_text(encoding="utf-8")
    meta=json.loads((generated/"build.json").read_text(encoding="utf-8"))
    assert meta["kind"]=="APPROVED_SINGLE_GUI"
    assert meta["live_audio"] is False
    assert meta["wire_source_sha256"]==hashlib.sha256(original.encode()).hexdigest()
    assert "url=../preview/" in (dist/"preview-v2/index.html").read_text(encoding="utf-8")
    assert "url=../preview/" in (dist/"preview-buttons/index.html").read_text(encoding="utf-8")
    assert 'http-equiv="refresh"' in (dist/"preview/mixer.html").read_text(encoding="utf-8")

    # The shipped page uses the current authoritative-FX transformation and
    # one compiled CSS bundle. The independent gate reconstructs/compares ALL
    # generated HTML and owner CSS bytes, including approved PNG revisions.
    assert published_console(dist)==generated/"index.html"
    for name in SPECIAL:
        expected=hashlib.sha256((OWNER/name).read_bytes()).hexdigest()[:16]
        assert meta["button_css_js_revisions"][name]==expected,name
        assert (generated/"assets"/name).read_bytes()==(OWNER/name).read_bytes(),name
    canonical={f.name for f in (REFERENCE/"assets").iterdir() if f.is_file()}
    published={f.name for f in (generated/"assets").iterdir() if f.is_file()}
    # The approved app branding now adds exactly three favicon resources to
    # the compiled /preview/ folder. Keep the asset set strict and verify
    # byte identity against this build's generated public root, not unrelated
    # developer-local files or an older locked GUI reference.
    favicons={"favicon.ico","favicon-16x16.png","favicon-32x32.png"}
    wordmark="aurora-wordmark-chromium.png"
    expected=canonical|{wordmark,SPRITE,"mixer-keys-thin-flat-v9-pfl-font-matched-57x30.png","arsonmix-approved-runtime.css"}|favicons
    assert published==expected,("asset set drift",published^expected)
    assert (generated/"assets"/wordmark).read_bytes()==(ROOT/"assets/startup"/wordmark).read_bytes()
    for name in favicons:
        assert (generated/"assets"/name).read_bytes()==(dist/name).read_bytes(),name
    for name in canonical-set(SPECIAL):
        # Compiled CSS is checked byte-for-byte by published_console above.
        # Uncompiled JS/SVG/font/artwork assets must remain exact source bytes.
        if not name.endswith(".css"):
            assert (generated/"assets"/name).read_bytes()==(REFERENCE/"assets"/name).read_bytes(),name

    png=(generated/"assets"/SPRITE).read_bytes()
    assert png[:8]==bytes.fromhex("89504e470d0a1a0a")
    assert struct.unpack(">II",png[16:24])==(228,90)
    assert png[25] in (3,6),"Sprite must preserve transparent alpha (palette tRNS or RGBA)"
    if png[25]==3: assert b"tRNS" in png,"Palette sprite must preserve transparency"
    assert "background-size:400% 300%" in (OWNER/SPECIAL[0]).read_text()
    assert "aria-pressed=\"true\"" in (OWNER/SPECIAL[0]).read_text()
    return generated


def verify_browser(dist):
    html=dist/"preview/index.html"
    with sync_playwright() as p:
        browser=p.chromium.launch(headless=True)
        # Public /preview/ is the user-facing route, not a separate PNG demo.
        entry=browser.new_page(viewport={"width":1680,"height":900})
        entry.goto((dist/"preview/index.html").as_uri())
        entry.locator('#tracks .strip[data-id="1"] .mx-hw-row').wait_for(timeout=15000)
        key=entry.locator('#tracks .strip[data-id="1"] button[data-hw-kind="mute"]')
        assert SPRITE in key.evaluate("el=>getComputedStyle(el,'::before').backgroundImage"), "Public /preview/ did not load approved PNG"
        assert entry.locator("#wireLayer").count()==1, "Public /preview/ lost canonical WIRE"
        state=key.get_attribute("aria-pressed")
        key.click()
        assert key.get_attribute("aria-pressed")!=state, "Public /preview/ MUTE latch failed"
        entry.close()
        for width in (1366,1680,1920):
            page=browser.new_page(viewport={"width":width,"height":900})
            errors=[]
            page.on("pageerror",lambda e:errors.append(str(e)))
            page.goto(html.as_uri())
            page.wait_for_selector('#tracks .strip[data-id="1"] .mx-hw-row')
            row=page.locator('#tracks .strip[data-id="1"] .mx-hw-row')
            keys=row.locator('button.mx-hw-key')
            assert keys.count()==3
            assert row.locator('button[data-hw-kind="cue"]').count()==0
            assert page.locator("#wireLayer").count()==1
            assert page.locator('#tracks .strip[data-id="3"] .wire-node-in').count()==1
            assert page.locator('#tracks .strip[data-id="5"] .wire-node-out').count()==1
            assert page.locator(".mx-hw-face,.mx-mute-face").count()==0

            def states():
                return keys.evaluate_all("""nodes=>nodes.map(b=>{
                    const r=b.getBoundingClientRect(),s=getComputedStyle(b),
                          face=getComputedStyle(b,'::before');
                    return {action:b.dataset.action,kind:b.dataset.hwKind,
                      state:b.getAttribute('aria-pressed'),
                      x:r.x,y:r.y,w:r.width,h:r.height,
                      faceW:parseFloat(face.width),faceH:parseFloat(face.height),
                      bg:face.backgroundImage,pos:face.backgroundPosition,
                      body:s.backgroundColor,shadow:s.boxShadow,transform:s.transform,
                      faceTransform:face.transform};
                })""")

            off=states()
            assert [b["action"] for b in off]==["mute","solo","cue"],off
            assert [b["kind"] for b in off]==["mute","solo","pfl"],off
            assert [b["pos"] for b in off[:2]]==["0% 50%","0% 100%"],off
            assert off[2]["pos"]=="0% 0%",off
            assert row.locator('[data-hw-kind="tap"]').count()==0
            assert page.locator("#clearCue").is_hidden()
            assert page.locator("#master .strip.master .mx-hw-row button").count()==2
            for b in off:
                asset="mixer-keys-thin-flat-v9-pfl-font-matched-57x30.png" if b["kind"]=="pfl" else SPRITE
                assert asset in b["bg"],b
                assert b["body"]=="rgba(0, 0, 0, 0)" and b["shadow"]=="none",b
                assert b["transform"]=="none",b
                assert abs(b["h"]-29)<.3,b
                assert abs(b["faceW"]/b["faceH"]-57/30)<.02,b
            for i in range(3): keys.nth(i).click()
            on=states()
            assert [b["state"] for b in on]==["true","true","true"],on
            assert all(abs(float(b["pos"].split("%")[0])-33.333333)<.05 for b in on[:2]),on
            assert on[2]["pos"]=="100% 0%",on
            for a,b in zip(off,on):
                assert all(abs(a[k]-b[k])<.1 for k in ("x","y","w","h","faceW","faceH")),(a,b)
            # PFL stays in MAIN MIX on every ordinary audio/bus/FX strip.
            assert page.locator('#tracks .strip[data-id="1"] [data-hw-kind="pfl"]').count()==1
            keys.nth(2).click()
            assert keys.nth(2).get_attribute("aria-pressed")=="false"
            # Existing WIRE remains operable, and owns PRE/POST per edge.
            body=page.locator(".console-body")
            if body.evaluate("el=>el.classList.contains('collapsed-send')"):
                page.locator('.section-rail [data-section="send"]').click()
            assert page.locator('#tracks .strip[data-id="5"] .wire-node-out').is_visible()
            assert page.locator('#tracks .strip[data-id="3"] .wire-node-in').is_visible()
            if width==1680:
                page.locator('#tracks .strip[data-id="1"] .wire-node-out').click()
                page.locator('#tracks .strip[data-id="3"] .wire-node-in').click()
                open_wire_config(page)
                assert page.locator("#wireConfigWindow").is_visible()
                page.locator("#wireMode").select_option("split")
                page.locator("#wireConfigClose").click()
                page.locator('#tracks .strip[data-id="1"] .wire-node-out').click()
                page.locator('#tracks .strip[data-id="4"] .wire-node-in').click()
                assert page.locator('#tracks .strip[data-id="1"] [data-hw-kind="pfl"]').count()==1
                assert page.locator('[data-hw-kind="tap"]').count()==0
                page.locator("#sofToggle").click()
                assert page.locator('#tracks .strip[data-id="1"] [data-hw-kind="pfl"]').count()==1
                page.locator("#sofToggle").click()
                page.screenshot(path="png-buttons-reconciled-wire-1680.png")
            assert not errors,(width,errors)
            page.close()
        browser.close()


def main():
    with tempfile.TemporaryDirectory(prefix="arsonmix-png-wire-") as tmp:
        dist=Path(tmp)/"site"
        subprocess.run([sys.executable,str(ROOT/"scripts/build_pages.py"),
            "--out",str(dist),"--sha","png-wire-test","--branch","pr-qa"],
            cwd=ROOT,check=True,capture_output=True,text=True)
        verify_bundle(dist)
        verify_browser(dist)
    print("PASS: v9 mixer MAIN/SOF MUTE-SOLO-PFL PNG, no MASTER PFL, preserved WIRE")

if __name__=="__main__":
    main()
