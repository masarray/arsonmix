#!/usr/bin/env python3
"""Native-only desktop toolbar: real assembled WebView DOM, no DSP simulation.

Verify breathing room, semantic group separators, no overlapped controls and
the original file/menu actions at ordinary and minimum Windows widths.
"""
import base64
import math
import importlib.util
import tempfile
from pathlib import Path

from playwright.sync_api import sync_playwright
from native_event_fixture import NATIVE_EVENTS

ROOT = Path(__file__).resolve().parents[1]


def assert_ribbon_seam(page, width, *, check_pixels=False, evidence_suffix=""):
    # Test the painted SVG and its summary, not just the details wrapper.
    geometry = page.evaluate("""()=>{
      const box=el=>{const r=el.getBoundingClientRect();
        return {x:r.x,y:r.y,right:r.right,bottom:r.bottom,w:r.width,h:r.height};};
      const menu=document.querySelector('#moreTools>summary');
      const tab=document.querySelector('#ribbon-tab-mixer');
      const nav=document.querySelector('.armix-ribbon-nav');
      return {menu:box(menu),face:box(menu.querySelector('.armix-ribbon-menu-shape')),
        tab:box(tab),tabFace:box(tab.querySelector('svg')),nav:box(nav),
        rail:parseFloat(getComputedStyle(nav).borderBottomWidth),
        max:getComputedStyle(menu).maxHeight,
        transform:getComputedStyle(menu).transform};
    }""")
    m, f, t, tf, n = (geometry[key] for key in ("menu","face","tab","tabFace","nav"))
    assert geometry["max"]=="32px" and geometry["transform"]=="none", (width, geometry)
    assert all(abs(r["h"]-32)<0.1 for r in (m,f,t,tf)), (width, geometry)
    assert max(r["y"] for r in (m,f,t,tf))-min(r["y"] for r in (m,f,t,tf))<0.25, (width, geometry)
    assert all(abs(r["bottom"]-(n["bottom"]-geometry["rail"]))<0.25 for r in (m,f,t,tf)), (width, geometry)
    assert abs(m["right"]-t["x"]-22)<0.25, (width, geometry)
    assert abs(n["x"])<.25 and abs(n["y"])<.25 and abs(n["right"]-width)<.25, (width, geometry)
    assert abs(m["x"]-n["x"])<.25 and abs(m["y"]-n["y"])<.25, (width, geometry)
    if check_pixels:
        # Sample inside the lower diagonal where menu overlaps active Mixer.
        # Before correction the overlap sample was cyan, not dark like the menu.
        x0=math.floor(m["x"])
        y0=math.floor(m["y"])
        clip={"x":x0,"y":y0,"width":math.ceil(t["right"])-x0,
              "height":math.ceil(t["bottom"])-y0}
        png=page.screenshot(clip=clip,scale="css")
        samples=page.evaluate("""async ({png,points})=>{
          const im=new Image();im.src='data:image/png;base64,'+png;await im.decode();
          const c=document.createElement('canvas');c.width=im.width;c.height=im.height;
          const ctx=c.getContext('2d');ctx.drawImage(im,0,0);
          return points.map(([x,y])=>Array.from(ctx.getImageData(x,y,1,1).data).slice(0,3));
        }""",{"png":base64.b64encode(png).decode("ascii"),"points":[
          [math.floor(m["x"]+45)-x0,math.floor(m["bottom"])-2-y0],
          [math.floor(m["right"]-12)-x0,math.floor(m["bottom"])-2-y0],
          [math.floor(t["x"]+45)-x0,math.floor(t["bottom"])-2-y0]]})
        left,seam,active=samples
        distance=lambda a,b:sum(abs(x-y) for x,y in zip(a,b))
        assert distance(left,seam)<=18 and distance(seam,active)>=45,(width,geometry,samples)
        Path(f"operator-ux-toolbar-seam-{width}{evidence_suffix}.png").write_bytes(png)

def assert_menu_color_role(page, workflow, opened):
    # Read the rendered SVG stop colors, not merely authored CSS tokens.
    # Native <details> remains the disclosure authority; one tab is selected.
    page.locator("#moreTools > summary img.armix-menu-wordmark").evaluate("e=>e.decode()")
    state=page.evaluate("""()=>{
      const menu=document.querySelector('#moreTools');
      const summary=menu.querySelector('summary');
      const selected=[...document.querySelectorAll('.armix-ribbon-tabs [aria-selected=true]')];
      const mark=summary.querySelector('img.armix-menu-wordmark');
      const stops=el=>[...el.querySelectorAll('stop')].map(s=>getComputedStyle(s).stopColor);
      return {open:menu.open,selected:selected.map(t=>t.id),
        menuColors:stops(summary),tabColors:selected.length===1?stops(selected[0]):[],
        label:getComputedStyle(summary).color,
        brand:mark ? {loaded:mark.complete && mark.naturalWidth>0 && mark.naturalHeight>0,
          src:mark.getAttribute('src'), decorative:mark.alt==='',
          width:mark.getBoundingClientRect().width,height:mark.getBoundingClientRect().height} : null,
        accessibleName:summary.getAttribute('aria-label'),
        closedGlyph:getComputedStyle(summary.querySelector('.armix-menu-icon-closed')).display,
        openGlyph:getComputedStyle(summary.querySelector('.armix-menu-icon-open')).display};
    }""")
    assert state["open"]==opened and state["selected"]==["ribbon-tab-"+workflow],state
    assert state["accessibleName"] == "ArSonMix application menu", state
    mark = state["brand"]
    assert mark and mark["loaded"] and mark["decorative"] and mark["src"] == "assets/aurora-wordmark-chromium.png", state
    assert mark["width"] > 0 and mark["height"] > 0, state
    # Approved Satin Gunmetal ribbon joins the active tab to the cyan rail.
    assert state["tabColors"]==["rgb(54, 184, 218)","rgb(32, 161, 195)","rgb(47, 169, 200)"],state
    assert state["menuColors"]!=state["tabColors"],state
    def rgb(color):
        return [int(v) for v in color.removeprefix("rgb(").removesuffix(")").split(",")]
    def luminance(color):
        channels=[v/255 for v in rgb(color)]
        return sum(w*(v/12.92 if v<=0.04045 else ((v+0.055)/1.055)**2.4)
                   for w,v in zip((.2126,.7152,.0722),channels))
    # Lock the approved copper palette for normal and hovered disclosure states.
    allowed = [[[89,72,59],[66,51,41],[48,37,31]],[[121,84,56],[91,61,43],[62,45,35]],[[149,91,52],[140,80,45],[96,52,31]],[[152,96,58],[144,84,47],[101,57,33]]]
    actual=[rgb(stop) for stop in state["menuColors"]]
    assert actual in allowed[2:4] if opened else actual in allowed[0:2],state
    for stop in state["menuColors"]:
        red,green,blue=rgb(stop)
        assert red>green>blue,("copper role lost",state)
        fg = state["label"]
        ratio=(max(luminance(fg),luminance(stop))+.05)/(min(luminance(fg),luminance(stop))+.05)
        assert ratio>=4.5,("menu caption ink contrast",ratio,state)
    assert (state["openGlyph"]!="none")==opened,state
    assert (state["closedGlyph"]!="none")== (not opened),state
    return state

