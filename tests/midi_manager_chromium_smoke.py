# SPDX-License-Identifier: AGPL-3.0-only
"""Fast isolated UI fixture smoke. Never represents native/hardware admission."""
from pathlib import Path
import shutil
from playwright.sync_api import sync_playwright, expect
root=Path(__file__).resolve().parents[1]
output=root/"midi-visual-evidence"
output.mkdir(exist_ok=True)
with sync_playwright() as p:
    exe=shutil.which("google-chrome") or shutil.which("chromium") or shutil.which("google-chrome-stable")
    opts={"headless": True}
    if exe:
        opts["executable_path"]=exe
    browser=p.chromium.launch(**opts)
    for width,height,dpr in [(1024,640,1),(800,540,1.5),(390,600,2)]:
        page=browser.new_page(viewport={"width":width,"height":height},device_scale_factor=dpr)
        errors=[]
        page.on("pageerror",lambda e: errors.append(str(e)))
        page.goto((root/"design-references/midi/index.html").as_uri())
        expect(page.get_by_role("button",name="Learn",exact=True)).to_be_disabled()
        page.get_by_role("button",name="Enable",exact=True).click()
        expect(page.get_by_text("Controller ready.")).to_be_visible()
        select=page.get_by_label("Mixer target")
        for target,button in [("11","Move Fader 1"),("12","Move Fader 2"),("13","Turn Knob 1"),("14","Press Button 1")]:
            select.select_option(target)
            page.get_by_role("button",name="Learn",exact=True).click()
            expect(page.get_by_text("Move the intended hardware control.")).to_be_visible()
            page.get_by_role("button",name=button,exact=True).click()
            expect(page.get_by_text("Mapping accepted by simulated host.")).to_be_visible()
        panel=page.locator(".am-midi-panel")
        assert panel.evaluate("(el)=>getComputedStyle(el).backgroundColor")=="rgb(40, 43, 46)"
        assert "repeating-linear-gradient" in panel.evaluate("(el)=>getComputedStyle(el).backgroundImage")
        reset=page.get_by_role("button",name="Relearn",exact=True)
        assert "119, 126, 131" in reset.evaluate("(el)=>getComputedStyle(el).backgroundImage") or reset.is_disabled()
        assert page.get_by_role("button",name="Enabled",exact=True).evaluate("(el)=>getComputedStyle(el).opacity")=="1"
        assert page.get_by_role("button",name="Learn",exact=True).evaluate("(el)=>el.classList.contains('native-btn')")
        assert page.locator(".am-midi-head").evaluate("(el)=>el.getBoundingClientRect().height")==34
        rows=page.locator(".am-midi-table tbody tr")
        expect(rows).to_have_count(4)
        page.get_by_label("Find mapping").fill("music")
        expect(rows).to_have_count(1)
        page.get_by_label("Find mapping").fill("")
        expect(rows).to_have_count(4)
        rows.first.click()
        expect(page.get_by_role("button",name="Relearn",exact=True)).to_be_enabled()
        assert "119, 126, 131" in reset.evaluate("(el)=>getComputedStyle(el).backgroundImage")
        page.screenshot(path=str(output/f"manager-{width}-{dpr}.png"))
        panel.screenshot(path=str(output/f"floating-panel-{width}-{dpr}.png"))
        page.get_by_role("button",name="Disconnect / reconnect").click()
        expect(page.get_by_text("Fixture controller disconnected.")).to_be_visible()
        expect(page.locator(".am-midi-table td[data-state=Disconnected]")).to_have_count(4)
        page.get_by_role("button",name="Disconnect / reconnect").click()
        expect(page.locator(".am-midi-table td[data-state='Waiting for pickup']")).to_have_count(3)
        page.get_by_label("Mixer target").select_option("11")
        page.get_by_role("button",name="Learn",exact=True).click()
        page.get_by_role("button",name="Move Fader 2").click()
        expect(page.get_by_text("Mapping conflict.",exact=False)).to_be_visible()
        page.locator(".am-midi-panel").press("Escape")
        expect(page.get_by_text("Learning cancelled.")).to_be_visible()
        expect(rows).to_have_count(4)
        assert page.locator(".am-midi-panel").evaluate("(el)=>el.scrollWidth<=el.clientWidth+1")
        assert not errors, errors
        page.close()
    browser.close()
print("Isolated MIDI manager Chromium smoke PASS (3 viewport/DPI cases)")
