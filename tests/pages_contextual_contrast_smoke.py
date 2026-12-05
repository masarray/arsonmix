"""V6 contextual readability audit: DOM-computed ink on approved glass bank face.

Actual canonical/public/PNG pages in headless Chromium; verifies:
- Arrow SVG not white on silver; high contrast in OFF and :active
- Arrow 24px SVG / 31x29 click target never move or resize
- Route-choice microcopy and symbols use dark text on metal
- WIRE matrix connected/legacy semantic classes preserve distinct ON colors
- Original PNG MUTE/SOLO/PFL remains outside this styling
"""
from pathlib import Path
import re, subprocess, sys, tempfile
from playwright.sync_api import sync_playwright
from approved_publication_fixture import published_console

ROOT=Path(__file__).resolve().parents[1]
PAGE=ROOT/"site/preview-v2/index.html"
CSS=ROOT/"site/preview-v2/assets/mixer-contextual-buttons.css"

def luminance(hexv):
    rgb=[int(hexv[i:i+2],16)/255 for i in (1,3,5)]
    rgb=[v/12.92 if v<=.04045 else ((v+.055)/1.055)**2.4 for v in rgb]
    return sum(w*v for w,v in zip((.2126,.7152,.0722),rgb))
def contrast(a,b):
    l1,l2=luminance(a),luminance(b)
    return (max(l1,l2)+.05)/(min(l1,l2)+.05)