def assert_command_glass(page, width):
    # Check actual composited CSS for visible mixer commands, including the
    # formerly transparent SOF/Plugins. No mocked toggle or synthetic click.
    page.mouse.move(10,100)
    selector=".command-bar.armix-ribbon > button.tool:not(.bank-arrow):not(#mixContext):not(#ribbonEmergency):visible"
    controls=page.locator(selector)
    # A front-coat pseudo-element would tint glyphs after painting the button.
    assert page.locator("#armix-ribbon-commands").evaluate(
        "e=>getComputedStyle(e,'::after').content==='none'"),"ribbon foreground film"
    assert controls.count()>=3,(width,controls.count())
    ids=controls.evaluate_all("nodes=>nodes.map(e=>e.id)")
    assert "sofToggle" in ids and "pluginsButton" in ids,(width,ids)
    # Owner-supplied puzzle glyph, not the old electrical plug. Decode the
    # computed mask URI so this tests the assembled native CSS, not source text.
    plugin=page.locator("#pluginsButton").evaluate("""e=>{
      const s=getComputedStyle(e,'::before');
      return {mask:decodeURIComponent(s.maskImage),w:s.width,h:s.height};
    }""")
    assert "M5,19H18V14.4" in plugin["mask"] and "H5Zm7.5-8.5Z" in plugin["mask"],plugin
    assert plugin["w"]==plugin["h"]=="16px",plugin
    for ident in ids:
        if not ident:
            continue
        key=page.locator("#"+ident)
        def paint():
            return key.evaluate(r"""e=>{
                const s=getComputedStyle(e),surface=getComputedStyle(e,'::after');
                // Actual rendered raw-text ranges and child glyph positions.
                const inkRects=[...e.childNodes].flatMap(n=>{
                    if(n.nodeType===Node.TEXT_NODE&&n.textContent.trim()){
                        const range=document.createRange();range.selectNodeContents(n);
                        return [range.getBoundingClientRect().y];
                    }
                    if(n.nodeType===Node.ELEMENT_NODE&&n.getClientRects().length)
                        return [n.getBoundingClientRect().y];
                    return [];
                });
                const face=surface.backgroundImage.split(/,\s*linear-gradient\(/)[0];
                const stops=face.match(/(?:rgba?|color)\([^()]*\)/g)||[];
                const canvas=document.createElement('canvas');
                canvas.width=canvas.height=1;
                const ctx=canvas.getContext('2d',{willReadFrequently:true});
                const luminance=color=>{
                    ctx.clearRect(0,0,1,1);ctx.fillStyle=color;ctx.fillRect(0,0,1,1);
                    const rgba=ctx.getImageData(0,0,1,1).data;
                    if(rgba[3]!==255) throw new Error('non-opaque crystal face: '+color);
                    const v=Array.from(rgba.slice(0,3),n=>{
                        n/=255;return n<=.04045?n/12.92:((n+.055)/1.055)**2.4;
                    });
                    return .2126*v[0]+.7152*v[1]+.0722*v[2];
                };
                const l=stops.map(luminance),ink=luminance(s.color);
                const min=Math.min(...l),max=Math.max(...l);
                return {face:surface.backgroundImage,base:s.backgroundColor,
                    travel:parseFloat(surface.top),inkRects,topPad:parseFloat(s.paddingTop),bottomPad:parseFloat(s.paddingBottom),
                    surfaceHeight:parseFloat(surface.height),surfacePointer:surface.pointerEvents,
                    stopCount:stops.length,span:max-min,
                    contrast:Math.min(...l.map(v=>(Math.max(v,ink)+.05)/(Math.min(v,ink)+.05))),
                    textShadow:s.textShadow,
                    active:e.matches('.active,[aria-pressed=true],[aria-expanded=true]'),
                    fxActive:e.id==='globalFxToggle'&&e.getAttribute('aria-pressed')==='true',
                    maskInk:getComputedStyle(e,'::before').maskImage==='none'?null:getComputedStyle(e,'::before').backgroundColor,
                    childInk:[...e.querySelectorAll('.global-fx-label,.global-fx-power-icon,svg')].map(n=>getComputedStyle(n).color),
                    shadow:surface.boxShadow,ink:s.color,radius:s.borderRadius,
                    h:e.getBoundingClientRect().height,
                    backdrop:s.backdropFilter,filter:s.filter,transition:s.transitionDuration,
                    animation:s.animationName,disabled:e.disabled};
            }""")
        def assert_lightweight(state):
            # Chromium computed style: two gradient layers and hard bevels.
            # Strip color functions before inspecting the shadow lengths.
            import re
            assert state["face"].count("linear-gradient(")==2,(width,ident,state)
            assert "radial-gradient" not in state["face"],(width,ident,state)
            assert state["stopCount"]==2 and state["span"]<=.001,(width,ident,"non-planar face",state)
            assert state["textShadow"]=="none",(width,ident,state)
            expected="rgb(115, 245, 173)" if state["fxActive"] else "rgb(100, 232, 255)" if state["active"] else "rgb(244, 250, 255)"
            assert state["ink"]==expected,(width,ident,"semantic ink lost",state)
            if state["maskInk"] is not None:
                assert state["maskInk"]==expected,(width,ident,"mask glyph ink",state)
            if state["active"]:
                assert all(v==expected for v in state["childInk"]),(width,ident,"child glyph/label ink",state)
            if not state["disabled"]:
                assert state["contrast"]>=4.5,(width,ident,"low text contrast",state)
            assert state["shadow"]!="none" and state["backdrop"]==state["filter"]=="none",(width,ident,state)
            assert state["animation"]=="none" and all(float(v.strip().removesuffix("s"))==0 for v in state["transition"].split(",")),(width,ident,state)
            outer_y=[]
            shadows=re.sub(r"(?:rgba?|color)\([^)]*\)","",state["shadow"]).split(",")
            assert len(shadows)<=5,(width,ident,"shadow layer budget",state)
            for shadow in shadows:
                lengths=re.findall(r"-?\d+(?:\.\d+)?px",shadow)
                assert len(lengths)>=3 and float(lengths[2][:-2])==0,(width,ident,state)
                if "inset" not in shadow:
                    outer_y.append(float(lengths[1][:-2]))
            depth=max(outer_y,default=0)
            if depth==3:
                assert sorted(outer_y)==[1,2,3],(width,ident,"missing layered sidewall",state)
                assert sum("inset" in shadow for shadow in shadows)==2,(width,ident,"missing crystal seal",state)
            return depth
        rest=paint()
        depth=assert_lightweight(rest)
        assert rest["h"] in (27,30) and rest["radius"]=="15px",(width,ident,"rounded crystal silhouette",rest)
        assert depth==(1 if rest["disabled"] else 3),(width,ident,"slab depth",rest)
        assert rest["travel"]==-1 and rest["surfacePointer"]=="none",(width,ident,rest)
        if rest["disabled"]:
            continue
        # Native browser readback of the three material states.
        before=key.bounding_box()
        key.hover()
        page.wait_for_function("""([id,shadow])=>getComputedStyle(document.getElementById(id),'::after').boxShadow!==shadow""",arg=[ident,rest["shadow"]])
        hover=paint()
        assert assert_lightweight(hover)==3,(width,ident,"hover depth",hover)
        assert hover["face"]!=rest["face"],(width,ident,"no optical hover feedback")
        page.mouse.down()
        page.wait_for_function("""([id,shadow])=>document.getElementById(id).matches(':active')&&getComputedStyle(document.getElementById(id),'::after').boxShadow!==shadow""",arg=[ident,hover["shadow"]])
        pressed=paint()
        assert assert_lightweight(pressed)==1,(width,ident,"pressed depth",pressed)
        assert pressed["face"]!=hover["face"],(width,ident,"no optical pressed feedback")
        assert rest["ink"]==hover["ink"]==pressed["ink"],(width,ident,"state ink flicker")
        assert key.bounding_box()==before,(width,ident,"glass interaction reflow")
        assert pressed["travel"]-hover["travel"]==2 and pressed["surfaceHeight"]==hover["surfaceHeight"],(width,ident,"surface travel",pressed)
        assert pressed["topPad"]-hover["topPad"]==2 and hover["bottomPad"]-pressed["bottomPad"]==2,(width,ident,"glyph travel padding",pressed)
        assert len(pressed["inkRects"])==len(hover["inkRects"]) and all(abs(a-b-2)<.51 for a,b in zip(pressed["inkRects"],hover["inkRects"])),(width,ident,"ink travel",hover,pressed)
        page.mouse.move(10,100)
        page.mouse.up()
        page.wait_for_function("""([id,shadow])=>getComputedStyle(document.getElementById(id),'::after').boxShadow===shadow""",arg=[ident,rest["shadow"]])
    if width==1366:
        page.screenshot(path="operator-ux-toolbar-liquid-glass-1366.png",clip={"x":0,"y":34,"width":width,"height":42})


