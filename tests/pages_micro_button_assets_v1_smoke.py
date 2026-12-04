"""Physical micro-button PNG V1 — real DOM states and unchanged WIRE geometry."""
from pathlib import Path
import struct
import zlib
import subprocess
import sys
import tempfile
from playwright.sync_api import sync_playwright

ROOT=Path(__file__).resolve().parents[1]
ASSET=ROOT/'site/preview-v2/assets'
PAGE=ROOT/'site/preview-v2/index.html'
SQUARE='micro-hardware-17x17-2x4.png'
FORMAT='format-hardware-25x15-2x1.png'

def source_gate():
    for filename,wh in ((SQUARE,(34,68)),(FORMAT,(50,15))):
        png=(ASSET/filename).read_bytes()
        assert png[:8]==bytes.fromhex('89504e470d0a1a0a')
        assert struct.unpack('>II',png[16:24])==wh
        assert png[25]==6, 'Must preserve RGBA channel'
    css=(ASSET/'mixer-utility-controls.css').read_text()
    context=(ASSET/'mixer-contextual-buttons.css').read_text()
    assert css.count('!important')==0
    assert ':hover' not in css and 'filter:blur' not in css.replace(' ','')
    assert 'micro-hardware-17x17-2x4.png?v=fx-green-v21' in css
    assert 'format-hardware-25x15-2x1.png?v=fx-green-v21' in css
    # Cross-owner ID-level V6 selectors used to override the micro cap.
    # The contextual owner may supply only the existing hit envelope/focus;
    # the actual cap dimensions and PNG paint remain in the utility owner.
    assert not any('button.mx-util-key' in line and ('width:' in line or 'border-radius:' in line or 'background-image:' in line) for line in context.splitlines())
    assert '.mx-util-key[data-util-kind=' not in context

def pixel_geometry_gate():
    """The actual 17x17 artwork must be square—not square including an underbar."""
    def pixels(path):
        png=(ASSET/path).read_bytes()
        w,h=struct.unpack('>II',png[16:24])
        p=8
        blocks=[]
        while p<len(png):
            n=struct.unpack('>I',png[p:p+4])[0]
            if png[p+4:p+8]==b'IDAT': blocks.append(png[p+8:p+8+n])
            p+=n+12
        raw=zlib.decompress(b''.join(blocks))
        stride=1+w*4
        assert len(raw)==h*stride
        assert all(raw[y*stride]==0 for y in range(h))
        def at(x,y):
            i=y*stride+1+x*4
            return tuple(raw[i:i+4])
        return at
    px=pixels(SQUARE)
    neutral=[px(x,y) for y in range(17) for x in range(17)]
    for row in range(4):
        for col in (0,1):
            x0=col*17;y0=row*17
            assert all(px(x0+x,y0+y)[3]==255 for y in range(1,16)
                       for x in range(1,16)),(row,col,'cap face not 15x15')
            assert all(px(x0+8,y0+y)[3]==255 for y in (0,1,8,15,16)),(
                row,col,'detached lower ornament or shadow')
        assert neutral==[px(x,y+17*row) for y in range(17) for x in range(17)],(
            row,'colored inactive underbar')
    # The FX-only ON tile has a visible luminous mint face, not dull teal.
    green=px(17+8,8)
    assert green[1]>=205 and green[1]-green[0]>=60 and green[1]-green[2]>=55,(
        'FX power active face is not bright green',green)
    fmt=pixels(FORMAT)
    for col in (0,1):
        assert all(fmt(col*25+x,y)[3]==255 for y in range(1,14)
                   for x in range(1,24)),(col,'format surface not full height')

def state(el):
    return el.evaluate("""el=>{
       const r=el.getBoundingClientRect(),s=getComputedStyle(el);
       return {x:r.x,y:r.y,w:r.width,h:r.height,
         bg:s.backgroundImage,pos:s.backgroundPosition,size:s.backgroundSize,
         color:s.color,shadow:s.boxShadow,transform:s.transform,
         duration:s.transitionDuration,alpha:s.backgroundColor,radius:s.borderRadius,
         pressed:el.getAttribute('aria-pressed'),led:s.getPropertyValue('--fx-led').trim(),face:getComputedStyle(el,'::after').backgroundImage,faceRadius:getComputedStyle(el,'::after').borderRadius};
    }""")

def stable(a,b):
    return all(abs(a[k]-b[k])<.1 for k in ('x','y','w','h'))

