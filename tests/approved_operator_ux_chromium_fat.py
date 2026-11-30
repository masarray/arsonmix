"""Product UX FAT (real Chromium) for the SINGLE assembled /preview/ and native WebView HTML.

Checks rendering in CSS-pixel viewports corresponding to 100/125/150% Windows
display scaling. DeviceScaleFactor alone does not reduce usable CSS height,
so each smaller viewport is explicitly tested. Never emulates DSP/hardware.
"""
import importlib.util
import json
from pathlib import Path
import tempfile
from playwright.sync_api import sync_playwright

ROOT=Path(__file__).resolve().parents[1]
CASES=((1680,900,1),(1366,768,1),(1255,700,1.25),
       (1024,576,1.25),(900,540,1.5))

def metrics(page):
    return page.evaluate("""() => {
      const get=selector=>document.querySelector(selector)?.getBoundingClientRect();
      const root=get('.console-body'), strip=document.querySelector('#tracks .strip');
      const item=cls=>strip?.querySelector('.'+cls)?.getBoundingClientRect();
      const top=item('route-section'), fx=item('fx-section'),
            wire=item('send-section'), pan=item('pan-section'),
            switches=item('switch-section'), fader=item('fader-section'),
            footer=item('bottom-section');
      if(!root||!top||!fx||!wire||!pan||!fader||!footer)return null;
      return {viewport:innerHeight, root:root.height, viewportWidth:innerWidth,
        route:top.height,fx:fx.height,wire:wire.height,pan:pan.height,
        switches:switches.height,fader:fader.height,footer:footer.height,
        upper:pan.top-root.top,lower:footer.bottom-pan.top,
        gap:footer.bottom-root.bottom,
        overflow:document.querySelector('.console-pane').scrollHeight-
                 document.querySelector('.console-pane').clientHeight,
        density:document.querySelector('.console-body').dataset.density,
        title:get('.window-title').height,
        hasLiveBar:!!document.querySelector('.mixer-title'),
        status:document.querySelector('#trackCount')?.textContent,
        pluginStyle:document.querySelector('#pluginBrowser')?.getAttribute('style')
      };
    }""")

def assert_key(page, selector):
    button=page.locator(selector)
    # Every modeless window uses the ONE 24px Close chrome owner; historical
    # SVG and text markup may differ but the visible shared SVG must not.
    base=button.evaluate("""e=>{
      const s=getComputedStyle(e),x=getComputedStyle(e,'::after');
      const r=e.getBoundingClientRect();
      return {width:r.width,height:r.height,radius:s.borderRadius,
        iconHeight:x.height,icon:x.backgroundImage,glyph:x.content,
        atRest:s.backgroundImage};
    }""")
    assert base["width"]==24 and base["height"]==24,(selector,base)
    assert "M6.4,19L5,17.6" in base["icon"],(selector,base)
    box=button.bounding_box();assert box
    page.mouse.move(box['x']+box['width']/2,box['y']+box['height']/2)
    hover=button.evaluate("e=>getComputedStyle(e).backgroundImage")
    assert "rgb(99, 56, 64)" in hover,(selector,hover)
    page.mouse.down()
    pressed=button.evaluate("""e=>({
       active:e.matches(':active'),fill:getComputedStyle(e).backgroundImage,
       icon:getComputedStyle(e,'::after').backgroundImage,
       iconHeight:getComputedStyle(e,'::after').height,
       width:e.getBoundingClientRect().width,height:e.getBoundingClientRect().height
    })""")
    print("UX_CLOSE_PRESSED",selector,pressed,flush=True)
    assert pressed["active"] and "rgb(239, 62, 80)" in pressed["fill"],(
        selector,"pressed Close is not visually red",pressed)
    assert pressed["icon"]==base["icon"] and pressed["iconHeight"]==base["iconHeight"],(selector,pressed)
    assert (pressed["width"],pressed["height"])==(24,24),(
        selector,"Close reflowed on press",pressed)
    page.mouse.up()