def assert_dropdown_chevrons(page):
    # Test the assembled CSS and decoded vector, then measure painted pixels
    # in the arrow's isolated right-hand slot at the actual control height.
    controls=page.locator("#armix-ribbon-commands select.toolbar-select:visible, #armix-ribbon-commands select[data-audio-value=buffer]:visible")
    for key in controls.all():
        state=key.evaluate("""e=>{
            const s=getComputedStyle(e);
            return {id:e.id,appearance:s.appearance,positionX:s.backgroundPositionX,positionY:s.backgroundPositionY,
                    size:s.backgroundSize,origin:s.backgroundOrigin,
                    image:decodeURIComponent(s.backgroundImage),height:e.getBoundingClientRect().height};
        }""")
        assert state["appearance"]=="none" and state["positionX"]=="calc(100% - 8px)" and state["positionY"]=="50%",state
        assert state["size"]=="12px 12px" and state["origin"]=="padding-box",state
        assert "M3 4.5 6 7.5 9 4.5" in state["image"] and "stroke-width='1.5'" in state["image"],state
        png=key.screenshot(scale="css")
        pixels=key.evaluate("""async (e,png)=>{
            const im=new Image();im.src='data:image/png;base64,'+png;await im.decode();
            const c=document.createElement('canvas');c.width=im.width;c.height=im.height;
            const ctx=c.getContext('2d');ctx.drawImage(im,0,0);
            const d=ctx.getImageData(0,0,c.width,c.height).data;
            const s=getComputedStyle(e),right=c.width-parseFloat(s.borderRightWidth)-8;
            let lo=Infinity,hi=-Infinity,n=0;
            for(let y=4;y<c.height-4;y++)for(let x=Math.max(0,Math.floor(right-11));x<right-1;x++){
                const k=(y*c.width+x)*4;
                if(Math.abs(d[k]-157)+Math.abs(d[k+1]-181)+Math.abs(d[k+2]-194)<95){
                    lo=Math.min(lo,y+.5);hi=Math.max(hi,y+.5);n++;
                }
            }
            return {n,dy:n?(lo+hi)/2-c.height/2:null};
        }""",base64.b64encode(png).decode("ascii"))
        # Disabled buffer can be dimmed by native appearance rules: vector
        # geometry is still verified above; pixel gate applies to enabled keys.
        if key.is_enabled():
            assert pixels["n"]>=4 and abs(pixels["dy"])<=1,(state,pixels)


def assert_bank_arrows(page, *, pixels=False, expected_disabled=None):
    """Validate actual CSS cascade and painted vector, including disabled state."""
    page.mouse.move(10, 100)
    data = page.evaluate("""()=>{
      return ['bankPrev','bankNext'].map(id=>{
        const e=document.getElementById(id),svg=e.querySelector('svg'),p=svg.querySelector('path');
        const a=e.getBoundingClientRect(),b=svg.getBoundingClientRect(),g=p.getBBox();
        const s=getComputedStyle(e),v=getComputedStyle(svg),ink=getComputedStyle(p),face=getComputedStyle(e,'::after');
        return {id,disabled:e.disabled,w:a.width,h:a.height,x:a.x,y:a.y,
          dx:b.x+b.width/2-a.x-a.width/2,dy:b.y+b.height/2-a.y-a.height/2,
          svgW:b.width,svgH:b.height,path:g.width+'x'+g.height,d:p.getAttribute('d'),
          bg:face.backgroundColor,border:face.borderTopColor,stroke:ink.stroke,fill:ink.fill,
          surfaceY:parseFloat(face.top),surfacePointer:face.pointerEvents,
          opacity:s.opacity,svgOpacity:v.opacity,pathOpacity:ink.opacity,strokeWidth:ink.strokeWidth};
      });
    }""")
    def rgb(s):
        return tuple(int(v) for v in s.removeprefix("rgb(").removesuffix(")").split(","))
    def luminance(c):
        v=[n/255 for n in c]
        return sum(w*(x/12.92 if x<=.04045 else ((x+.055)/1.055)**2.4)
                   for w,x in zip((.2126,.7152,.0722),v))
    for i,a in enumerate(data):
        assert a["w"]==a["h"]==28 and a["svgW"]==a["svgH"]==18,a
        assert abs(a["dx"])<=.5 and abs(a["dy"])<=.5,a
        assert a["surfaceY"]==-1 and a["surfacePointer"]=="none",a
        assert a["path"]=="7x14" and a["d"]==["M15 5L8 12l7 7","M9 5l7 7-7 7"][i],a
        assert a["fill"]=="none" and a["strokeWidth"]=="2.5px",a
        assert a["opacity"]==a["svgOpacity"]==a["pathOpacity"]=="1",a
        if expected_disabled is not None:
            assert a["disabled"]==expected_disabled,a
        ink,bg=rgb(a["stroke"]),rgb(a["bg"])
        assert (luminance(ink)+.05)/(luminance(bg)+.05)>=3,a
        if pixels:
            # Actual rendered pixels in the center, not merely a nonempty SVG.
            png=page.locator("#"+a["id"]).screenshot(scale="css")
            count=page.evaluate("""async ({png,ink})=>{
              const im=new Image();im.src='data:image/png;base64,'+png;await im.decode();
              const c=document.createElement('canvas');c.width=im.width;c.height=im.height;
              const ctx=c.getContext('2d');ctx.drawImage(im,0,0);
              const d=ctx.getImageData(5,5,c.width-10,c.height-10).data;
              let n=0;for(let i=0;i<d.length;i+=4)
                if(Math.abs(d[i]-ink[0])+Math.abs(d[i+1]-ink[1])+Math.abs(d[i+2]-ink[2])<=72)n++;
              return n;
            }""",{"png":base64.b64encode(png).decode("ascii"),"ink":ink})
            assert count>=12,(a,count)
    assert data[0]["disabled"]==data[1]["disabled"],data
    for key in ("bg","border","stroke","opacity","w","h"):
        assert data[0][key]==data[1][key],(key,data)
    assert abs(data[0]["y"]-data[1]["y"])<=.5,data
    # Real pointer press on both chevrons, including the single-bank case.
    # Check actual glyph bounds and rear face position, not just CSS tokens.
    for a in data:
        key=page.locator("#"+a["id"])
        before=key.bounding_box()
        def travel():
            return key.evaluate("""e=>{
                const a=e.getBoundingClientRect(),b=e.querySelector('svg').getBoundingClientRect();
                const f=getComputedStyle(e,'::after');
                return {dy:b.y+b.height/2-a.y-a.height/2,dx:b.x+b.width/2-a.x-a.width/2,
                        top:parseFloat(f.top),height:parseFloat(f.height),shadow:f.boxShadow,
                        active:e.matches(':active')};
            }""")
        key.hover()
        hover=travel()
        page.mouse.down()
        pressed=travel()
        delta=0 if a["disabled"] else 2
        assert abs(pressed["dy"]-hover["dy"]-delta)<.51,(a,hover,pressed)
        assert pressed["top"]-hover["top"]==delta,(a,hover,pressed)
        assert pressed["height"]==hover["height"] and abs(pressed["dx"]-hover["dx"])<.51,(a,hover,pressed)
        assert key.bounding_box()==before,(a,"bank press moved hitbox")
        if not a["disabled"]:
            assert pressed["active"] and pressed["shadow"]!=hover["shadow"],(a,hover,pressed)
        # Cancel gesture, then ensure both face and glyph restore exactly.
        page.mouse.move(10,100)
        page.mouse.up()
        released=travel()
        assert abs(released["dy"])<=.5 and released["top"]==-1 and key.bounding_box()==before,(a,released)


