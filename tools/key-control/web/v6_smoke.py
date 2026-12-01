import hashlib, sys
from pathlib import Path
from playwright.sync_api import sync_playwright

path = Path(sys.argv[1]).resolve()
assert hashlib.sha256(path.read_bytes()).hexdigest() == '1355ac38a4f50fe1767c05e7acecb7f7ab77af6dee44be195a7ed42a9a9aea0d'
with sync_playwright() as p:
    browser = p.chromium.launch(executable_path=sys.argv[2] if len(sys.argv)>2 else None, args=['--no-sandbox'])
    page = browser.new_page(viewport={'width':1000,'height':500}, reduced_motion='reduce')
    errors=[]
    page.on('pageerror',lambda e:errors.append(str(e)))
    page.set_content(path.read_text(encoding='utf-8'))
    geometry = '''() => {const r=s=>document.querySelector(s).getBoundingClientRect(),cy=r=>r.y+r.height/2,cx=r=>r.x+r.width/2;const w=r('#wheel'),d=r('.display'),f=r('#flat'),s=r('#sharp'),a=r('#reset');return [cy(f)-cy(w),cy(s)-cy(w),cx(d)-cx(w),d.x,a.x,document.documentElement.scrollWidth-innerWidth,r('#bypass').width,r('#close').width,d.y-a.y,d.height-a.height,r('#panel').width,w.width,f.height-w.height,s.height-w.height,a.right-r('#panel').right]}'''
    materials = '''() => ['#flat','#sharp','#reset'].map(s=>{const c=getComputedStyle(document.querySelector(s));return [c.backgroundImage,c.boxShadow,c.borderRadius]})'''
    for width in (320,390,500,660,820,1000):
        page.set_viewport_size({'width':width,'height':500})
        page.mouse.move(0,0)
        g=page.evaluate(geometry)
        assert all(abs(x+1)<0.6 for x in g[:2]) and abs(g[2])<0.6 and g[5]<=0 and g[6:8]==[26,24],(width,g)
        assert all(abs(x)<0.1 for x in [g[8],g[9],g[12],g[13]]) and g[14]<-4,(width,g)
        assert g[10]<=680 and (width<820 or g[10:12]==[680,500]),(width,g)
        m=page.evaluate(materials);assert m[0]==m[1]==m[2],(width,m)
        for sel in ('#sharp','#flat','#reset'):
            page.locator(sel).hover(); before=page.evaluate(geometry)
            page.mouse.down(); held=page.evaluate(geometry);assert before==held,(width,sel,before,held)
            page.mouse.up();page.mouse.move(0,0)
            assert page.evaluate(geometry)==g,(width,sel,g,page.evaluate(geometry))
        page.click('#sharp'); assert page.locator('#readout').inner_text()=='+1'
        assert page.evaluate(geometry)==g
        page.click('#flat'); assert page.locator('#readout').inner_text()=='0'
        print('PASS viewport',width,'panel/wheel',g[10:12],'step optical lift',g[:2],'reset/display delta',g[8:10])
    page.click('#bypass'); assert page.locator('#bypass').get_attribute('data-fx-state')=='off'
    page.click('#sharp');page.click('#close');assert page.locator('#panel').is_hidden()
    page.click('#reopen'); assert page.locator('#readout').inner_text()=='+1'
    page.click('#reset'); assert page.locator('#readout').inner_text()=='0'
    page.locator('#wheel').press('End'); assert page.locator('#readout').inner_text()=='+6'
    page.locator('#wheel').press('Home'); assert page.locator('#readout').inner_text()=='−6'
    page.locator('#wheel').press('0'); assert page.locator('#readout').inner_text()=='0'
    assert not errors,errors
    page=browser.new_page(viewport={'width':1000,'height':500})
    page.on('pageerror',lambda e:errors.append(str(e)))
    page.set_content(path.read_text(encoding='utf-8'))
    page.click('#sharp')
    page.wait_for_function('keyControlDiagnostics().pos>0 && keyControlDiagnostics().pos<1')
    page.wait_for_function('keyControlDiagnostics().grip>0.03')
    page.wait_for_function('keyControlDiagnostics().selected===1 && !keyControlDiagnostics().animating')
    page.click('#reset');page.wait_for_function('keyControlDiagnostics().selected===0 && !keyControlDiagnostics().animating')
    r=page.locator('#marker').bounding_box(); x=r['x']+r['width']/2;y=r['y']+r['height']/2
    page.mouse.move(x,y);page.mouse.down();page.mouse.move(x-140,y,steps=14);page.wait_for_timeout(110);page.mouse.up()
    page.wait_for_function('keyControlDiagnostics().selected>=1 && !keyControlDiagnostics().animating')
    assert not errors,errors
    browser.close()
print('PASS: SHA256, six viewport geometries, shared hardware material, stable press/readout, step controls, bypass, close/reopen, reset, keyboard, continuous animation and grip drag; zero page errors (UI only).')