def wait_balanced(page):
    try:
        page.wait_for_function("""() => {
      const root=document.querySelector('.console-body'),strip=document.querySelector('#tracks .strip');
      const pan=strip?.querySelector('.pan-section'),footer=strip?.querySelector('.bottom-section');
      if(!root||!pan||!footer)return false;
      const r=root.getBoundingClientRect(),p=pan.getBoundingClientRect(),
            f=footer.getBoundingClientRect();
      const upper=p.top-r.top,lower=f.bottom-p.top;
      return Number.isFinite(parseFloat(root.style.getPropertyValue('--v13-fader-h'))) &&
        lower>=upper-2 && lower-upper<=100;
    }""",timeout=4000)
    except Exception:
        print("UX_BALANCE_FAILURE",json.dumps(metrics(page),sort_keys=True),flush=True)
        raise

def assert_edge_geometry(page):
    # Real rendered bounds, including the pinned MAIN and classic scrollbars.
    data=page.evaluate("""() => {
      const rect=e=>{const r=e.getBoundingClientRect();return {
        x:r.x,y:r.y,right:r.right,bottom:r.bottom,height:r.height};};
      const q=s=>document.querySelector(s);
      const pane=q('.console-pane'),root=q('.console-body'),master=q('#master');
      const strips=[...root.querySelectorAll('article.strip')];
      return {width:innerWidth,nav:rect(q('.window-title')),pane:rect(pane),
        root:rect(root),master:rect(master),scroll:pane.scrollHeight-pane.clientHeight,
        rows:strips.map(s=>({fader:rect(s.querySelector('.fader-section')),
          footer:rect(s.querySelector('.bottom-section')),
          label:rect(s.querySelector('.footer-label'))}))};
    }""")
    assert abs(data["nav"]["x"])<=.5 and abs(data["nav"]["y"])<=.5, data
    for key in ("nav","pane","root","master"):
        assert abs(data[key]["right"]-data["width"])<=1, (key,data)
    assert data["rows"], data
    for row in data["rows"]:
        assert abs(row["footer"]["y"]-row["fader"]["bottom"])<=2, row
        assert abs(row["label"]["y"]-row["footer"]["y"])<=2, row
        assert row["label"]["height"]>=row["footer"]["height"]-3, row
        assert abs(row["footer"]["bottom"]-row["label"]["bottom"])<=3, row
    # Hiding scrollbar chrome must not disable actual vertical travel.
    if data["scroll"]>4:
        moved=page.evaluate("""() => {
          const p=document.querySelector('.console-pane'),old=p.scrollTop;
          p.scrollTop=p.scrollHeight;const moved=p.scrollTop>0;p.scrollTop=old;
          return moved;
        }""")
        assert moved, data
    print("UX_EDGE_GEOMETRY",json.dumps(data,sort_keys=True),flush=True)