def verify_bank_navigation(page, width):
    from approved_native_wire_gain_smoke import snapshot, emit, MAIN
    import copy
    state=snapshot()
    emit(page,"arMixConsoleSnapshot",state)
    bank=page.locator("#bankSelect")
    assert bank.locator("option").count()==1
    assert_bank_arrows(page,pixels=True,expected_disabled=True)
    # One real bank: retain discoverability but prevent keyboard/pointer paging.
    before=bank.input_value()
    page.locator("#bankNext").evaluate("e=>e.click()")
    assert bank.input_value()==before
    if width==1366:
        page.screenshot(path="operator-ux-toolbar-bank-disabled-1366.png",clip={"x":0,"y":34,"width":310,"height":42})
    multi=copy.deepcopy(state)
    multi["workspaceGeneration"]="2"
    g=multi["graph"]
    g["revision"]=g["rosterRevision"]="3"
    base=g["channels"][0]
    rows=[]
    for i in range(24):
        row=copy.deepcopy(base)
        row.update(id=str(9007199254741100+i),name=f"Bank {i+1:02d}")
        rows.append(row)
    g["channels"]=rows+[g["channels"][-1]]
    g["edges"]=[dict(edgeId=str(9223372036854775900+i),tap="POST_FADER",
        enabled=True,signalKind="AUDIO",primaryOutput=True,gainLinear=1,
        **{"from":row["id"],"to":MAIN}) for i,row in enumerate(rows)]
    g["destinations"]=[{k:row[k] for k in ("id","role","name")} for row in g["channels"]]
    multi["mixerSession"].update(channels=copy.deepcopy(g["channels"]),routeRevision="3",rosterRevision="3")
    emit(page,"arMixConsoleSnapshot",multi)
    count=bank.locator("option").count()
    assert count>1,(width,count)
    bank.select_option("0")
    assert_bank_arrows(page,pixels=True,expected_disabled=False)
    if width==1366:
        page.screenshot(path="operator-ux-toolbar-bank-enabled-1366.png",clip={"x":0,"y":34,"width":310,"height":42})
    event_count=page.evaluate("()=>window.__events.filter(e=>e.name==='arMixConsoleIntent'||e.name==='arMixLogicalIntent'||e.payload?.action==='routingM4Control').length")
    names=lambda:page.locator("#tracks .strip .identity-name").all_text_contents()
    first=names()
    assert first and first[0]=="Bank 01",first
    page.locator("#bankNext").click()
    assert bank.input_value()=="1" and names()!=first,(width,names())
    page.locator("#bankPrev").click()
    assert bank.input_value()=="0" and names()==first
    page.locator("#bankPrev").focus()
    page.keyboard.press("Enter")
    assert bank.input_value()==str(count-1)
    page.locator("#bankNext").click()
    assert bank.input_value()=="0" and names()==first
    page.locator("#bankNext").focus()
    page.keyboard.press("Space")
    assert bank.input_value()=="1"
    assert page.evaluate("()=>window.__events.filter(e=>e.name==='arMixConsoleIntent'||e.name==='arMixLogicalIntent'||e.payload?.action==='routingM4Control').length")==event_count
    print("PASS bank arrow visual contrast, single/multi bank, pointer, keyboard and wrap",width,flush=True)



def assert_native_side_by_side(browser, bundle_path):
    """Actual approved WebView DOM at the window floor (584 minus 2 x 8)."""
    page = browser.new_page(viewport={"width": 1084, "height": 720},
                            device_scale_factor=1.25)
    errors = []
    page.on("pageerror", lambda err: errors.append(str(err)))
    page.add_init_script(NATIVE_EVENTS + """window.__events=[];
        window.__JUCE__={backend:{emitEvent(name,payload){
            window.__events.push({name,payload});},...window.__nativeListenerMethods}};""")
    page.goto((bundle_path / "index.html").as_uri())
    strips = page.locator("#tracks > .strip")
    page.wait_for_function("document.querySelectorAll('#tracks > .strip').length === 6")
    master = page.locator("#master > .strip")
    bank = page.locator("#bankSelect")
    bank.select_option("1")
    anchor = strips.first.get_attribute("data-id")
    page.evaluate("window.__events.length=0")
    page.set_viewport_size({"width": 568, "height": 610})
    page.wait_for_function("""(id)=>document.querySelectorAll('#tracks > .strip').length===3 &&
        !!document.querySelector('#tracks > .strip[data-id="'+id+'"]')""", arg=anchor)
    assert master.count() == 1
    # Exercise fader hit-testing at short height through the existing
    # shared vertical scroll surface; these aren't duplicate controls.
    for fader in (strips.first.locator("input.fader"), master.locator("input.fader")):
        fader.scroll_into_view_if_needed()
        assert fader.evaluate("""e=>{
            const r=e.getBoundingClientRect(), hit=document.elementFromPoint(r.x+r.width/2,r.y+r.height/2);
            return hit===e || e.parentElement.contains(hit);
        }"""), "compact fader clipped or covered"
    for item in [strips.nth(i) for i in range(3)] + [master]:
        r = item.bounding_box()
        assert r and r["x"] >= 0 and r["x"] + r["width"] <= 569, r
    # Existing bank arrows, not a second mixer view.
    page.locator("#bankPrev").click()
    assert bank.input_value() == "1"
    page.locator("#bankNext").click()
    assert bank.input_value() == "2"
    assert strips.first.get_attribute("data-id") == anchor

    bar = page.locator("#armix-ribbon-commands")
    assert bar.evaluate("e=>getComputedStyle(e).overflowX==='auto' && e.scrollWidth>e.clientWidth")
    bar.evaluate("e=>e.scrollLeft=e.scrollWidth")
    summary = page.locator("#moreTools > summary")
    summary.click()
    panel = page.locator("#moreTools > .more-tools-panel")
    assert panel.is_visible()
    emergency = panel.locator("[data-native-emergency-output]")
    assert emergency.is_visible()
    assert emergency.evaluate("""e=>{
        const r=e.getBoundingClientRect(), hit=document.elementFromPoint(r.x+r.width/2,r.y+r.height/2);
        return hit===e || e.contains(hit);
    }"""), "emergency action clipped by command scroller"
    summary.click()

    # Layout/bank actions must not send any native mixer, device, transport,
    # or FX mutation. Only read-only UI readiness telemetry is expected.
    events = page.evaluate("window.__events")
    unexpected = [e for e in events if e["name"] not in {
        "arMixGuiPerformance", "arMixRibbonWindow", "arMixGuiPerf"
    } and not (e["name"] == "arMixBrowserWorkspace" and
               (e.get("payload") or {}).get("operation") in {"RIBBON_METRICS", "SHELL_FOREGROUND"})]
    assert not unexpected, unexpected
    page.locator(".console-pane").evaluate("e=>e.scrollTop=0")
    bar.evaluate("e=>e.scrollLeft=0")
    page.screenshot(path="operator-ux-side-by-side-568.png")
    page.set_viewport_size({"width": 1084, "height": 720})
    page.wait_for_function("""(id)=>document.querySelectorAll('#tracks > .strip').length>=4 &&
        !!document.querySelector('#tracks > .strip[data-id="'+id+'"]')""", arg=anchor)
    assert not errors, errors
    page.close()
    print("PASS native side-by-side: 3 channels + MAIN, bank, faders, overflow and resize", flush=True)


