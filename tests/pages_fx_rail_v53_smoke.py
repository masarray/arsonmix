#!/usr/bin/env python3
"""V53 FX/rail operator contract: real Chromium DOM, reference-only, no native PCM claims."""
from pathlib import Path
from playwright.sync_api import sync_playwright

import subprocess,sys,tempfile
from approved_publication_fixture import published_console
ROOT=Path(__file__).resolve().parents[1]
_current_gui=tempfile.TemporaryDirectory(prefix="arsonmix-approved-interaction-")
subprocess.run([sys.executable,str(ROOT/'scripts/build_pages.py'),'--out',_current_gui.name],cwd=ROOT,check=True,capture_output=True)
PAGE=published_console(Path(_current_gui.name))
BREAKPOINTS=((1366,768),(1378,911),(1680,900),(1920,1080))
PRESENTATIONS=("default","wire-folded","refocused")

def model(page,channel="1"):
 """Read only the public rendered rack; never reach private JS closure state."""
 return page.locator(f'#tracks .strip[data-id="{channel}"] .fxslot-row').evaluate_all(
  """rows=>rows.map(row=>({
     slot:Number(row.dataset.slot),id:row.dataset.insertId||"",
     name:row.querySelector('.fx-pick')?.textContent?.trim()||"",
     bypassed:row.classList.contains('is-bypassed')
   })).filter(row=>row.id)""")