def inspect_page(page, width, height, scale, label):
    page.goto((Path(label)).as_uri())
    # Preserve the existing visible-channel gate; make hidden ancestor
    # geometry inspectable if a cross-feature CSS/layout integration fails.
    if not page.locator('#tracks .strip[data-id="1"]').is_visible():
        info=page.evaluate("""() => {
          const target=document.querySelector('#tracks .strip[data-id="1"]');
          const ancestors=[];
          for(let n=target;n&&ancestors.length<13;n=n.parentElement){
            const s=getComputedStyle(n),r=n.getBoundingClientRect();
            ancestors.push({tag:n.tagName,id:n.id,classes:String(n.className),
              hidden:n.hidden,display:s.display,visibility:s.visibility,
              contentVisibility:s.contentVisibility,width:r.width,height:r.height,
              minHeight:s.minHeight,position:s.position,overflow:s.overflow});
          }
          return {readyState:document.readyState,viewport:[innerWidth,innerHeight],
            ancestors,stylesheets:document.styleSheets.length};
        }""")
        print("UX_INVISIBLE_ANCESTRY",width,height,json.dumps(info),flush=True)
    page.wait_for_selector('#tracks .strip[data-id="1"]')
    page.evaluate("document.fonts.ready")
    assert page.locator('.mixer-title').count()==0,"redundant LIVE MIXER bar"
    assert page.locator('.window-title #trackCount').count()==1
    assert page.locator('.window-title').inner_text().find("OPERATOR-FIRST")<0
    assert page.locator('#densitySelect').is_hidden()
    assert page.locator('#pluginMinimize').count()==0
    assert page.evaluate("()=>document.querySelector('.console-body').__armixBalancedSplitInstalled")
    wait_balanced(page)
    m=metrics(page)
    print("UX_BASE",width,height,scale,json.dumps(m,sort_keys=True),flush=True)
    assert_edge_geometry(page)
    assert m and m['density']=='comfort'
    assert m['root']>=min(540,height-90),(width,height,m)
    assert m['fader']>=120 and m['fx']>=100,(width,height,m)
    # All controls must fit in their strip without moving the nameplate below
    # the console; short screens scroll the content, not truncate it.
    assert abs(m['gap'])<=3,(width,height,m)
    assert m['overflow']>=-3
    assert m['upper']>0 and m['lower']>0
    assert -2<=m['lower']-m['upper']<=100,(width,height,"tactile fader budget",m)
    # Expand all components and verify bounded physical-fader-first allocation.
    for area in ('route','fx','send'):
        if page.locator('.console-body').evaluate("(e,a)=>e.classList.contains('collapsed-'+a)",area):
            page.locator(f'.section-rail [data-section="{area}"]').click()
    wait_balanced(page)
    m=metrics(page)
    print("UX_EXPANDED",width,height,scale,json.dumps(m,sort_keys=True),flush=True)
    assert_edge_geometry(page)
    assert m['route']>=20 and m['fx']>=100 and m['wire']>=20,(width,height,m)
    assert m['upper']>0 and m['lower']>0
    assert abs(m['gap'])<=3,(width,height,m)
    assert -2<=m['lower']-m['upper']<=100,(width,height,"tactile fader budget",m)
    # Fold the FX; sections/fader must preserve mechanical labels and avoid
    # a second panel/overflow, even when all three upper parts are collapsed.
    for area in ('fx','route','send'):
        page.locator(f'.section-rail [data-section="{area}"]').click()
    m=metrics(page)
    print("UX_COLLAPSED",width,height,scale,json.dumps(m,sort_keys=True),flush=True)
    assert m['fader']>=120 and m['footer']>=32,(width,height,m)
    assert abs(m['gap'])<=3,(width,height,m)

    # Genuine draggable Plugin Manager with no minimize, correct Close state.
    page.locator('#pluginsButton').click()
    win=page.locator('#pluginBrowser')
    assert win.is_visible()
    assert win.evaluate("e=>getComputedStyle(e).position")=="fixed"
    original=win.bounding_box()
    handle=page.locator('#pluginDragHandle')
    hb=handle.bounding_box()
    page.mouse.move(hb['x']+40,hb['y']+13)
    page.mouse.down()
    page.mouse.move(max(30,min(width-150,hb['x']-110)),max(70,min(height-80,hb['y']+75)),steps=6)
    page.mouse.up()
    moved=win.bounding_box()
    assert moved and original and abs(moved['x']-original['x'])+abs(moved['y']-original['y'])>12,(
        "plugin drag inert",width,height,original,moved)
    from approved_floating_window_chromium_smoke import check_clip_and_recover
    check_clip_and_recover(page,'#pluginBrowser','#pluginDragHandle')
    moved=win.bounding_box()
    page.screenshot(path=str(ROOT/f'operator-ux-drag-{width}x{height}-{scale}.png'))
    # The moved manager may cover CH01 at narrow viewports. Exercise a real
    # exposed mixer point (never click through the overlay), assert dismissal,
    # then measure CH01 independently with the utility closed.
    point=page.evaluate("""() => {
      const mixer=document.querySelector('.console-body');
      const panel=document.getElementById('pluginBrowser');
      const r=mixer.getBoundingClientRect();
      const left=Math.max(0,Math.ceil(r.left)),right=Math.min(innerWidth,Math.floor(r.right));
      const top=Math.max(0,Math.ceil(r.top)),bottom=Math.min(innerHeight,Math.floor(r.bottom));
      let fallback=null;
      for(let y=top+4;y<bottom;y+=8)for(let x=left+4;x<right;x+=8){
        const hit=document.elementFromPoint(x,y);
        if(!hit||!mixer.contains(hit)||panel.contains(hit))continue;
        if(hit.closest('.strip-identity-top'))return {x,y,target:'strip identity'};
        if(!fallback&&!hit.closest('button,input,select,textarea,a,[role="button"],[data-action],[data-field],canvas,svg,.wire-node,.wire-gain,.gain-dial'))
          fallback={x,y,target:'exposed mixer surface'};
      }
      return fallback;
    }""")
    assert point,("no exposed mixer target outside Plugin Manager",width,height,moved)
    page.mouse.click(point['x'],point['y'])
    assert win.is_hidden(),("plugin manager should dismiss on outside mixer click",width,height,point)
    check_identity_zero_reflow(page,width,height,scale,1)
    page.locator('#pluginsButton').click()
    assert win.is_visible()
    assert_key(page,'#pluginClose')
    assert win.is_hidden()
    # Identity window and the other modeless tool share the exact square key.
    page.locator('#tracks .strip[data-id="1"] .strip-identity-top').dblclick()
    assert page.locator('#channelIdentity').is_visible()
    assert_key(page,'#identityClose')
    assert page.locator('#channelIdentity').is_hidden()
    check_identity_zero_reflow(page,width,height,scale,'right-edge')
    # Hidden windows may differ in source HTML, but must share identical
    # visual Close geometry and centrally owned pseudo-element icon.
    for id in ('fastClose','wireConfigClose','wireWsClose','routeChoiceClose'):
        el=page.locator('#'+id)
        info=el.evaluate("""e=>{
          const s=getComputedStyle(e),x=getComputedStyle(e,'::after');
          return {width:s.width,height:s.height,icon:x.width,
            image:x.backgroundImage,glyph:x.content};
        }""")
        assert info["width"]==info["height"]=="24px",(id,info)
        assert "M6.4,19L5,17.6" in info["image"],(id,info)
    page.screenshot(path=str(ROOT / f'operator-ux-{width}x{height}-{scale}.png'),
                    full_page=True)
    return m