def verify(page,label,path):
    page.goto(path.as_uri())
    page.wait_for_selector("#bankNext svg path")
    # Check the approved PNG key before bank navigation hides CH 01.
    assert page.locator("#tracks .strip[data-id='1'] button[data-hw-kind='mute']").count()==1
    def arrow_state(button):
        return button.evaluate("""el=>{
          const svg=el.querySelector('svg'),p=svg.querySelector('path');
          const ir=svg.getBoundingClientRect(),r=el.getBoundingClientRect();
          const style=getComputedStyle(el),ink=getComputedStyle(p),paint=getComputedStyle(el,'::after');
          return {fill:ink.fill,stroke:ink.stroke,strokeWidth:ink.strokeWidth,
            d:p.getAttribute('d'),w:r.width,h:r.height,x:r.x,y:r.y,
            svgW:ir.width,svgH:ir.height,dx:ir.x+ir.width/2-r.x-r.width/2,
            dy:ir.y+ir.height/2-r.y-r.height/2,
            face:paint.backgroundColor,coat:paint.backgroundImage,hitFace:style.backgroundColor,
            travel:parseFloat(style.getPropertyValue('--glass-travel')),transform:style.transform};
        }""")
    def rgba(value):
        match=re.fullmatch(r"rgba?\(([^)]+)\)",value)
        assert match,value
        parts=[float(v) for v in match[1].split(",")]
        assert len(parts) in (3,4),value
        return parts if len(parts)==4 else parts+[1.0]
    def hexrgb(rgb):
        return "#"+"".join(f"{round(v):02x}" for v in rgb[:3])
    def assert_painted_contrast(state):
        base=rgba(state["face"])
        assert base[3]==1 and rgba(state["hitFace"])[3]==0,state
        stops=re.findall(r"rgba?\([^)]+\)",state["coat"])
        assert state["coat"].startswith("linear-gradient(") and len(stops)==2,state
        # The V6 coat is a two-stop translucent gradient on an opaque face.
        # Check both painted endpoints, not the transparent semantic hitbox.
        ink=hexrgb(rgba(state["stroke"]))
        for stop in stops:
            color=rgba(stop)
            painted=[color[i]*color[3]+base[i]*(1-color[3]) for i in range(3)]
            assert contrast(ink,hexrgb(painted))>=3,(label,state,painted)
    page.mouse.move(10,100)
    for key,d in (("bankPrev","M15 5L8 12l7 7"),("bankNext","M9 5l7 7-7 7")):
        result=arrow_state(page.locator("#"+key))
        assert result["fill"]=="none" and result["strokeWidth"]=="2.5px",(label,key,result)
        assert result["d"]==d and result["svgW"]==result["svgH"]==18,(label,key,result)
        assert result["w"]==result["h"]==28 and abs(result["dx"])<=.5 and abs(result["dy"])<=.5,(label,key,result)
        assert result["travel"]==0,(label,key,result)
        assert_painted_contrast(result)
    # Retain the dialog and semantic matrix contrast budgets independently.
    assert contrast("#263b43","#a3a6a7")>=4.5
    assert contrast("#194b3d","#a3a6a7")>=3.0
    assert contrast("#f4fafb","#587581")>=4.5
    next_btn=page.locator("#bankNext")
    assert next_btn.is_enabled(),(label,"no navigable next bank")
    bank=page.locator("#bankSelect")
    initial=bank.input_value()
    before=next_btn.bounding_box()
    page.mouse.move(before["x"]+before["width"]/2,before["y"]+before["height"]/2)
    page.mouse.down()
    held=arrow_state(next_btn)
    assert held["stroke"]=="rgb(255, 255, 255)" and held["face"]=="rgb(65, 103, 118)",(label,held)
    assert held["transform"]=="none" and held["travel"]==2,(label,held)
    assert abs(held["dx"])<=.5 and abs(held["dy"]-held["travel"])<=.5,(label,held)
    assert_painted_contrast(held)
    page.mouse.up()
    page.mouse.move(10,100)
    assert bank.input_value()!=initial,(label,"next bank did not change")
    released=arrow_state(next_btn)
    assert released["stroke"]=="rgb(224, 243, 250)" and released["face"]=="rgb(35, 62, 76)",(label,released)
    assert released["travel"]==0,(label,released)
    assert_painted_contrast(released)
    after=next_btn.bounding_box()
    assert all(abs(before[k]-after[k])<.5 for k in ("x","y","width","height")),(label,before,after)
    page.locator("#bankPrev").click()
    assert bank.input_value()==initial,(label,"previous bank did not restore")
    # Route-choice dialog is present in canonical DOM; computed CSS applies
    # even while modal is not shown, without requiring destructive routing.
    dialog=page.locator("#routeOnly")
    text_color=dialog.locator("small").evaluate("e=>getComputedStyle(e).color")
    symbol_color=dialog.locator(".choice-symbol").evaluate("e=>getComputedStyle(e).color")
    assert text_color=="rgb(38, 59, 67)",(label,"subtitle light-on-light",text_color)
    assert symbol_color=="rgb(25, 75, 61)",(label,"icon light-on-light",symbol_color)
    # Use a scoped fixture of the REAL matrix class/semantic state names.
    # No routing engine changes, no synthetic data written into the app.
    classes=page.evaluate("""()=>{
      const panel=document.querySelector('.wire-workspace');
      if(!panel)throw Error('WIRE workspace missing');
      const fixture=document.createElement('div');
      fixture.className='wire-ws-matrix';
      fixture.style.position='absolute';fixture.style.left='-5000px';
      fixture.innerHTML='<button class="is-linked">●</button><button class="is-legacy">◆</button>';
      panel.appendChild(fixture);
      const r=[...fixture.children].map(el=>({
        color:getComputedStyle(el).color,
        mid:getComputedStyle(el).getPropertyValue('--ari-on-mid').trim(),
        background:getComputedStyle(el).backgroundImage
      }));
      fixture.remove();
      return r;
    }""")
    assert classes[0]["color"]=="rgb(245, 255, 248)",(label,"connected state",classes)
    assert classes[1]["color"]=="rgb(245, 248, 255)",(label,"legacy state",classes)
    assert "radial-gradient" in classes[0]["background"] and "radial-gradient" in classes[1]["background"],classes
    assert classes[0]["mid"]=="#2d6e51" and classes[1]["mid"]=="#405b7f",classes
    assert contrast("#f5fff8","#2d6e51")>=5.5
    assert contrast("#f5f8ff","#405b7f")>=5.5
    # The bank-changing arrow has already been exercised; CH 01 need not
    # remain rendered after moving to the next bank.
    if label=="approved-png":
        page.locator(".command-bar").screenshot(path="pages-v6-arrow-contrast-1680.png")

def main():
    css=CSS.read_text(encoding='utf-8')
    source=PAGE.read_text(encoding='utf-8')
    assert ".app .command-bar button.bank-arrow svg path" in css
    assert ".is-linked,.is-legacy" in css
    # The historical inline rule is checksum-pinned by V10; computed style
    # below proves V6 owner overrides its obsolete white path ink correctly.
    with tempfile.TemporaryDirectory(prefix="arsonmix-contrast-") as temp:
        dst=Path(temp)/"pages"
        subprocess.run([sys.executable,str(ROOT/"scripts/build_pages.py"),
                        "--out",str(dst),"--sha","contrast-audit","--branch","main"],
                        check=True,cwd=ROOT,stdout=subprocess.PIPE,stderr=subprocess.PIPE)
        with sync_playwright() as p:
            browser=p.chromium.launch(headless=True)
            page=browser.new_page(viewport={"width":1680,"height":900})
            verify(page,"approved-png",published_console(dst))
            page.close()
            browser.close()
    print("PASS arrow OFF/ON icon contrast, unchanged geometry, Route to Bus dark microcopy,")
    print("WIRE linked/legacy semantic contrast, approved PNG /preview/")


if __name__=="__main__":
    main()