def check_geometry(page,width,presentation):
 root=page.locator('#tracks .strip[data-id="1"]')
 rack=root.locator('.fx-section')
 plate=rack.locator('.subhead')
 well=rack.locator('.fxslot-list')
 p=plate.bounding_box();w=well.bounding_box()
 assert p and w and abs(p["height"]-30)<.6 and w["height"]>0,(width,presentation,p,w)
 assert abs(p["x"]-w["x"])<2 and abs(p["width"]-w["width"])<2,\
        (width,presentation,"FX plate and inset well must share side edges",p,w)
 assert abs((p["y"]+p["height"])-w["y"])<=2.1,\
        (width,presentation,"FX header disconnected from processor well",p,w)
 skin=plate.evaluate("""el=>({bg:getComputedStyle(el).backgroundImage,
     border:getComputedStyle(el).borderBottomWidth})""")
 assert 'data:image/png;base64,' in skin['bg'] and skin['border']=='1px',(width,presentation,'missing approved grain',skin['bg'][:120])
 assert plate.evaluate("e=>getComputedStyle(e).boxShadow.split('inset').length===4"),(width,presentation,'recessed FX header')
 assert well.evaluate('e=>getComputedStyle(e).backgroundColor')=='rgb(17, 20, 22)',(width,presentation,'black inset well')
 assert page.locator('.section-rail .rail-cell.fx .rail-svg-icon').evaluate(
  "el=>Math.round(el.getBoundingClientRect().width)")==16,(width,presentation,"oversized FX rail icon")
 # Actual computed cascade, not just presence of a grain declaration.
 # Every flush face shares the strip's underlying material; mounted zones
 # have their own material. Keep instrument recess and cap independent.
 for strip in (root,page.locator('#master .strip')):
  material=strip.evaluate("""e=>{
   const read=(n,p=null)=>{const s=getComputedStyle(n,p);
    return {grain:s.backgroundImage.includes('data:image/png;base64,'),
     image:s.backgroundImage==='none',gradient:s.backgroundImage.includes('linear-gradient'),size:s.backgroundSize,color:s.backgroundColor,shadow:s.boxShadow,pointer:s.pointerEvents,z:s.zIndex,content:s.content};};
   return {body:read(e),...Object.fromEntries(
    ['route-section','pan-section','send-section','switch-section','fader-section',
     'fader-workspace','fader-box','fader-head','meter-box','bottom-section']
     .map(k=>[k,read(e.querySelector('.'+k))])),
    cavity:read(e.querySelector('.fader-box'),'::before'),glass:read(e.querySelector('.meter-box'),'::after')};
  }""")
  assert material['body']['shadow']=='none',(width,presentation,'coplanar channel body',material['body'])
  assert strip.evaluate("""e=>{const s=getComputedStyle(e),a=getComputedStyle(e,'::after');return s.borderLeftColor==='rgba(0, 0, 0, 0)'&&s.borderRightColor==='rgb(29, 32, 35)'&&(e.classList.contains('selected')||a.boxShadow==='none'&&a.backgroundColor==='rgba(0, 0, 0, 0)');}"""),(width,presentation,'single subdued dark seam')
  for k in ('body','switch-section','fader-section'):
   assert material[k]['grain'] and material[k]['size'].split(', ')[1]=='256px 128px',(width,presentation,k,material[k])
  for k in ('route-section','pan-section','send-section','bottom-section','fader-workspace'):
   assert material[k]['image'] and material[k]['color']=='rgba(0, 0, 0, 0)',(width,presentation,k,material[k])
  assert material['fader-box']['color']=='rgb(40, 43, 45)',(width,presentation,material['fader-box'])
  assert material['cavity']['grain'] and 'inset' in material['cavity']['shadow'],(width,presentation,material['cavity'])
  assert material['fader-head']['color']==material['meter-box']['color']=='rgb(9, 12, 14)' and material['fader-head']['size']=='100% 3px' and 'inset' in material['fader-head']['shadow'],(width,presentation,material['fader-head'])
  assert material['meter-box']['color']=='rgb(9, 12, 14)' and 'inset' in material['meter-box']['shadow'],(width,presentation,material['meter-box'])
  assert material['glass']['gradient'] and not material['glass']['grain'] and material['glass']['pointer']=='none' and material['glass']['z']=='5' and material['glass']['content']!='none',(width,presentation,material['glass'])
  # Chromium may omit the default 180deg angle in computed serialization.
  # Compare the exact approved gradient against the same browser's CSSOM.
  lens=strip.locator('.meter-box').evaluate("""e=>{
   const probe=document.createElement('span');
   probe.style.backgroundImage='linear-gradient(180deg,#f4f8ff4d 0px,#d9e5ed14 1px,transparent 3px)';
   document.body.appendChild(probe);
   const expected=getComputedStyle(probe).backgroundImage;
   probe.remove();
   return {actual:getComputedStyle(e,'::after').backgroundImage,expected};
  }""")
  assert lens['actual']==lens['expected'] and material['glass']['size']=='100% 3px' and material['glass']['shadow'].count('inset')==3,(width,presentation,'edge-only polished lens',material['glass'],lens)
  assert strip.locator('.fader-workspace').evaluate("e=>getComputedStyle(e).columnGap")== '5px',(width,presentation,'meter spacing')
  assert strip.locator('.fader-workspace').evaluate("""e=>{const w=e.getBoundingClientRect(),m=e.querySelector('.meter-box').getBoundingClientRect(),f=e.querySelector('.fader-box').getBoundingClientRect(),g=e.querySelector('.fader-scale').getBoundingClientRect();return m.left>=w.left-.5&&g.right<=w.right+.5&&Math.abs(f.left-m.right-8)<=.65&&Math.abs(g.left-f.right-5)<=.65&&Math.abs(g.width-26)<=.65;}"""),(width,presentation,'complete meter/fader/ruler instrument must fit without clipping')
  assert strip.locator('.fader-box').evaluate("""e=>{const s=getComputedStyle(e,'::after');return s.backgroundImage.includes('linear-gradient')&&s.backgroundImage.includes('85%')&&s.backgroundImage.includes('23, 67, 84');}"""),(width,presentation,'restored original fader aperture')
  assert strip.locator('.fader-box').bounding_box()['x']-strip.locator('.meter-box').bounding_box()['x']-strip.locator('.meter-box').bounding_box()['width']>=7.5,(width,presentation,'meter-to-fader clearance')
  assert strip.locator('.meter-box').evaluate("""e=>{const p=e.querySelector('.peak').getBoundingClientRect(),b=e.getBoundingClientRect(),lane=e.querySelector('.meter-lane').getBoundingClientRect(),scale=e.querySelector('.vu-scale-travel').getBoundingClientRect();return getComputedStyle(e.querySelector('.peak')).top==='7px'&&p.top-b.top>=7&&lane.top-p.bottom>=2&&Math.abs(lane.top-scale.top)<=1&&getComputedStyle(e.querySelector('.vu-bars')).paddingTop==='18px'&&getComputedStyle(e.querySelector('.vu-scale-travel')).top==='18px';}"""),(width,presentation,'CLIP clearance and scale alignment')
  # Current approved nameplate fills the existing 44px budget (V2.10).
  # Measure real geometry, retaining alignment and adding both edge checks.
  footer=strip.evaluate("""e=>{const f=e.querySelector('.bottom-section'),n=f.querySelector('.footer-label'),r=e.closest('.console-body').querySelector('.rail-cell.footer');const fb=f.getBoundingClientRect(),nb=n.getBoundingClientRect(),rb=r.getBoundingClientRect();return {height:fb.height,labelHeight:nb.height,topGap:nb.top-fb.top,bottomGap:fb.bottom-nb.bottom,railGap:fb.bottom-rb.bottom};}""")
  assert abs(footer['height']-44)<=.6 and abs(footer['topGap'])<=2 and abs(footer['bottomGap'])<=3 and footer['labelHeight']>=footer['height']-3 and abs(footer['railGap'])<=2,(width,presentation,'compact full-height aligned footer',footer)
  assert material['fader-section']['shadow'].count('inset')==3,(width,presentation,'recessed fader deck',material['fader-section'])
  if not page.locator('.console-body').evaluate("e=>e.classList.contains('collapsed-send')"):
   for k in ('.wire-deck','.wire-tray'):
    if strip.locator(k).count()==0 and strip!=root: continue # MAIN may have no patch tray
    assert strip.locator(k).first.evaluate("e=>getComputedStyle(e).backgroundImage.includes('data:image/png;base64,')"),(width,presentation,k,'legacy WIRE paint')
   if strip.locator('.wire-tray').count() and strip.locator('.wire-deck').count():
    assert strip.locator('.wire-tray').evaluate("e=>getComputedStyle(e).boxShadow.includes('0px 2px 2px')"),(width,presentation,'raised tray')
    assert strip.locator('.wire-deck').evaluate("e=>getComputedStyle(e).boxShadow.split('inset').length===4"),(width,presentation,'recessed deck')
 assert page.locator('.section-rail').first.evaluate("e=>getComputedStyle(e).backgroundImage.includes('data:image/png;base64,')"),(width,presentation,'rail material')
 nav=page.locator('.window-title.armix-ribbon-nav')
 commands=page.locator('#armix-ribbon-commands')
 assert nav.evaluate("e=>{const s=getComputedStyle(e);return s.backgroundColor==='rgb(16, 21, 25)'&&s.borderBottomColor==='rgba(0, 0, 0, 0)'&&s.backgroundImage.includes('1px')&&s.backgroundImage.includes('2px')&&s.backgroundImage.includes('47, 169, 200');}"),(width,presentation,'thin cyan internal rail')
 assert commands.evaluate("e=>{const s=getComputedStyle(e);return s.backgroundImage.includes('linear-gradient')&&s.backgroundColor==='rgb(9, 12, 14)'&&s.borderBottomColor==='rgb(9, 11, 13)'&&s.borderBottomWidth==='2px'&&s.boxShadow.includes('101, 106, 110');}"),(width,presentation,'machined seam below glass command bar')
 assert abs(nav.bounding_box()['y']+nav.bounding_box()['height']-commands.bounding_box()['y'])<1,(width,presentation,'ribbon seam')
 tab=nav.locator('.armix-ribbon-tab[aria-selected="true"]').first
 assert abs(nav.bounding_box()['y']+nav.bounding_box()['height']-tab.bounding_box()['y']-tab.bounding_box()['height']-2)<1,(width,presentation,'tab foot must meet cyan rail')
 route=root.locator('.route-section')
 if not page.locator('.console-body').evaluate("e=>e.classList.contains('collapsed-route')"):
  assert abs(route.bounding_box()['height']-108)<.6 and route.bounding_box()['height']<rack.bounding_box()['height'],(width,presentation,'route height budget')
  for row in route.locator('.route-field').all():
   assert abs(row.bounding_box()['height']-26)<.6 and row.locator('.route-select').bounding_box()['height']>=23.5,(width,presentation,'routing row geometry')
  assert route.evaluate("e=>e.scrollHeight<=e.clientHeight+1"),(width,presentation,'routing controls clipped')
 # Approved ribbon uses chassis reflection behind the controls, never a
 # front coat. Compare via CSSOM to normalize implicit gradient angles.
 cover=commands.evaluate("""e=>{
  const probe=document.createElement('span');
  probe.style.background='linear-gradient(180deg,#e0edff14 0px,#e0edff14 1px,transparent 1px),linear-gradient(180deg,#101519,#090c0e 75%,#0c0f11),#090c0e';
  document.body.appendChild(probe);
  const expected=getComputedStyle(probe).backgroundImage;
  probe.remove();
  const s=getComputedStyle(e),a=getComputedStyle(e,'::after');
  return {actual:s.backgroundImage,expected,content:a.content,display:a.display,
   shadow:s.boxShadow,filter:s.filter,backdrop:s.backdropFilter};
 }""")
 assert cover['actual']==cover['expected'] and cover['expected']!='none' and cover['content']=='none' and cover['display']=='none' and cover['shadow'].count('inset')==4 and cover['filter']==cover['backdrop']=='none',(width,presentation,'ribbon reflection must stay behind controls without a front coat',cover)
 assert page.locator("#master .strip .fx-section").count()==1, \
        (width,presentation,"pinned Master has no rack")
 for channel in ('1',):
  root=page.locator(f'#tracks .strip[data-id="{channel}"]')
  assert root.locator('.fx-section.is-rack-v2 .fx-capacity').count()==1
  occupied=root.locator('.fxslot-row:not(.is-empty)').first
  if occupied.count():
   metrics=occupied.evaluate("""e=>{const s=getComputedStyle(e),n=e.querySelector('.fx-pick'),p=getComputedStyle(n),b=e.getBoundingClientRect();
    return {h:b.height,font:p.fontSize,ink:p.color,background:s.backgroundImage,title:e.querySelectorAll('[title]').length};}""")
   assert metrics['h']==30 and metrics['font']=='12px' and metrics['title']==0,(width,presentation,metrics)
   assert 'data:image/png;base64,' in metrics['background'],(width,presentation,'brushed slot lost',metrics['background'][:120])
   assert occupied.evaluate('e=>getComputedStyle(e).borderRadius')=='2px',(width,presentation,'machined edge lost')
  assert root.locator('.fx-grip').count()==0,(width,presentation,"obsolete grip visible")
  for row in root.locator('.fxslot-row').all():
   assert row.get_attribute("draggable") is None,(width,presentation,"native HTML DnD must stay disabled")
  for row in root.locator('.fxslot-row.is-active,.fxslot-row.is-bypassed').all():
   power=row.locator('[data-action="slotPower"]')
   remove=row.locator('[data-action="removeFx"]')
   name=row.locator('.fx-pick')
   assert power.count()==remove.count()==name.count()==1
   p=power.bounding_box();r=remove.bounding_box();n=name.bounding_box()
   assert p and n and r and p["x"]+p["width"]<=n["x"]+1 and n["x"]+n["width"]<=r["x"]+1
   assert all(abs(b[d]-24)<.6 for b in (p,r) for d in ("width","height")),(width,presentation,p,r)
   assert name.get_attribute("draggable") is None
   assert name.get_attribute("aria-label"),"FX name retains accessible editor activation"
   assert row.evaluate("e=>getComputedStyle(e).cursor")=="grab"
 rail=page.locator('.section-rail [data-section="fx"]')
 assert rail.get_attribute("aria-expanded")=="true"
 # V29 has one comfort density: actual FX rail disclosure must remain
 # reversible across every operator state without swapping FX slot IDs.
 rail.click()
 assert rail.get_attribute("aria-expanded")=="false",(width,presentation,"FX collapse aria broken")
 rail.click()
 assert rail.get_attribute("aria-expanded")=="true",(width,presentation,"FX expand aria broken")