def test_page(browser,url,label):
    for width in (1366,1680,1920):
        page=browser.new_page(viewport={'width':width,'height':900})
        errors=[]
        page.on('pageerror',lambda e:errors.append(str(e)))
        page.goto(url)
        page.wait_for_selector('#tracks .strip[data-id="1"] .mx-util-key')
        row=page.locator('#tracks .strip[data-id="1"]')
        kinds=('fx-main','fx-slot','phase','format','fx-remove')
        before={}
        for kind in kinds:
            loc=row.locator('[data-util-kind="'+kind+'"]').first
            assert loc.count()==1,(label,width,kind)
            s=state(loc)
            recessed=label=='approved-png' and kind in ('fx-main','fx-slot','fx-remove')
            input_square=label=='approved-png' and kind in ('phase','format')
            if recessed:
                assert s['bg']=='none' and 'data:image/svg+xml' in s['face'] and 'radialGradient' in s['face'] and s['faceRadius']=='50%',(label,kind,s)
                assert s['led']==('#38f568' if s['pressed']=='true' else '#34393b'),(label,kind,s)
                if kind in ('fx-main','fx-slot'):
                    assert s['color']==('rgb(56, 245, 104)' if s['pressed']=='true' else 'rgb(155, 168, 174)'),(label,kind,s)
            elif input_square:
                assert 'linear-gradient' in s['bg'] and 'inset' in s['shadow'],(label,kind,s)
            else:
                assert (FORMAT if kind=='format' else SQUARE) in s['bg'],(label,kind,s)
            assert s['alpha']=='rgba(0, 0, 0, 0)',(label,kind,s)
            assert s['transform']=='none' and s['duration']=='0s',(label,kind,s)
            if not input_square: assert s['shadow']=='none',(label,kind,s)
            assert s['h']==(20 if input_square else 15 if kind=='format' else 24 if recessed else 17),(label,kind,s)
            assert s['w']==(20 if input_square else 25 if kind=='format' else (24 if recessed else 21 if label=='approved-png' else 17)),(label,kind,s)
            assert s['radius']==('2px' if input_square else '4px' if label=='approved-png' else '0px'),(label,kind,s)
            if not recessed and not input_square:
                assert s['pos'].startswith(('100%' if s['pressed']=='true' else '0%')+' '),(label,kind,s)
            before[kind]=s
            if not recessed and kind in ('fx-main','fx-slot') and s['pressed']=='true':
                assert s['color']=='rgb(22, 62, 43)',(label,width,kind,'active glyph must stay dark')
            if kind=='fx-remove':
                assert s['pressed'] is None,(label,width,'remove must never latch',s)
                expected_ink='rgb(193, 184, 187)' if recessed else 'rgb(164, 73, 78)'
                assert s['color']==expected_ink,(label,width,'delete idle ink',s)
        if label=='approved-png':
            polarity=row.locator('.route-top [data-util-kind="phase"]')
            assert polarity.count()==1 and polarity.get_attribute('aria-label')=='Phase invert (reverse polarity)'
            assert polarity.locator('svg').get_attribute('viewBox')=='0 0 16 16'
            assert polarity.locator('svg path').count()==2 and polarity.locator('svg path').first.get_attribute('fill-rule')=='evenodd'
            assert row.locator('.route-top .route-indicator').count()==0
        for kind in ('fx-main','phase','format'):
            loc=row.locator('[data-util-kind="'+kind+'"]').first
            old=loc.get_attribute('aria-pressed')
            loc.click()
            loc=row.locator('[data-util-kind="'+kind+'"]').first
            on=state(loc)
            assert on['pressed']!=old,(label,kind,on)
            if label=='approved-png' and kind=='fx-main':
                assert on['led']==('#34393b' if old=='true' else '#38f568'),(label,kind,on)
            elif label=='approved-png' and kind in ('phase','format'):
                assert on['bg']!=before[kind]['bg'],(label,kind,on)
            else:
                assert on['pos'].startswith(('0%' if old=='true' else '100%')+' '),(label,kind,on)
            assert stable(before[kind],on),(label,kind,'ON displaced physical key')
            if label!='approved-png' and kind=='fx-main' and on['pressed']=='true':
                assert on['color']=='rgb(22, 62, 43)',(label,kind,'white icon on green cap',on['color'])
            loc.click()
            off=state(row.locator('[data-util-kind="'+kind+'"]').first)
            assert off['pressed']==old and stable(before[kind],off),(label,kind,off)
        # Preserve the historical icon; the deployed micro delete is a bold X.
        trash_path='M9.4,16.5L12,13.9l2.6,2.6L16,15.1l-2.6-2.6L16,9.9L14.6,8.5L12,11.1L9.4,8.5L8,9.9l2.6,2.6L8,15.1l1.4,1.4ZM7,21q-0.82,0-1.41-0.59T5,19V6H4V4H9V3h6V4h5V6H19V19q0,0.82-0.59,1.41T17,21H7ZM17,6H7V19H17V6ZM7,6V19V6Z'
        glyph=row.locator('[data-util-kind="fx-remove"] svg path').first
        if label=='approved-png':
            assert glyph.get_attribute('d')=='M6 6l12 12M18 6L6 18'
            for kind, size, path in (('fx-main',13.5,'M7 5.5a9 9 0 1 0 10 0M12 2v10'),
                                     ('fx-slot',13.5,'M7 5.5a9 9 0 1 0 10 0M12 2v10'),
                                     ('fx-remove',14,'M6 6l12 12M18 6L6 18')):
                icon=row.locator('[data-util-kind="'+kind+'"] svg').first
                actual=icon.evaluate("""e=>{
                    const r=e.getBoundingClientRect(),b=e.parentElement.getBoundingClientRect(),
                      p=e.querySelector('path'),s=getComputedStyle(p),bb=p.getBBox(),
                      ctm=p.getScreenCTM(),ink=new DOMPoint(bb.x+bb.width/2,bb.y+bb.height/2).matrixTransform(ctm),
                      face=getComputedStyle(e.parentElement,'::after');
                    return {w:r.width,h:r.height,path:p.getAttribute('d'),stroke:s.strokeWidth,
                      cap:s.strokeLinecap,fill:s.fill,
                      dx:r.x+r.width/2-b.x-b.width/2,dy:r.y+r.height/2-b.y-b.height/2,
                      inkX:ink.x-b.x-b.width/2,inkY:ink.y-b.y-b.height/2,
                      face:[face.width,face.height,face.left,face.top,face.transform]};
                }""")
                assert abs(actual['w']-size)<.05 and abs(actual['h']-size)<.05,(width,kind,actual)
                assert (actual['path'],actual['stroke'],actual['cap'],actual['fill'])==(path,'3.2px','round','none'),(width,kind,actual)
                assert max(abs(actual[k]) for k in ('dx','dy','inkX','inkY'))<=.1,(width,kind,'off-centre SVG/painted path',actual)
                assert actual['face'][:2]==['22px','22px'] and actual['face'][4]=='matrix(1, 0, 0, 1, -11, -11)',(width,kind,actual)
            if width==1680:
                page.screenshot(path='pages-native-micro-assets-1680.png')
        else:
            assert glyph.get_attribute('d')==trash_path,(label,width,'historical trash graphic drift')
        # Remove is NEVER latched. It shows a brief red pressed frame.
        remove=row.locator('[data-util-kind="fx-remove"]').first
        box=remove.bounding_box()
        page.mouse.move(box['x']+box['width']/2,box['y']+box['height']/2)
        page.mouse.down()
        held=state(remove)
        if label=='approved-png':
            assert held['led']=='#e83c48' and held['color']=='rgb(255, 115, 123)',(label,'remove red only while pressed',held)
            assert held['bg']=='none' and '%23e83c48' in held['face'],(label,'red recess actually rendered',held)
            assert held['pressed'] is None,(label,'remove must never latch',held)
        else:
            assert held['pos'].startswith('100% '),(label,'remove momentary',held)
            assert held['color']=='rgb(255, 255, 255)',(label,'remove pressed icon',held['color'])
        assert stable(before['fx-remove'],held)
        if label=='approved-png':
            # Releasing outside the action cancels a press and restores the
            # neutral material, with no lost insert or persisted red state.
            count=row.locator('[data-util-kind="fx-remove"]').count()
            page.mouse.move(0,0)
            page.mouse.up()
            assert row.locator('[data-util-kind="fx-remove"]').count()==count
            released=state(remove)
            assert released['led']=='#34393b' and released['pressed'] is None, released
            assert stable(before['fx-remove'],released)
            # The existing delete action still removes exactly one effect.
            remove.click()
            assert row.locator('[data-util-kind="fx-remove"]').count()==count-1
        else:
            page.mouse.up()
        assert page.locator('#tracks .strip[data-id="1"] .wire-node-out').count()==1
        assert page.locator('#tracks .strip[data-id="3"] .wire-node-in').count()==1
        assert page.locator('#wireLayer').count()==1
        toolbar=page.locator('#sofToggle')
        if page.locator('.armix-ribbon-tabs').count():
            assert toolbar.evaluate("el=>getComputedStyle(el).borderRadius")== '15px', (label,'ribbon control lost rounded material')
        else:
            assert 'gradient' in state(toolbar)['bg'],(label,'flexible toolbar material replaced')
        mute=page.locator('#tracks .strip[data-id="1"] [data-hw-kind="mute"]')
        assert mute.count()==1,(label,'approved M/S/P removed')
        assert not errors,(label,width,errors)
        page.close()

def main():
    source_gate()
    pixel_geometry_gate()
    with tempfile.TemporaryDirectory(prefix='arsonmix-micro-') as temp:
        dist=Path(temp)/'pages'
        subprocess.run([sys.executable,str(ROOT/'scripts/build_pages.py'),
            '--out',str(dist),'--sha','micro-qa','--branch','pr'],
            cwd=ROOT,check=True,capture_output=True,text=True)
        # Only /preview/ publishes a mixer; old routes are redirects only.
        assets=dist/'preview/assets'
        for png in (SQUARE,FORMAT):
            assert (assets/png).read_bytes()==(ASSET/png).read_bytes(),png
        for legacy in ('preview-v2','preview-buttons','preview-v33','preview-v34'):
            assert sorted(x.name for x in (dist/legacy).iterdir())==['index.html']
        with sync_playwright() as p:
            browser=p.chromium.launch(headless=True)
            test_page(browser,PAGE.as_uri(),'internal-source')
            test_page(browser,(dist/'preview/index.html').as_uri(),'approved-png')
            browser.close()
    print('PASS micro RGBA frames, state depth, no movement, dynamic label and WIRE preservation')

if __name__=='__main__':main()