def assert_native_docked_browser_shell(browser, bundle_path):
    for width, height, dock_left, dock_width, scale in (
        (1059, 847, 0, 525, 1), (1059, 847, 534, 525, 1.25),
        (1440, 900, 0, 715, 1.5), (820, 640, 488, 332, 1.5)
    ):
        page = browser.new_page(viewport={"width": width, "height": height},
                                device_scale_factor=scale)
        page.add_init_script(NATIVE_EVENTS + """window.__events=[];window.__JUCE__={backend:{
            emitEvent(name,payload){window.__events.push({name,payload});},
            ...window.__nativeListenerMethods
        }};""")
        page.goto((bundle_path / "index.html").as_uri())
        page.locator("#ribbon-tab-mixer").wait_for(state="visible")
        page.evaluate("""([left,w])=>{
          window.__nativeListeners.get('arMixRibbonWindowState')({active:true,maximised:false});
          window.__nativeListeners.get('arMixBrowserWorkspaceState')(
            {available:true,visible:true,canClose:true,dockBodyWidth:w,dockBodyLeft:left});
        }""", [dock_left,dock_width])
        page.wait_for_function("""([left,w])=>{
          const app=document.querySelector('.app');
          const {x,width}=app.querySelector('.console-pane').getBoundingClientRect();
          return app.hasAttribute('data-armix-browser-docked') && x===left && width===w;
        }""", arg=[dock_left,dock_width])
        header=page.locator(".app > .armix-ribbon-nav")
        toolbar=page.locator("#armix-ribbon-commands")
        body=page.locator(".app > .console-pane")
        footer=page.locator(".app > .status-bar")
        cap=header.locator(".armix-ribbon-window-controls button")
        assert cap.count()==3
        assert cap.last.bounding_box()["x"]+cap.last.bounding_box()["width"]==width
        for row in (header,toolbar):
            box=row.bounding_box()
            assert box["x"]==0 and box["width"]==width,(width,box)
        for row in (body,footer):
            box=row.bounding_box()
            assert box["x"]==dock_left and box["width"]==dock_width,(width,box)
        assert toolbar.bounding_box()["y"]+toolbar.bounding_box()["height"]==body.bounding_box()["y"]
        # The browser/mock protocol still requires a single transition from
        # one body to the other, and the menu stays hit-testable throughout.
        if width == 1440:
            ribbon_box = toolbar.bounding_box()
            browser_box = body.bounding_box()
            for tab, event, action in (
                ("dlms", "arMixDlmsOpen", {"active": True}),
                ("audioeditor", "arMixAudioEditorPlacement", {"operation": "OPEN"}),
                ("dlms", "arMixDlmsOpen", {"active": True}),
                ("mixer", "arMixDlmsOpen", {"active": False}),
            ):
                page.evaluate("window.__events.length=0")
                t = page.locator("#ribbon-tab-"+tab)
                t.click()
                if tab == "audioeditor":
                    assert t.inner_text().strip() == "Record"
                assert toolbar.bounding_box() == ribbon_box and body.bounding_box() == browser_box
                transitions = page.evaluate("""()=>window.__events.filter(e=>
                    ['arMixDlmsOpen','arMixAudioEditorPlacement'].includes(e.name))""")
                assert len(transitions) == 1 and transitions[0]["name"] == event, transitions
                assert all(transitions[0]["payload"].get(k) == v for k,v in action.items())
                page.locator("#moreTools > summary").click()
                assert page.locator("#moreTools > .more-tools-panel").is_visible()
                page.locator("#moreTools > summary").click()
        page.locator("#ribbon-tab-fx").click()
        assert toolbar.get_attribute("data-ribbon-tab")=="fx"
        page.locator("#ribbonWinMax").click()
        assert page.evaluate("()=>window.__events.at(-1).payload.operation")=="TOGGLE_MAXIMISE"
        page.locator("#moreTools > summary").click()
        menu=page.locator("#moreTools > .more-tools-panel")
        box=menu.bounding_box()
        assert box["x"]>=dock_left and box["x"]+box["width"]<=dock_left+dock_width
        page.locator("#ribbonBrowserMenuYouTube").click()
        assert page.evaluate("()=>window.__events.at(-1).payload.operation")=="YOUTUBE"
        # A modeless FX surface remains interactive above the dock without
        # diluting the app-wide modal state or stealing the rest of Browser.
        initial_x=width//2-90
        page.evaluate("""(x)=>{
          const pane=document.createElement('section');pane.id='field-modeless';
          pane.setAttribute('data-armix-mixer-foreground','');
          Object.assign(pane.style,{position:'fixed',top:'130px',left:x+'px',width:'270px',height:'180px'});
          document.body.append(pane);
        }""", initial_x)
        region_sent="""(x)=>window.__events.filter(e=>e.name==='arMixBrowserWorkspace'&&
          e.payload.operation==='SHELL_FOREGROUND').at(-1)?.payload.regions.some(r=>r[0]===x-8&&r[1]===122)"""
        page.wait_for_function(region_sent,arg=initial_x)
        page.evaluate("x=>document.getElementById('field-modeless').style.left=x+'px'",initial_x+27)
        page.wait_for_function(region_sent,arg=initial_x+27)
        page.evaluate("()=>document.getElementById('field-modeless').remove()")
        page.wait_for_function("""()=>!window.__events.filter(e=>e.name==='arMixBrowserWorkspace'&&
          e.payload.operation==='SHELL_FOREGROUND').at(-1)?.payload.regions.some(r=>r[1]===122)""")
        # Actual bundled Audio I/O modal, not an artificial popup. The
        # bridge's shell-modal signal is independent from Browser I/O.
        page.evaluate("()=>window.__nativeListeners.get('arMixOpenAudioIO')()")
        audio=page.get_by_role("dialog",name="Audio hardware setup")
        audio.wait_for(state="visible")
        page.wait_for_function("""()=>window.__events.filter(e=>
          e.name==='arMixBrowserWorkspace'&&e.payload.operation==='SHELL_FOREGROUND').at(-1)?.payload.modal===true""")
        assert body.bounding_box()["width"]==dock_width
        assert toolbar.bounding_box()["width"]==width
        page.evaluate("""()=>{const d=document.createElement('dialog');d.id='nested-dock-test';
          document.body.append(d);d.showModal()}""")
        page.locator("#nested-dock-test").wait_for(state="visible")
        page.evaluate("""()=>{const d=document.querySelector('#nested-dock-test');d.close();d.remove()}""")
        assert page.evaluate("""()=>window.__events.filter(e=>
          e.name==='arMixBrowserWorkspace'&&e.payload.operation==='SHELL_FOREGROUND').at(-1)?.payload.modal===true""")
        audio.locator("[data-audio-close]").click()
        page.wait_for_function("""()=>window.__events.filter(e=>
          e.name==='arMixBrowserWorkspace'&&e.payload.operation==='SHELL_FOREGROUND').at(-1)?.payload.modal===false""")
        assert body.bounding_box()["width"]==dock_width
        page.evaluate("""()=>window.__nativeListeners.get('arMixBrowserWorkspaceState')(
          {available:true,visible:false,canClose:true,dockBodyWidth:0,dockBodyLeft:0})""")
        assert body.bounding_box()["width"]==width
        page.close()
    print("PASS docked Browser shell: full-width ribbon and one clickable caption, body-only split, both dock sides")