def check_transactions(page):
 root=page.locator('#tracks .strip[data-id="1"]')
 # Insert an actual second effect via the existing public quick FX Picker.
 # Do not mutate inaccessible IIFE-local tracks or fake an accepted graph.
 assert root.locator('.fx-pick[data-slot="1"]').count()==1,"Missing empty insert"
 root.locator('.fx-pick[data-slot="1"]').click()
 effect=page.locator('#fastResults .fast-effect').filter(has_text="Dynamics Processing").first
 assert effect.is_visible(),"Quick FX Picker did not expose Dynamics Processing"
 effect.click()
 assert root.locator('.fxslot-row:not(.is-empty)').count()>=2,"Second FX not accepted by GUI"
 # Independently bypass first plugin; the move must carry bypass with identity.
 root.locator('[data-action="slotPower"][data-slot="0"]').click()
 initial=model(page)
 assert [x["name"] for x in initial[:2]]==[
   "Parametric Equalizer","Dynamics Processing"],initial
 assert initial[0]["bypassed"] and not initial[1]["bypassed"],initial
 assert len({x["id"] for x in initial})==2,"Insert IDs must be unique"
 for selector in ('.fx-pick[data-slot="0"]','[data-action="slotPower"][data-slot="0"]',
                  '[data-action="removeFx"][data-slot="0"]'):
  assert root.locator(selector).get_attribute("draggable") is None
 # Focusable plugin name also exposes keyboard reorder, without a handle.
 first=root.locator('.fx-pick[data-slot="0"]')
 first.focus();first.press('Alt+ArrowDown')
 after=model(page)
 assert [x["name"] for x in after[:2]]==[
   x["name"] for x in initial[:2][::-1]],("keyboard reorder not committed",after)
 assert [x["id"] for x in after[:2]]==[
   x["id"] for x in initial[:2][::-1]],"insert identity lost"
 assert [x["bypassed"] for x in after[:2]]==[
   x["bypassed"] for x in initial[:2][::-1]],"bypass moved separately"
 root.locator('.fx-pick:not(.empty)').first.focus()
 root.locator('.fx-pick:not(.empty)').first.press('Control+z')
 assert model(page)==initial,"plugin-name Ctrl+Z must restore order, bypass and identity"
 # Real pointer Drag&Drop on row-wide pointer; non-draggable rows cannot reorder.
 root.locator('.fx-pick[data-slot="0"]').drag_to(root.locator('.fxslot-row[data-slot="1"]'),target_position={'x':40,'y':18})
 dragged=model(page)
 # Slot indices are physical positions and MUST remain 0/1 after moving.
 # Compare stable insert payload separately from its new position.
 assert [r["slot"] for r in dragged[:2]]==[0,1],("invalid DnD positions",dragged)
 for key in ("id","name","bypassed"):
  assert [r[key] for r in dragged[:2]]==[
   r[key] for r in initial[:2][::-1]],("row DnD changed "+key,dragged)
 # Cross-channel pointer transfer preserves token/bypass and compacts
 # both chains. Native transfer has separate accepted PCM coverage.
 before=model(page)
 second=model(page,"2")
 other=page.locator('#tracks .strip[data-id="2"]')
 root.locator('.fx-pick[data-slot="0"]').drag_to(other.locator('.fxslot-row[data-slot="0"]'))
 assert len([r for r in model(page) if r['name']!='None'])==len([r for r in before if r['name']!='None'])-1
 assert len([r for r in model(page,"2") if r['name']!='None'])==len([r for r in second if r['name']!='None'])+1
 other.locator('.fx-pick:not(.empty)').first.focus()
 other.locator('.fx-pick:not(.empty)').first.press('Control+z')
 assert model(page)==before and model(page,"2")==second,"transfer undo lost native-style identity"
 root.locator('.fx-pick:not(.empty)').first.focus()
 root.locator('.fx-pick:not(.empty)').first.press('Control+z')
 assert model(page)==initial,"preceding reorder undo lost"
 # The separate OFF button is never a drag handle; it flips only bypass.
 root.locator('[data-action="slotPower"][data-slot="0"]').click()
 after_power=model(page)
 assert [x["name"] for x in after_power]==[x["name"] for x in initial],after_power
 assert [x["id"] for x in after_power]==[x["id"] for x in initial],after_power
 assert after_power[0]["bypassed"]!=initial[0]["bypassed"],"FX OFF did not toggle"