# Every significant console coordinate and scroll extent must stay unchanged.
# This intentionally tests MORE than 'editor.is_visible()' at all five scales.
IDENTITY_GEOMETRY = """() => {
  const selectors=[
    'html','body','.app','.window-title','.command-bar','.console-pane',
    '.console-body','.section-rail','#viewport','#tracks','#master',
    '#master .strip','#tracks .strip','#tracks .strip .strip-identity-top',
    '#tracks .strip .route-section','#tracks .strip .fx-section',
    '#tracks .strip .send-section','#tracks .strip .pan-section',
    '#tracks .strip .switch-section','#tracks .strip .fader-section',
    '#tracks .strip .bottom-section','#tracks .strip .fader',
    '#tracks .strip .meter-lane','#tracks .strip .wire-node-in',
    '#tracks .strip .wire-node-out','#master .fader',
    '#master .meter-lane','#pluginBrowser'
  ];
  const rect=e=>{const r=e.getBoundingClientRect();
    return [r.x,r.y,r.width,r.height];};
  const rects={};
  for(const selector of selectors)
    rects[selector]=Array.from(document.querySelectorAll(selector))
      .filter(e=>!e.hidden&&getComputedStyle(e).display!=='none').map(rect);
  const scroll={};
  for(const selector of ['html','body','.app','.console-pane',
                          '.console-body','#viewport','#tracks','#master']){
    const e=document.querySelector(selector);
    if(e)scroll[selector]=[e.scrollTop,e.scrollLeft,e.clientWidth,
                           e.clientHeight,e.scrollWidth,e.scrollHeight];
  }
  return {rects,scroll,viewport:[innerWidth,innerHeight,
      visualViewport?.width||innerWidth,visualViewport?.height||innerHeight,
      visualViewport?.offsetLeft||0,visualViewport?.offsetTop||0],
    density:document.querySelector('.console-body').dataset.density,
    bank:document.getElementById('bankSelect').value,
    editorParent:document.getElementById('channelIdentity').parentElement.tagName};
}"""