def main():
    spec = importlib.util.spec_from_file_location(
        "native_bundle", ROOT / "scripts/build_approved_native_gui.py")
    bundle = importlib.util.module_from_spec(spec)
    spec.loader.exec_module(bundle)
    with tempfile.TemporaryDirectory(prefix="arsonmix-toolbar-") as folder, sync_playwright() as pw:
        dst = Path(folder)
        bundle.stage(dst)
        browser = pw.chromium.launch(headless=True)
        assert_native_side_by_side(browser, dst)
        assert_native_docked_browser_shell(browser, dst)
        for width, height in ((1680, 900), (1366, 768), (1200, 740), (1100, 650), (1084, 634)):
            page = browser.new_page(viewport={"width": width, "height": height})
            errors = []
            page.on("pageerror", lambda err: errors.append(str(err)))
            page.add_init_script(NATIVE_EVENTS + """window.__events=[];
                window.__JUCE__={backend:{
                    emitEvent(name,payload){window.__events.push({name,payload});},
                    ...window.__nativeListenerMethods
                }};""")
            page.goto((dst / "index.html").as_uri())
            page.wait_for_function("""()=>document.documentElement.classList.contains('armix-native-desktop') &&
                document.querySelectorAll('.command-bar .mixer-file-tool').length===3 &&
                document.querySelectorAll('.command-bar .armix-toolbar-divider').length===3 &&
                !document.querySelector('.command-bar [data-native-monitor]') &&
                !!document.querySelector('[data-native-emergency-output]') &&
                !!document.getElementById('playerToggle')""")
            # Actual assembled controls, with native event readback fixture.
            cap=page.locator(".armix-ribbon-window-controls")
            assert cap.is_visible() and cap.locator("button").count()==3
            assert cap.locator("button:disabled").count()==3
            assert page.evaluate("()=>window.__events.some(e=>e.name==='arMixRibbonWindow'&&e.payload.operation==='READY')")
            page.evaluate("()=>window.__nativeListeners.get('arMixRibbonWindowState')({active:true,maximised:false,fullscreen:false,minimised:false})")
            assert cap.locator("button:enabled").count()==3
            geometry=cap.locator("button").evaluate_all("""nodes=>nodes.map(e=>{const r=e.getBoundingClientRect();return {x:r.x,right:r.right,y:r.y,w:r.width,h:r.height}})""")
            assert all(g["w"]==34 and g["h"]==32 for g in geometry),(width,geometry)
            assert all(abs(a["right"]-b["x"])<0.1 for a,b in zip(geometry,geometry[1:])),(width,geometry)
            assert abs(geometry[-1]["right"]-width)<.25 and abs(geometry[0]["y"])<.25,(width,geometry)
            for ident,operation in [("ribbonWinMin","MINIMISE"),("ribbonWinMax","TOGGLE_MAXIMISE"),("ribbonWinClose","CLOSE")]:
                page.locator("#"+ident).click()
                assert page.evaluate("()=>window.__events.at(-1)")=={"name":"arMixRibbonWindow","payload":{"operation":operation}}
            page.evaluate("()=>window.__nativeListeners.get('arMixRibbonWindowState')({active:true,maximised:true,fullscreen:false,minimised:false})")
            assert page.locator("#ribbonWinMax").get_attribute("aria-label")=="Restore"
            page.evaluate("()=>window.__nativeListeners.get('arMixRibbonWindowState')({active:true,maximised:false,fullscreen:false,minimised:false})")
            assert page.locator("#ribbonWinMax").get_attribute("aria-label")=="Maximize"
            tools=page.locator(".armix-ribbon-nav-tools")
            if tools.is_visible():
                tr,cr=tools.bounding_box(),cap.bounding_box()
                assert abs(cr["x"]-tr["x"]-tr["width"]-8)<.5,(width,tr,cr)
            for ident,hover,pressed,ink in (
                ("ribbonWinMin","rgb(112, 84, 37)","rgb(239, 191, 82)","rgb(54, 37, 9)"),
                ("ribbonWinMax","rgb(40, 93, 67)","rgb(54, 198, 110)","rgb(16, 52, 31)"),
                ("ribbonWinClose","rgb(180, 66, 72)","rgb(239, 62, 80)","rgb(49, 9, 14)")):
                key=page.locator("#"+ident)
                assert key.locator("svg").evaluate("e=>e.getBoundingClientRect().width")==16
                key.hover()
                page.wait_for_function("([id,bg])=>getComputedStyle(document.getElementById(id)).backgroundColor===bg",arg=[ident,hover])
                before=key.bounding_box()
                page.mouse.down()
                page.wait_for_function("""([id,bg,ink])=>{
                    const e=document.getElementById(id),s=getComputedStyle(e);
                    return e.matches(':active')&&s.backgroundColor===bg&&s.color===ink;
                }""",arg=[ident,pressed,ink])
                assert key.bounding_box()==before,(width,ident,"pressed caption reflow")
                if width==1366:
                    page.screenshot(path=f"operator-ux-toolbar-{ident}-pressed.png",clip={"x":width-400,"y":0,"width":400,"height":34})
                # Fixture emits no native operation when press is released outside.
                page.mouse.move(10,100)
                page.mouse.up()
            page.mouse.move(10,100)
            if width==1366:
                page.screenshot(path="operator-ux-toolbar-window-controls-1366.png",clip={"x":width-400,"y":0,"width":400,"height":80})
            assert page.locator(".command-bar [data-native-extra-output], .command-bar [data-native-first-sound]").count() == 0
            assert page.locator(".command-bar").get_by_text("Mute Output", exact=True).count() == 0
            assert page.locator(".command-bar").get_by_text("Resume Output", exact=True).count() == 0
            # UX-1 visual regression: evaluate the ACTUAL native assembled
            # /preview/ CSSOM, not source-only checks against retired HTML.
            # Real Chromium must resolve the clock/CPU/RT/RAM SVG masks and
            # sober normal/attention/critical colors at every desktop width.
            footer = page.evaluate("""()=>{
              const left=document.getElementById('transport');
              const right=document.querySelector('.status-bar .warning');
              const oldLeft=left.textContent, oldRight=right.textContent;
              const oldLeftMode=left.getAttribute('data-telemetry');
              const oldRightMode=right.getAttribute('data-telemetry');
              left.textContent='LAT ~20.0 ms';
              left.dataset.telemetry='true';
              right.dataset.telemetry='true';
              const spans=['cpu','rt','ram'].map((name,index)=>{
                const node=document.createElement('span');
                node.className='armix-health-stat';
                node.dataset.metric=name;
                node.dataset.tone=['normal','attention','critical'][index];
                node.textContent=['CPU App 4.2%','RT last 84%','RAM 318 MiB'][index];
                return node;
              });
              right.replaceChildren(...spans);
              const mask=el=>{
                const style=getComputedStyle(el,'::before');
                return {content:style.content,mask:style.webkitMaskImage||style.maskImage,
                  width:style.width};
              };
              const colors=spans.map(el=>getComputedStyle(el).color);
              const result={left:mask(left),icons:spans.map(mask),colors,
                footerHeight:document.querySelector('.status-bar').getBoundingClientRect().height,
                labelHeight:left.getBoundingClientRect().height};
              left.textContent=oldLeft;right.textContent=oldRight;
              if(oldLeftMode===null)left.removeAttribute('data-telemetry');
              else left.setAttribute('data-telemetry',oldLeftMode);
              if(oldRightMode===null)right.removeAttribute('data-telemetry');
              else right.setAttribute('data-telemetry',oldRightMode);
              return result;
            }""")
            for icon in (footer["left"], *footer["icons"]):
                assert "data:image/svg+xml" in icon["mask"] and icon["width"] == "11px", (
                    width, "UX-1 native status icon is missing from compiled CSS", footer)
            assert len(set(footer["colors"])) == 3, (
                width, "native status bar has lost normal/attention/critical colors", footer)
            assert footer["footerHeight"] == 20, (
                width, "native footer must remain a compact 20px strip", footer)
            metrics = page.evaluate("""()=>{
              const bar=document.querySelector('.command-bar');
              const b=bar.getBoundingClientRect();
              const more=document.querySelector('#moreTools').getBoundingClientRect();
              const nav=document.querySelector('.armix-ribbon-nav').getBoundingClientRect();
              const visible=[...bar.children].filter(el=>{
                 const r=el.getBoundingClientRect(),cs=getComputedStyle(el);
                 return el.id!=='moreTools' && r.width>0 && r.height>0 && cs.display!=='none' && cs.visibility!=='hidden' &&
                     !el.classList.contains('armix-toolbar-divider') && !el.classList.contains('armix-crystal-divider') &&
                     !el.classList.contains('sep');
              }).map(el=>({id:el.id||el.textContent.trim().slice(0,12),
                  left:el.getBoundingClientRect().left,
                  right:el.getBoundingClientRect().right}));
              const tail=[...bar.children].slice(-3).map(el=>el.id||
                (el.hasAttribute('data-native-io')?'audioIO':'unknown'));
              const css=getComputedStyle(bar);
              return {bar:{height:b.height,left:b.left,right:b.right},
                gap:parseFloat(css.columnGap),paddingRight:parseFloat(css.paddingRight),
                tail,more:{left:more.left,right:more.right,bottom:more.bottom},nav:{height:nav.height,bottom:nav.bottom},
                visible,dividers:[...bar.querySelectorAll('.armix-toolbar-divider')]
                 .map(el=>({hidden:getComputedStyle(el).display==='none',
                           height:el.getBoundingClientRect().height}))};
            }""")
            assert metrics["bar"]["height"] == 42, (width, "incorrect native toolbar height", metrics)
            assert metrics["more"]["right"] <= width + 1, (
                width, "overflow More menu outside window", metrics)
            assert metrics["dividers"][0]["height"] in (0, 21), (
                width, "divider layout changed", metrics)
            visible = metrics["visible"]
            # V6 menu belongs to the navigation row, not the command row.
            assert metrics['nav']['height']==34 and abs(metrics['more']['bottom']-metrics['nav']['bottom'])<=3,(width,metrics)
            expected_tabs = ["mixer", "audioeditor", "player", "fx", "routing", "scenes", "io", "dlms"]
            assert page.locator('.armix-ribbon-tabs [role=tab]').evaluate_all(
                "nodes=>nodes.map(el=>el.dataset.workflow)") == expected_tabs
            assert_ribbon_seam(page,width,check_pixels=True)
            closed_color=assert_menu_color_role(page,"mixer",False)
            tabs=page.locator('.armix-ribbon-tabs [role=tab]').evaluate_all("""nodes=>nodes.map(el=>({z:Number(getComputedStyle(el).zIndex),x:el.getBoundingClientRect().x,w:el.getBoundingClientRect().width,path:el.querySelector('path').getAttribute('d')}))""")
            assert all(tabs[i]["z"]>tabs[i+1]["z"] for i in range(len(expected_tabs)-1)),(width,tabs)
            assert all(abs(tabs[i]["x"]+tabs[i]["w"]-tabs[i+1]["x"]-22)<=1 for i in range(len(expected_tabs)-1)),(width,tabs)
            assert all("H102 Q109 0 115 12" in t["path"] for t in tabs),(width,tabs)
            assert page.locator('.armix-ribbon-nav .logo').is_hidden()
            assert page.locator('.armix-ribbon-nav .file-name').is_hidden()
            assert page.locator('.armix-ribbon-nav #trackCount').is_hidden()
            ids=[x["id"] for x in visible]
            assert ids.index("bankPrev")<ids.index("bankSelect")<ids.index("bankNext")<ids.index("viewFilter")<ids.index("addTrack")<ids.index("pluginsButton"),(width,ids)
            assert_bank_arrows(page,pixels=True)
            assert_command_glass(page,width)
            assert_dropdown_chevrons(page)
            assert not page.locator("#playerToggle").is_visible()
            segment=page.locator(".strip-view-switch")
            assert segment.is_visible()
            pill=segment.evaluate("""e=>{const s=getComputedStyle(e),a=e.querySelector('[aria-pressed=true]'),b=e.querySelector('[aria-pressed=false]');return {h:e.getBoundingClientRect().height,r:parseFloat(s.borderTopLeftRadius),border:s.borderTopColor,selected:getComputedStyle(a).backgroundColor,unselected:getComputedStyle(b).backgroundColor,selectedBorder:getComputedStyle(a).borderTopColor,selectedInk:getComputedStyle(a).color,unselectedInk:getComputedStyle(b).color}}""")
            assert 29<=pill["h"]<=32 and pill["r"]>=15,(width,pill)
            assert pill["selected"]!=pill["unselected"] and pill["selectedBorder"]=="rgb(120, 167, 181)",(width,pill)
            assert pill["selectedInk"]=="rgb(100, 232, 255)" and pill["selectedInk"]!=pill["unselectedInk"],(width,pill)
            assert page.locator("#ribbonQuickPlayer").is_visible()
            assert page.locator("#viewFilter").count()==1
            assert ids[-2:]==["mixContext","ribbonEmergency"],(width,ids)
            assert page.locator("#ribbonEmergency").is_disabled()  # no hardware in this fixture
            assert page.locator("[data-native-emergency-output]").get_attribute("data-emergency-mode")=="stop"
            assert page.locator("#pluginsButton").evaluate("el=>getComputedStyle(el,'::before').maskImage")!="none"
            assert page.locator("#mixContext").evaluate("el=>getComputedStyle(el,'::before').maskImage")!="none"
            if width==1366:
                page.screenshot(path="operator-ux-toolbar-mixer-1366.png")
            for a, b in zip(visible, visible[1:]):
                # More can be pushed to the far right, never overlaid on controls.
                assert a["right"] <= b["left"] + 1, (
                    width, "toolbar controls overlap", a, b)
            for item in visible:
                assert item["left"] >= -1 and item["right"] <= width+1, (
                    width, "toolbar control outside viewport", item)
            # Real file group remains in the original menu DOM.
            menu=page.locator("#moreTools")
            assert menu.evaluate("(el)=>el===el.parentElement.firstElementChild"), width
            assert page.locator(".command-bar > .mixer-file-tool").count()==0
            menu.locator(":scope > summary").click()
            assert_ribbon_seam(page,width,check_pixels=True,evidence_suffix="-menu-open")
            open_color=assert_menu_color_role(page,"mixer",True)
            assert open_color["menuColors"]!=closed_color["menuColors"]
            file_group = menu.locator(".mixer-file-tool")
            assert file_group.all_text_contents() == ["New", "Save", "Open"], width
            new = menu.locator("[data-native-new-project]")
            assert new.count() == 1 and new.is_visible(), width
            panel=menu.locator(".more-tools-panel")
            assert panel.bounding_box()["height"]<=300,(width,panel.bounding_box())
            assert panel.locator(":scope > .armix-menu-category:visible").count()==5
            assert panel.locator(":scope > [data-armix-menu-active=false]:visible").count()==0
            assert menu.locator("[data-native-emergency-output]").is_visible()
            assert not panel.get_by_text("Copy Audio Report",exact=True).is_visible()
            page.screenshot(path=f"operator-ux-application-menu-{width}.png")
            assert panel.locator('[data-menu-category="diagnostics"]').count()==0
            assert panel.locator(".arNativeAdvancedRecovery").count()==0
            assert panel.get_by_text("Test MAIN output",exact=True).count()==0
            assert panel.get_by_text("Copy Audio Report",exact=True).count()==0
            root=panel.bounding_box()
            for category in ("session","channel","view","scenes","settings"):
                row=panel.locator('[data-menu-category="'+category+'"]')
                row.hover()
                child=panel.locator("#armix-menu-"+category)
                child.wait_for(state="visible")
                assert row.get_attribute("aria-expanded")=="true"
                assert new.is_visible() and panel.locator(":scope > .armix-menu-category:visible").count()==5
                assert panel.locator(".armix-menu-flyout:visible").count()==1
                box=child.bounding_box()
                assert box["x"]>=root["x"]+root["width"]-2,(width,root,box)
                assert box["x"]+box["width"]<=width+1,(width,box)
                assert box["y"]+box["height"]<=page.viewport_size["height"]+1,(width,box)
                if category=="settings":
                    assert child.get_by_text("Audio I/O",exact=True).is_visible()
                    page.screenshot(path=f"operator-ux-menu-settings-{width}.png")
                page.keyboard.press("Escape")
                assert new.is_visible() and not child.is_visible()
            row=panel.locator('[data-menu-category="settings"]')
            row.focus()
            page.keyboard.press("ArrowRight")
            child=panel.locator("#armix-menu-settings")
            assert child.is_visible()
            assert child.evaluate("el=>el.contains(document.activeElement)")
            assert row.evaluate("el=>getComputedStyle(el).backgroundColor")=="rgb(42, 72, 88)"
            page.keyboard.press("ArrowLeft")
            assert not child.is_visible() and row.evaluate("el=>el===document.activeElement")
            # Outside-click dismissal, without a native mixer command.
            row.click()
            page.locator("#ribbon-tab-mixer").click()
            assert menu.get_attribute("open") is None and not child.is_visible()
            menu.locator(":scope > summary").click()
            # Technical actions are still real native commands, now in Audio I/O.
            row.click()
            child.get_by_text("Audio I/O",exact=True).click()
            dialog=page.locator(".armix-audio-dialog")
            assert dialog.is_visible()
            dialog.locator('[data-audio-tab="diagnostics"]').click()
            diag=dialog.locator(".armix-audio-diagnostics")
            assert diag.get_by_text("Copy Audio Report",exact=True).is_visible()
            diag.get_by_text("Copy Audio Report",exact=True).click()
            assert page.evaluate("()=>window.__events.at(-1).payload.action")=="copyDiagnosticReport"
            dialog.locator("[data-audio-close]").click()
            if menu.get_attribute("open") is None:
                menu.locator(":scope > summary").click()
            assert panel.bounding_box()["height"]<=300
            assert new.get_by_role("img").count() == 0  # decorative icon
            image = new.locator("img")
            assert image.get_attribute("alt") == ""
            assert image.get_attribute("src") == "assets/mixer-new.svg"
            page.wait_for_function("()=>{const i=document.querySelector('[data-native-new-project] img');return i.complete&&i.naturalWidth>0}")
            assert image.bounding_box()["width"] == 16 and image.bounding_box()["height"] == 16, width
            for caption in ("Save", "Open"):
                button = page.locator('.command-bar .mixer-file-tool').filter(has_text=caption)
                assert button.count() == 1 and button.is_visible(), (
                    width, "native file control not usable", caption)
                button.click()
                assert page.evaluate("()=>window.__events.at(-1).payload.action") == (
                    "nativeMixerFile"+caption), (width, "file action disconnected", caption)
            menu.locator(":scope > summary").click()
            # Native-only status presenter must not expose internal FAT,
            # PCM graph revision counters, or simulation copy in the UI.
            operator_footer = page.evaluate("""async()=>{
              document.getElementById('info').textContent =
                'NATIVE PCM GRAPH ACCEPTED · FAT PENDING · device 1 · graph 3 · roster 94';
              document.querySelector('.status-bar .warning').textContent =
                'NATIVE PCM · HARDWARE FAT PENDING';
              document.getElementById('transport').textContent =
                'MONITOR ON · OUT Headphones · NATIVE PCM GRAPH ACCEPTED · FAT PENDING';
              // MutationObserver reactions run at the microtask checkpoint;
              // a frame guarantees presentation has completed.
              await Promise.resolve();
              await new Promise(requestAnimationFrame);
              return {
                info: document.getElementById('info').textContent,
                warning: document.querySelector('.status-bar .warning').textContent,
                transport: document.getElementById('transport').textContent
              };
            }""")
            visible_footer = " ".join(str(v) for v in operator_footer.values())
            assert operator_footer["info"] == "Mixer ready", (width,operator_footer)
            assert operator_footer["warning"] == "Mixer ready", (width,operator_footer)
            assert operator_footer["transport"] == "Output enabled", (width,operator_footer)
            assert not __import__("re").search(
                r"FAT|PCM|NATIVE|GRAPH|ROSTER|SIMULATED|MOCKUP",
                visible_footer,__import__("re").IGNORECASE), (width,operator_footer)
            more = page.locator("#moreTools>summary")
            more.click()
            assert page.locator("#moreTools").get_attribute("open") is not None, (
                width, "More menu did not open")
            more.click()
            assert_ribbon_seam(page,width)
            assert_menu_color_role(page,"mixer",False)
            # Keyboard disclosure and Escape preserve the current workspace.
            more.focus()
            page.keyboard.press("Enter")
            assert_menu_color_role(page,"mixer",True)
            page.keyboard.press("Escape")
            assert_menu_color_role(page,"mixer",False)
            more.hover()
            page.mouse.down()
            try:
                assert_ribbon_seam(page,width)
            finally:
                page.mouse.move(width-10,height-10)
                page.mouse.up()
            if width==1366:
                for workflow in ("player","fx","routing","scenes","io"):
                    page.locator("#ribbon-tab-"+workflow).click()
                    assert page.locator("#ribbon-tab-"+workflow).get_attribute("aria-selected")=="true"
                    assert page.locator("#ribbonEmergency").is_visible()
                    if workflow=="routing":
                        for command in ("addTrack","addBus","addFx","addGroupBus","addGroupSelected"):
                            assert page.locator("#"+command).is_visible(),command
                    if workflow=="io":
                        assert page.locator("[data-ribbon-audio-summary]").is_visible()
                        assert page.locator("[data-ribbon-audio-summary] span[data-audio-value]").all_text_contents()==["No device","—","—"]
                        buffer=page.locator("[data-ribbon-audio-summary] select[data-audio-value=buffer]")
                        assert buffer.is_disabled() and buffer.locator("option:checked").inner_text()=="—"
                    assert_dropdown_chevrons(page)
                    page.screenshot(path=f"operator-ux-toolbar-{workflow}-1366.png")
                    assert_menu_color_role(page,workflow,False)
                    more.click()
                    assert_menu_color_role(page,workflow,True)
                    page.screenshot(path=f"operator-ux-menu-{workflow}-1366.png")
                    page.keyboard.press("Escape")
                    assert_menu_color_role(page,workflow,False)
            assert not errors, (width, "native JavaScript errors", errors)
            print("NATIVE_TOOLBAR", width, metrics["bar"], len(visible), flush=True)
            page.close()
        # Fractional Windows display scaling must retain the same baseline.
        for scale in (1.25,1.5):
            page=browser.new_page(viewport={"width":1366,"height":768},device_scale_factor=scale)
            page.add_init_script(NATIVE_EVENTS + """window.__events=[];
                window.__JUCE__={backend:{
                    emitEvent(name,payload){window.__events.push({name,payload});},
                    ...window.__nativeListenerMethods
                }};""")
            page.goto((dst/"index.html").as_uri())
            page.locator("#ribbon-tab-mixer").wait_for(state="visible")
            assert_ribbon_seam(page,1366)
            page.screenshot(path=f"operator-ux-toolbar-seam-dpi-{scale}.png",
                            clip={"x":0,"y":0,"width":310,"height":44})
            assert_bank_arrows(page,pixels=True)
            assert_dropdown_chevrons(page)
            page.close()
        # Dedicated native roster fixture: do not perturb existing toolbar tests.
        for width,height in ((1366,768),(1084,634)):
            page=browser.new_page(viewport={"width":width,"height":height})
            errors=[]
            page.on("pageerror",lambda err:errors.append(str(err)))
            page.add_init_script(NATIVE_EVENTS+"""window.__events=[];window.__JUCE__={backend:{
                emitEvent(name,payload){window.__events.push({name,payload})},
                ...window.__nativeListenerMethods}};""")
            page.goto((dst/"index.html").as_uri())
            page.wait_for_function("()=>window.__ARMIX_NATIVE_M2__?.enabled && !!document.getElementById('ribbon-tab-mixer')")
            verify_bank_navigation(page,width)
            assert not errors,errors
            page.close()
        browser.close()
    print("PASS native toolbar: spacing, group borders, actions, four viewports and ribbon seam DPI checks")


if __name__ == "__main__":
    main()