def main():
 with sync_playwright() as pw:
  browser=pw.chromium.launch(headless=True)
  for width,height in BREAKPOINTS:
   page=browser.new_page(viewport={"width":width,"height":height},device_scale_factor=1)
   errors=[];page.on("pageerror",lambda error:errors.append(str(error)))
   page.goto(PAGE.as_uri())
   # Composed /preview/ deliberately has one hidden legacy density ID.
   # Keep twelve real viewport/operator-state cases without resurrecting it.
   assert page.locator("#densitySelect").is_hidden()
   assert page.locator(".console-body").get_attribute("data-density")=="comfort"
   for presentation in PRESENTATIONS:
    body=page.locator(".console-body")
    if presentation=="wire-folded":
     if "collapsed-send" not in (body.get_attribute("class") or ""):
      page.locator('.section-rail [data-section="send"]').click()
     assert "collapsed-send" in (body.get_attribute("class") or "")
    elif presentation=="refocused":
     if "collapsed-send" in (body.get_attribute("class") or ""):
      page.locator('.section-rail [data-section="send"]').click()
     page.locator('#tracks .strip[data-id="2"] .strip-identity-top').click()
     page.locator('#tracks .strip[data-id="1"] .strip-identity-top').click()
    if "collapsed-fx" in (body.get_attribute("class") or ""):
     page.locator('.section-rail [data-section="fx"]').click()
    check_geometry(page,width,presentation)
    if width==1680 and presentation=="default":check_transactions(page)
   assert page.locator(".console-body").get_attribute("data-density")=="comfort"
   page.screenshot(path=f"pages-v53-fx-rail-{width}.png",full_page=True)
   assert not errors,(width,errors)
   page.close()
  browser.close()
 print("PASS V53 row-wide pointer + reversible FX reorder, visual frame and rail on 4 sizes × 3 operator states")

if __name__=="__main__":main()