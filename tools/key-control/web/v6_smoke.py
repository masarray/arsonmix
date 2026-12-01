import hashlib, sys
from pathlib import Path
from playwright.sync_api import sync_playwright

path = Path(sys.argv[1]).resolve()
assert hashlib.sha256(path.read_bytes()).hexdigest() == 'da84e8bd75496c76f8f91926ae0e7243e0989491b4fea61170008638924a297d'
with sync_playwright() as p:
    browser = p.chromium.launch(executable_path=sys.argv[2] if len(sys.argv)>2 else None, args=['--no-sandbox'])
    page = browser.new_page(viewport={'width':1000,'height':500}, reduced_motion='reduce')
    errors=[]
    page.on('pageerror',lambda e:errors.append(str(e)))
    page.set_content(path.read_text(encoding="utf-8"))
    geometry = '''() => {const r=s=>document.querySelector(s).getBoundingClientRect(),cy=r=>r.y+r.height/2,cx=r=>r.x+r.width/2;const w=r('#wheel'),d=r('.display');return [cy(r('#flat'))-cy(w),cy(r('#sharp'))-cy(w),cx(d)-cx(w),d.x,r('#reset').x,document.documentElement.scrollWidth-innerWidth,r('#bypass').width,r('#close').width]}'''
    for width in (320,390,500,660,820,1000):
        page.set_viewport_size({'width':width,'height':500})
        g=page.evaluate(geometry)
        assert all(abs(x)<0.6 for x in g[:3]) and g[5]<=0 and g[6:]==[26,24],(width,g)
        page.click('#sharp'); assert page.locator('#readout').inner_text()=='+1'
        h=page.evaluate(geometry); assert g[3:5]==h[3:5],(width,g,h)
        page.click('#flat'); assert page.locator('#readout').inner_text()=='0'
    page.click('#bypass'); assert page.locator('#bypass').get_attribute('data-fx-state')=='off'
    page.click('#sharp');page.click('#close');assert page.locator('#panel').is_hidden()
    page.click('#reopen'); assert page.locator('#readout').inner_text()=='+1'
    page.click('#reset'); assert page.locator('#readout').inner_text()=='0'
    assert not errors,errors
    page=browser.new_page(viewport={'width':1000,'height':500})
    page.on('pageerror',lambda e:errors.append(str(e)))
    page.set_content(path.read_text(encoding="utf-8"))
    page.click('#sharp')
    page.wait_for_function('keyControlDiagnostics().pos>0 && keyControlDiagnostics().pos<1')
    page.wait_for_function('keyControlDiagnostics().selected===1 && !keyControlDiagnostics().animating')
    page.click('#reset');page.wait_for_function('keyControlDiagnostics().selected===0 && !keyControlDiagnostics().animating')
    assert not errors,errors
    browser.close()
print('PASS: exact SHA256, 6 viewport geometries, stable readout, step controls, bypass, close/reopen, reset, continuous animation; zero page errors (UI only).')