def assert_still(before,after,where):
    assert after['editorParent']=='BODY',(where,'editor lives inside mixer')
    for key in ('scroll','viewport','density','bank'):
        assert before[key]==after[key],(where,key,before[key],after[key])
    for selector,lhs in before['rects'].items():
        rhs=after['rects'][selector]
        assert len(lhs)==len(rhs),(where,selector,len(lhs),len(rhs))
        for index,(a,b) in enumerate(zip(lhs,rhs)):
            for axis,(x,y) in enumerate(zip(a,b)):
                assert abs(x-y)<=0.5,(where,selector,index,axis,x,y)

def check_identity_zero_reflow(page,width,height,scale,channel):
    # Bank contents are driven by the current native/channel roster. The
    # viewport's right edge is its last rendered strip, not a guessed ID 10.
    strip=(page.locator('#tracks .strip').last if channel=='right-edge'
           else page.locator(f'#tracks .strip[data-id="{channel}"]'))
    assert strip.count()==1,(width,height,channel,'strip missing')
    strip.locator('.strip-identity-top').click()
    # Baseline after the intentional fold/selection layout has been painted.
    # Folded panels are NOT 50:50, and that is unrelated to editor stability.
    page.evaluate("() => new Promise(done => requestAnimationFrame(done))")
    before=page.evaluate(IDENTITY_GEOMETRY)
    stem=ROOT/f'operator-identity-{width}x{height}-{scale}-ch{channel}'
    page.screenshot(path=str(stem)+'-before.png')
    strip.locator('.strip-identity-top').dblclick()
    editor=page.locator('#channelIdentity')
    assert editor.is_visible(),(width,height,channel)
    assert editor.evaluate("e=>getComputedStyle(e).position")=='fixed'
    assert page.locator('#identityName').evaluate("e=>document.activeElement===e")
    box=editor.bounding_box()
    assert box and box['x']>=-0.5 and box['y']>=-0.5,box
    assert box['x']+box['width']<=width+0.5,box
    assert box['y']+box['height']<=height+0.5,box
    assert page.locator('#identityClose').is_visible()
    assert page.locator('#identitySave').is_visible()
    opened=page.evaluate(IDENTITY_GEOMETRY)
    assert_still(before,opened,(width,height,scale,channel,'open'))
    page.screenshot(path=str(stem)+'-open.png')
    if channel=='right-edge':
        page.keyboard.press('Escape')
    else:
        page.locator('#identityCancel').click()
    assert editor.is_hidden()
    closed=page.evaluate(IDENTITY_GEOMETRY)
    assert_still(before,closed,(width,height,scale,channel,'close'))
    page.screenshot(path=str(stem)+'-closed.png')
    print('IDENTITY_ZERO_REFLOW',width,height,scale,channel,
          json.dumps({'before':before['scroll'],'opened':opened['scroll'],
                      'closed':closed['scroll'],'editor':box},sort_keys=True),
          flush=True)

def main():
    import argparse
    import subprocess
    import sys
    parser=argparse.ArgumentParser()
    parser.add_argument('--public',action='store_true',help='Exercise the public Pages bundle')
    args=parser.parse_args()
    surface='public Pages' if args.public else 'native-assembled'
    with tempfile.TemporaryDirectory(prefix="arsonmix-ux-fat-") as td, sync_playwright() as p:
        if args.public:
            subprocess.run([sys.executable,str(ROOT/'scripts/build_pages.py'),
                            '--out',td,'--sha','pages-gui-qualified'],
                           cwd=ROOT,check=True)
            staged=Path(td)/'preview'
        else:
            sys.path.insert(0,str(ROOT/'scripts'))
            import build_approved_native_gui as build
            staged=Path(td)/'native'
            build.stage(staged)
        browser=p.chromium.launch(headless=True)
        try:
            for width,height,scale in CASES:
                page=browser.new_page(viewport={'width':width,'height':height},
                                       device_scale_factor=scale)
                errors=[]
                page.on('pageerror',lambda err:errors.append(str(err)))
                inspect_page(page,width,height,scale,staged/'index.html')
                assert not errors,(width,height,errors)
                page.close()
        finally:browser.close()
    print(f'PASS operator UX: actual {surface} Chromium layout/interaction across display scales')

if __name__=='__main__':main()
