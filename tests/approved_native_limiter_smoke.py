"""Actual assembled mixer WebGUI; test-only native contract fixture.
No claim of native audio, WebView2 or listening from Chromium.
"""
import base64, copy, importlib.util, io, math, struct, tempfile
from PIL import Image
from pathlib import Path
from playwright.sync_api import sync_playwright
from approved_native_wire_gain_smoke import snapshot, emit, SOURCE
from approved_native_offline_logical_smoke import snapshot as logical_snapshot
ROOT=Path(__file__).resolve().parents[1]
ID="armix.builtin.limiter.v1"
INSTANCE="limiter-native-1"
DEFAULT={"gainDb":0,"ceilingDb":-1,"releaseMs":180,"style":0,"autoRelease":True}
PRESETS=[{"id":"balanced-live-stream","name":"Balanced Live Stream","settings":DEFAULT},
         {"id":"punchy-drums","name":"Punchy Drums","settings":{**DEFAULT,"style":1,"releaseMs":100}}]
def main():
    spec=importlib.util.spec_from_file_location("bundle",ROOT/"scripts/build_approved_native_gui.py")
    bundle=importlib.util.module_from_spec(spec);spec.loader.exec_module(bundle)
    with tempfile.TemporaryDirectory(prefix="limiter-web-") as directory,sync_playwright() as pw:
        out=Path(directory);bundle.stage(out)
        browser=pw.chromium.launch(headless=True)
        for width,height,dpr in [(1366,768,1),(1000,700,1.25),(820,650,1.5)]:
            page=browser.new_page(viewport={"width":width,"height":height},device_scale_factor=dpr)
            errors=[];page.on("pageerror",lambda e:errors.append(str(e)))
            page.add_init_script("""window.__nativeListeners=new Map();
             window.__nativeIntents=[];window.__actions=[];
             window.__JUCE__={backend:{
               emitEvent(name,payload){if(name==='arMixAction')window.__actions.push(payload);if(name==='arMixConsoleIntent')window.__nativeIntents.push(payload);},
               addEventListener(name,fn){const old=window.__nativeListeners.get(name);
                window.__nativeListeners.set(name,old?p=>{old(p);fn(p);}:fn);}}};""")
            page.goto((out/"index.html").as_uri())
            page.wait_for_function("()=>window.ArSonMixNativeLimiter&&window.__ARMIX_NATIVE_M2__?.enabled")
            cold_panel=page.locator("#mxNativeLimiter")
            assert cold_panel.count()==1 and cold_panel.is_hidden()
            assert cold_panel.locator("[title]").count()==0
            assert cold_panel.locator(".mx-lim-meta").get_attribute("aria-description")=="0 added audio samples"
            state=snapshot()
            state["graph"]["channels"][0]["fxRackBypassed"]=False
            state["graph"]["channels"][0]["inserts"]=[{"id":INSTANCE,"catalogId":ID,"name":"Limiter","bypassed":False}]
            state["mixerSession"]["channels"]=copy.deepcopy(state["graph"]["channels"])
            emit(page,"arMixConsoleSnapshot",state)
            page.locator('.fxslot-row[data-insert-id="'+INSTANCE+'"] [data-action="openPlugin"]').click()
            panel=page.locator("#mxNativeLimiter");panel.wait_for(state="visible")
            last_ids={}
            def request(kind):
                page.wait_for_function("p=>window.__actions.some(x=>x.action===p[0]&&x.requestId!==p[1]) && window.__actions.filter(x=>x.action===p[0]).at(-1).requestId!==p[1]",arg=[kind,last_ids.get(kind)])
                action=page.evaluate("k=>window.__actions.filter(x=>x.action===k).at(-1)",kind)
                last_ids[kind]=action["requestId"]
                return action
            settings=copy.deepcopy(DEFAULT)
            delivery={"profile":0,"customLufs":-16,"customDbtp":-1,"outputLock":False}
            preset_index=0
            pinned=False
            user_id="e5366247-716f-4bc4-9ee9-d631b5d0d8aa"
            bin_index=0
            handler_times=[]
            def reply(values,gr=0,batch=1,rows_override=None,tp=-.7,max_tp=-.4,segment="1",seconds=4,read_override=None,native_pending=False):
                nonlocal bin_index
                rows=[]
                for _ in range(batch):
                    bin_index+=1
                    if batch==1: driven=gr-1; reduction=gr; output=-1
                    else:
                        # Explicitly synthetic fixture envelopes, not measured audio.
                        driven=-28+35*abs(math.sin(bin_index*.151)*math.cos(bin_index*.393))
                        reduction=max(0,driven+1);output=driven-reduction
                    rows.append({'driven':driven,'output':output,'gr':reduction,'frames':960,'generation':'1','inputL':driven-values['gainDb'],'inputR':driven-values['gainDb']-5,'outputL':output,'outputR':output-5})
                if rows_override is not None: rows=rows_override
                read=read_override if read_override is not None else request("nativeLimiterSnapshot")
                packet={**read,"status":"ACCEPTED","settings":values,"preset":preset_index,"delivery":delivery,
                        "pending":native_pending,"pinned":pinned,"sampleRate":48000,"addedLatencySamples":0,
                        "metadata":{"presets":PRESETS,"targets":[{"name":"Balanced","lufs":-16,"dbtp":-1}]},
                        "meter":rows,
                        "analysis":{"state":"measured","generation":"1","segment":segment,"gaps":"0","seconds":seconds,"m":-15,"s":-16,"i":-16,"tp":tp,"maxTp":max_tp,"lra":2,
                                    **{k+"Valid":True for k in ["m","s","i","tp","maxTp","lra"]}}}
                elapsed=page.evaluate("""p=>{const t=performance.now();window.__nativeListeners.get("arMixBuiltinLimiterSnapshot")(p);return performance.now()-t;}""",packet)
                handler_times.append(elapsed)
                return read
            reply(settings,0)
            gain=panel.locator('[data-knob="thresholdDb"] input') # Effective threshold, stored native gain remains canonical
            drive=panel.locator('[data-knob="gainDb"] input')
            gain.wait_for(state="visible")
            page.wait_for_function("()=>document.querySelector('#mxNativeLimiter [data-knob=thresholdDb] input').value==='-1'")
            assert panel.locator("[title]").count()==0, "Limiter readback recreated a hover tooltip"
            assert "Effective input threshold" in panel.locator('[data-knob="thresholdDb"] [role="slider"]').get_attribute("aria-description")
            assert panel.locator("img").count()==4
            assert panel.locator("img").evaluate_all("imgs=>imgs.every(i=>i.complete&&i.naturalWidth>0)")
            assert panel.locator("canvas").evaluate("c=>c.width>100&&c.height>100")
            # Geometry is a contract, not a visual guess: common dial, label and readout rows.
            def aligned(selector):
                boxes=panel.locator(selector).evaluate_all("es=>es.map(e=>{const r=e.getBoundingClientRect();return [r.x,r.y,r.width,r.height]})")
                assert len(boxes)==4,boxes
                assert max(x[1] for x in boxes)-min(x[1] for x in boxes)<=1,boxes
                return boxes
            dial_boxes=aligned(".mx-lim-dial")
            assert max(x[2] for x in dial_boxes)-min(x[2] for x in dial_boxes)<=1,dial_boxes
            assert min(x[2] for x in dial_boxes)>=66,dial_boxes
            aligned(".mx-lim-knob > label")
            aligned(".mx-lim-readout")
            # Real bundled fonts must load offline; merely naming a family is not proof.
            assert page.evaluate("""async()=>{const f=await Promise.all([
              document.fonts.load('700 11px "Armix Limiter Inter"','Limiter'),
              document.fonts.load('900 15px "Armix Limiter Doto"','-12.0 AUTO LUFS')]);
              return f.every(xs=>xs.length===1&&xs[0].status==='loaded');}"""),"both embedded typefaces must load"
            assert panel.locator(".mx-lim-readout input").first.evaluate("e=>getComputedStyle(e).textAlign==='center' && getComputedStyle(e).fontFamily.includes('Armix Limiter Doto')")
            assert panel.locator(".mx-lim-measure output").evaluate_all("es=>es.length===8&&es.every(e=>getComputedStyle(e).fontFamily.includes('Armix Limiter Doto'))"),"all meter and loudness numerals must use embedded digital face"
            assert panel.locator(".mx-lim-readout").evaluate_all("""es=>es.every(e=>{
              const r=e.getBoundingClientRect(),v=Array.from(e.children).filter(x=>!x.hidden).map(x=>x.getBoundingClientRect());
              return v.length>0&&Math.abs((v[0].left+v.at(-1).right-r.left-r.right)/2)<=2;
            })"""),"numeric value and unit group must be centered"
            assert panel.locator(".mx-lim-head").evaluate("e=>getComputedStyle(e).borderBottomWidth==='0px' && getComputedStyle(e).backgroundImage.includes('geq31-brushed-metal')")
            assert panel.locator(".mx-lim-statusbar .mx-lim-status").count()==1
            assert panel.locator(".mx-lim-style").evaluate("e=>getComputedStyle(e).columnGap==='1px' && getComputedStyle(e).paddingLeft==='1px'")
            assert panel.locator(".mx-lim-style").evaluate("""e=>{const b=e.getBoundingClientRect(),keys=Array.from(e.querySelectorAll('button')).map(x=>x.getBoundingClientRect());return keys.length===3&&keys.every(k=>k.top-b.top<=2.5&&b.bottom-k.bottom<=2.5)&&keys.slice(1).every((k,i)=>k.left-keys[i].right<=1.5);}"""),"mechanical caps stay close to bezel without lower cavity"
            assert panel.locator(".mx-lim-tools [data-preset],.mx-lim-tools .mx-fxp-button").evaluate_all("es=>es.length===3&&es.every(e=>{const s=getComputedStyle(e);return s.boxShadow==='none'&&s.backgroundImage==='none'&&s.fontFamily.includes('Armix Limiter Inter');})"),"preset toolbar remains flat"
            font_mismatches=panel.locator(".mx-lim-legend,.mx-lim-legend span,.mx-lim-lcdfoot,.mx-lim-lcdfoot span,.mx-lim-reading,.mx-lim-tick-label,.mx-lim-unit").evaluate_all("es=>es.filter(e=>!getComputedStyle(e).fontFamily.includes('Armix Limiter Doto')).map(e=>[e.className,e.textContent,getComputedStyle(e).fontFamily])")
            assert not font_mismatches,font_mismatches
            assert panel.locator(".mx-lim-auto-switch").evaluate("e=>getComputedStyle(e).paddingTop==='2px' && e.querySelector('.mx-lim-toggle-thumb').getBoundingClientRect().height===20")
            assert panel.locator(".mx-lim-auto-switch").evaluate("e=>getComputedStyle(e).boxShadow.startsWith('inset') || getComputedStyle(e).boxShadow.includes('inset')")
            assert panel.locator(".mx-lim-measure .meter-box").evaluate_all("es=>es.every(e=>getComputedStyle(e).borderTopWidth==='0px'&&getComputedStyle(e).borderRadius==='0px')")
            assert panel.locator(".mx-lim-main-readout").evaluate("e=>{const r=e.getBoundingClientRect(),p=e.closest('.mx-lim-measure').getBoundingClientRect();return p.bottom-r.bottom<=9&&p.bottom>=r.bottom;}")

            assert panel.locator(".mx-lim-readout .mx-lim-unit").count()==4
            assert panel.locator(".mx-lim-knob > .mx-lim-unit").count()==0
            assert panel.locator(".mx-lim-head [data-style]").count()==3
            # Wide instrument: separate power (audio action) from close (editor action).
            header_geometry=panel.locator(".mx-lim-head").evaluate("""e=>{const r=s=>e.querySelector(s).getBoundingClientRect(),h=e.getBoundingClientRect(),st=r('.mx-lim-style'),p=r('.armix-builtin-fx-power'),c=r('.armix-builtin-fx-close');return {styleLeft:st.left-h.left,styleRight:st.right,powerLeft:p.left,gap:c.left-p.right,closeInset:h.right-c.right,aligned:Math.abs(p.top-c.top)<=1};}""")
            # Owner-approved compact spacing: give the preset group breathing room,
            # without moving the character selector or the caption buttons.
            preset_gap=panel.locator(".mx-lim-head").evaluate("""e=>{const c=e.querySelector('.mx-lim-channel').getBoundingClientRect(),p=e.querySelector('[data-preset]').getBoundingClientRect();return p.left-c.right;}""")
            assert 17<=preset_gap<=20,preset_gap
            assert 480<=header_geometry["styleLeft"]<=510 and header_geometry["styleRight"]<=header_geometry["powerLeft"],header_geometry
            assert 8<=header_geometry["gap"]<=12 and 0<=header_geometry["closeInset"]<=14 and header_geometry["aligned"],header_geometry
            assert panel.locator(".mx-lim-lcd .mx-lim-meter").count()==0
            assert panel.locator(".mx-lim-measure .meter-box").evaluate_all("es=>es.length===3&&es.every(e=>e.clientHeight>=240)")
            assert panel.locator(".mx-lim-measure").evaluate("e=>Math.abs(e.getBoundingClientRect().bottom-e.parentElement.getBoundingClientRect().bottom)<2")
            assert panel.locator("[data-auto]").get_attribute("role")=="switch"
            assert panel.locator("[data-auto]").is_checked()
            assert panel.locator('[data-knob="releaseMs"] .mx-lim-unit').is_hidden()
            assert "PROGRAM" not in panel.inner_text() and "Gain ↔ Threshold" not in panel.inner_text()
            assert panel.locator(".mx-lim-arc-core").count()==4
            assert panel.locator(".mx-lim-measure .mx-lim-loudness").count()==1
            assert panel.evaluate("p=>p.scrollWidth<=p.clientWidth+1"),"no horizontal overflow"
            # Text bounds, not merely the ruler container: protect actual tick glyphs from clipping.
            assert panel.locator(".mx-lim-tick-label").evaluate_all("""es=>es.length===21&&es.every(e=>{
              const range=document.createRange();range.selectNodeContents(e);
              const t=range.getBoundingClientRect(),scale=e.closest('.vu-scale').getBoundingClientRect();
              const box=e.closest('.meter-box').getBoundingClientRect();
              return t.width>0&&t.left>=scale.left-1&&t.right<=scale.right+1&&
                     t.left>=box.left-1&&t.right<=box.right+1&&t.top>=box.top-1&&t.bottom<=box.bottom+1;
            })"""),"meter tick glyphs must fit their ruler and housing"
            rails=panel.locator(".mx-lim-measure .meter-box").evaluate_all("""es=>es.map(e=>{const rect=n=>{const r=n.getBoundingClientRect();return {left:r.left,right:r.right,width:r.width,top:r.top,bottom:r.bottom};};return {name:e.closest('[data-meter]').dataset.meter,box:rect(e),led:rect(e.querySelector('.vu-bars')),ruler:rect(e.querySelector('.vu-scale'))};})""")
            assert len(rails)==3,rails
            for rail in rails:
                b,l,r=rail["box"],rail["led"],rail["ruler"]
                assert l["left"]>=b["left"]-1 and l["right"]<=r["left"]+1 and r["right"]<=b["right"]+1 and r["width"]>=27,rail
                assert abs(l["top"]-r["top"])<=1 and abs(l["bottom"]-r["bottom"])<=1,rail
                assert abs(l["width"]-(24 if rail["name"]=="GR" else 38))<=1,rail
            # Verify native Canvas actually uses cubic drawing, not only a CSS skin.
            page.evaluate("""()=>{const c=document.querySelector('#mxNativeLimiter canvas').getContext('2d');
              const original=c.bezierCurveTo;window.__limCubicCalls=0;
              c.bezierCurveTo=function(...args){window.__limCubicCalls++;return original.apply(this,args);};}""")
            library=request("nativeBuiltinFxUserPreset")
            assert library["operation"]=="list"
            emit(page,"arMixBuiltinFxPresetResult",{**library,"status":"OK","items":[{"id":user_id,"name":"Reference Clean","category":"My Presets"}]})
            assert panel.locator(".mx-fxp-save-as").is_enabled()
            assert gain.get_attribute("aria-label")=="THRESHOLD value"
            assert panel.locator(".mx-lim-advanced").get_attribute("open") is None
            gain.fill("-7.1");gain.press("Enter")
            edit=request("nativeLimiterCommand")
            assert edit["settings"]["gainDb"]==6.1 and edit["instanceId"]==INSTANCE
            emit(page,"arMixBuiltinLimiterAck",{**edit,"status":"QUEUED"})
            page.wait_for_timeout(80)
            settings["gainDb"]=struct.unpack("f",struct.pack("f",6.1))[0]
            preset_index=-1
            reply(settings,6)
            page.wait_for_function("()=>document.querySelector('#mxNativeLimiter .mx-lim-status').textContent==='Ready'")
            assert gain.input_value()=="-7.1" and drive.input_value()=="6.1"
            # Gain is a first-class mastering control, not an independent gain stage.
            for db,threshold in [(9,"-10"),(6.1,"-7.1")]:
                drive.fill(str(db));drive.press("Enter")
                command=request("nativeLimiterCommand")
                assert command["settings"]["gainDb"]==db and command["settings"]["ceilingDb"]==-1
                assert "thresholdDb" not in command["settings"]
                emit(page,"arMixBuiltinLimiterAck",{**command,"status":"QUEUED"})
                settings={**command["settings"]};reply(settings)
                page.wait_for_function("v=>document.querySelector(\'#mxNativeLimiter [data-knob=thresholdDb] input\').value===v",arg=threshold)
                assert drive.input_value()==str(db)
            # Changing ceiling retains native drive; threshold follows by the exact dB relation.
            ceiling=panel.locator('[data-knob="ceilingDb"] input')
            for ceiling_db,expected_threshold in [(-2,"-8.1"),(-1,"-7.1")]:
                ceiling.fill(str(ceiling_db));ceiling.press("Enter")
                command=request("nativeLimiterCommand")
                assert command["settings"]["ceilingDb"]==ceiling_db
                assert abs(command["settings"]["gainDb"]-6.1)<.001
                emit(page,"arMixBuiltinLimiterAck",{**command,"status":"QUEUED"})
                settings={**command["settings"]}
                reply(settings)
                page.wait_for_function("v=>document.querySelector('#mxNativeLimiter [data-knob=thresholdDb] input').value===v",arg=expected_threshold)
                assert float(gain.get_attribute("min"))==ceiling_db-18
                assert float(gain.get_attribute("max"))==ceiling_db+12
            # Header mechanical buttons are real native controls; test all three.
            for character in [1,2,0]:
                panel.locator(f'[data-style="{character}"]').click()
                command=request("nativeLimiterCommand")
                assert command["settings"]["style"]==character
                emit(page,"arMixBuiltinLimiterAck",{**command,"status":"QUEUED"})
                settings={**command["settings"]};reply(settings)
                page.wait_for_function("v=>Array.from(document.querySelectorAll('#mxNativeLimiter [data-style]')).some(e=>Number(e.dataset.style)===v && e.getAttribute('aria-pressed')==='true' && !e.disabled)",arg=character)
                assert panel.locator('[data-style][aria-pressed="true"]').count()==1
            # Capture the default operator surface before exercising secondary controls.
            for i in range(50):
                reply(settings,batch=8)
            assert page.evaluate("()=>window.__limCubicCalls>0"),"smooth peak path must render"
            panel.screenshot(path=f"limiter-hardware-primary-{width}-{dpr}.png")
            panel.locator(".mx-lim-advanced summary").click()
            panel.locator("[data-lock]").click()
            lock=request("nativeLimiterCommand")
            assert lock["operation"]=="delivery" and lock["delivery"]["outputLock"]
            delivery["outputLock"]=True
            emit(page,"arMixBuiltinLimiterAck",{**lock,"status":"APPLIED"})
            reply(settings)
            page.wait_for_function("()=>document.querySelector('#mxNativeLimiter [data-lock]').checked && document.querySelector('#mxNativeLimiter [data-preset]').disabled===false")
            panel.locator("[data-preset]").select_option("f:1")
            factory=request("nativeLimiterCommand")
            assert factory["operation"]=="preset" and factory["preset"]==1
            settings={**PRESETS[1]["settings"],"gainDb":settings["gainDb"],"ceilingDb":settings["ceilingDb"]}
            preset_index=1
            emit(page,"arMixBuiltinLimiterAck",{**factory,"status":"QUEUED"})
            reply(settings)
            page.wait_for_function("()=>document.querySelector('#mxNativeLimiter [data-preset]').value==='f:1'")
            assert gain.input_value()=="-7.1"
            panel.locator("[data-preset]").select_option("user:"+user_id)
            recall=request("nativeBuiltinFxUserPreset")
            assert recall["operation"]=="read" and recall["presetId"]==user_id
            user_settings={**DEFAULT,"gainDb":-3,"ceilingDb":-8,"autoRelease":False}
            emit(page,"arMixBuiltinFxPresetResult",{**recall,"status":"OK","settings":user_settings,"name":"Reference Clean"})
            user_edit=request("nativeLimiterCommand")
            assert user_edit["recall"] and abs(user_edit["settings"]["gainDb"]-6.1)<.001 and user_edit["settings"]["ceilingDb"]==-1
            settings={**user_edit["settings"]};preset_index=-1
            emit(page,"arMixBuiltinLimiterAck",{**user_edit,"status":"QUEUED"})
            reply(settings)
            page.wait_for_function("id=>document.querySelector('#mxNativeLimiter [data-preset]').value==='user:'+id",arg=user_id)
            assert panel.locator('[data-knob="releaseMs"] input').is_visible()
            assert not panel.locator("[data-auto]").is_checked()
            assert panel.locator('[data-knob="releaseMs"] .mx-lim-unit').inner_text()=="ms"
            assert panel.locator(".mx-lim-toggle-state").evaluate("e=>getComputedStyle(e,'::before').content")=='"OFF"'
            # Real pointer interaction with deliberately delayed ACK/readback.
            # Lock commands, not the hardware appearance of unrelated knobs.
            switch=panel.locator("[data-auto]")
            release=panel.locator('[data-knob="releaseMs"]')
            def knob_visual():
                return panel.evaluate("""p=>Array.from(p.querySelectorAll('.mx-lim-knob:not([data-knob=releaseMs])'),k=>{
                    const d=k.querySelector('.mx-lim-dial'),n=k.querySelector('input');
                    return [getComputedStyle(n).opacity,getComputedStyle(d.querySelector('.mx-lim-arc-active')).opacity,
                        getComputedStyle(d.querySelector('.mx-lim-arc-core')).opacity,
                        getComputedStyle(d.querySelector('.mx-lim-pointer')).transform,n.value,
                        d.getBoundingClientRect().width,d.getBoundingClientRect().height];
                })""")
            def switch_visual():
                return switch.evaluate("""e=>{
                    const host=e.closest('.mx-lim-auto-switch'),track=host.querySelector('.mx-lim-toggle-track');
                    return [getComputedStyle(host).outlineStyle,getComputedStyle(host).opacity,
                            getComputedStyle(e).opacity,getComputedStyle(e).outlineStyle,getComputedStyle(track).boxShadow];
                }""")
            before=knob_visual()
            assert all(v[:3]==["1","0.36","1"] for v in before),before
            assert release.locator(".mx-lim-arc-core").evaluate("e=>getComputedStyle(e).opacity")=="1"
            switch.click()
            auto=request("nativeLimiterCommand")
            assert auto["settings"]["autoRelease"]
            assert switch.is_disabled() and drive.is_disabled()
            assert knob_visual()==before,(before,knob_visual())
            assert switch_visual()[:4]==["none","1","0","none"],switch_visual()
            assert release.locator(".mx-lim-arc-core").evaluate("e=>getComputedStyle(e).opacity")=="0.13"
            # Old accepted state during the transaction must not flash controls.
            reply(settings)
            assert knob_visual()==before and switch.is_checked() and switch.is_disabled()
            assert switch_visual()[:4]==["none","1","0","none"]
            # Force a pre-ACK request, then deliver its obsolete reply after ACK.
            obsolete=request("nativeLimiterSnapshot")
            emit(page,"arMixBuiltinLimiterAck",{**auto,"status":"QUEUED"})
            reply(settings,read_override=obsolete)
            assert knob_visual()==before and switch.is_disabled() and switch.is_checked()
            settings={**auto["settings"]};preset_index=-1
            reply(settings)
            assert knob_visual()==before and drive.is_enabled() and switch.is_enabled()
            assert panel.locator(".mx-lim-auto-value").is_visible()
            assert switch.is_checked()
            assert panel.locator(".mx-lim-toggle-state").evaluate("e=>getComputedStyle(e,'::before').content")=='"ON"'
            assert panel.locator('[data-knob="releaseMs"] .mx-lim-unit').is_hidden()
            # Mouse focus itself has no outline (not just while disabled).
            switch.focus()
            assert switch_visual()[:4]==["none","1","0","none"]
            # Reverse toggle and rejection: only Release changes; roll back on ACK.
            switch.click()
            reverse=request("nativeLimiterCommand")
            assert not reverse["settings"]["autoRelease"] and switch.is_disabled()
            assert knob_visual()==before and switch_visual()[:4]==["none","1","0","none"]
            assert release.locator(".mx-lim-arc-core").evaluate("e=>getComputedStyle(e).opacity")=="1"
            emit(page,"arMixBuiltinLimiterAck",{**reverse,"status":"REJECTED","errorCode":"TEST_REJECTED"})
            assert switch.is_checked() and switch.is_enabled() and knob_visual()==before
            assert release.locator(".mx-lim-arc-core").evaluate("e=>getComputedStyle(e).opacity")=="0.13"
            reply(settings)
            # Tab navigation retains a neutral inset indication, not a blue outline.
            switch.focus();page.keyboard.press("Tab");page.keyboard.press("Shift+Tab")
            assert switch.evaluate("e=>document.activeElement===e && e.matches(':focus-visible')")
            assert switch_visual()[:4]==["none","1","0","none"],switch_visual()
            assert "2px" in switch_visual()[4],switch_visual()
            page.keyboard.press("Space")
            reverse=request("nativeLimiterCommand")
            assert not reverse["settings"]["autoRelease"] and knob_visual()==before
            emit(page,"arMixBuiltinLimiterAck",{**reverse,"status":"QUEUED"})
            settings={**reverse["settings"]};reply(settings)
            assert not switch.is_checked() and switch.is_enabled() and knob_visual()==before
            switch.click()
            auto=request("nativeLimiterCommand")
            assert auto["settings"]["autoRelease"] and knob_visual()==before
            emit(page,"arMixBuiltinLimiterAck",{**auto,"status":"QUEUED"})
            settings={**auto["settings"]};reply(settings)
            assert switch.is_checked() and knob_visual()==before
            print("LIMITER_AUTO_SWITCH_NO_FLASH_FOCUS_AND_ACK_PASS",flush=True)
            # Steady telemetry must not mutate hardware control attributes or power.
            page.evaluate("""()=>{window.__limMutations=0;const p=document.querySelector('#mxNativeLimiter');
              window.__limObserver=new MutationObserver(rs=>{window.__limMutations+=rs.length;});
              for(const n of p.querySelectorAll('.mx-lim-knob,.armix-builtin-fx-power'))
                window.__limObserver.observe(n,{attributes:true,subtree:true});}""")
            for i in range(8): reply(settings)
            assert page.evaluate("()=>{window.__limObserver.disconnect();return window.__limMutations}")==0
            if dpr==1:
                # No ACK: roll draft back without unlocking an unverified native transaction.
                switch.click()
                timed=request("nativeLimiterCommand")
                assert not timed["settings"]["autoRelease"]
                page.wait_for_function("()=>document.querySelector('#mxNativeLimiter .mx-lim-status').textContent.includes('Readback timeout')",timeout=6000)
                assert switch.is_checked() and switch.is_disabled() and knob_visual()==before
                emit(page,"arMixBuiltinLimiterAck",{**timed,"status":"APPLIED"})
                reply(settings,native_pending=True)
                assert switch.is_checked() and switch.is_disabled()
                reply(settings)
                assert switch.is_checked() and switch.is_enabled() and knob_visual()==before
                print("LIMITER_TIMEOUT_AND_STALE_RECEIPT_RECOVERY_PASS",flush=True)
            print("LIMITER_STEADY_CONTROL_DOM_ZERO_MUTATIONS_PASS",flush=True)
            panel.locator("[data-pin]").click()
            pin=request("nativeLimiterCommand");assert pin["operation"]=="pin" and pin["value"]
            pinned=True;emit(page,"arMixBuiltinLimiterAck",{**pin,"status":"APPLIED"});reply(settings)
            assert panel.locator("[data-pin]").is_checked()
            for i in range(50):
                reply(settings,batch=8)
            assert panel.locator('[data-meter="GR"] output').inner_text()!="—"
            assert panel.locator("[data-lane]").count()==5
            for side in ["input","output"]:
                left=float(panel.locator(f"[data-level={side}L]").inner_text())
                right=float(panel.locator(f"[data-level={side}R]").inner_text())
                assert abs(left-right-5)<.11,"stereo readbacks must remain independent"
            assert panel.locator("[data-history]").inner_text()=="3 s"
            assert float(panel.locator("[data-knob=gainDb] .mx-lim-dial").evaluate("e=>e.style.getPropertyValue('--arc')"))>0
            assert panel.locator('[data-key="i"] output').inner_text()=="-16.0"
            sorted_times=sorted(handler_times)
            print("WEBGUI_FIXTURE_SNAPSHOT_HANDLER_MS",width,dpr,"p50",sorted_times[len(sorted_times)//2],"p99",sorted_times[math.ceil(.99*len(sorted_times))-1],"max",max(sorted_times),flush=True)
            panel.locator(".mx-lim-advanced summary").click()
            assert panel.locator("[data-delivery]").is_hidden() and panel.locator("[data-pin]").is_hidden()
            assert gain.is_visible() and panel.locator('[data-meter="GR"]').is_visible()
            # Explicitly synthetic active limiting readback for visual evidence.
            reply(settings,gr=4.2)
            path=f"limiter-hardware-{width}-{dpr}.png"
            panel.screenshot(path=path)
            if dpr==1:
                # Compact visual evidence for remote review; exact PNG also uploaded.
                img=Image.open(path).convert("RGB");buf=io.BytesIO();img.save(buf,format="JPEG",quality=78,optimize=True)
                encoded=base64.b64encode(buf.getvalue()).decode("ascii")
                for i in range(0,len(encoded),4096):print("LIMITER_VISUAL_JPEG:"+encoded[i:i+4096],flush=True)
            # Verify held extrema, not just the last row of the received batch.
            if dpr==1:
                def meter_row(l,r,ol,orr,gr=0,generation="2"):
                    return {"driven":l,"output":ol,"gr":gr,"frames":960,"generation":generation,
                            "inputL":l,"inputR":r,"outputL":ol,"outputR":orr}
                def level(key): return panel.locator(f'[data-level="{key}"]').inner_text()
                # MAX TP lives inside a collapsed details disclosure. Chromium
                # innerText returns an empty string there even when the DOM value
                # is correct; test the actual readout text, not its visibility.
                def tp_level(key): return panel.locator(f'[data-key="{key}"] output').text_content()
                loud=meter_row(-2,-8,-1,-6,7)
                quiet=meter_row(-24,-30,-18,-24,1)
                reply(settings,rows_override=[loud,quiet],tp=.4,max_tp=.4,segment="2",seconds=5)
                assert level("inputL")=="-2.0" and level("inputR")=="-8.0"
                assert level("outputL")=="-1.0" and level("gr")=="7.0"
                assert tp_level("tp")=="0.4" and tp_level("maxTp")=="0.4",(tp_level("tp"),tp_level("maxTp"))
                import time
                start=time.monotonic()
                while time.monotonic()-start<.65:
                    reply(settings,rows_override=[quiet],tp=-10,max_tp=.4,segment="2",seconds=5+time.monotonic()-start)
                    assert level("inputL")=="-2.0" and tp_level("tp")=="0.4"
                while time.monotonic()-start<2.5:
                    reply(settings,rows_override=[quiet],tp=-10,max_tp=.4,segment="2",seconds=5+time.monotonic()-start)
                assert level("inputL")=="-24.0" and level("gr")=="1.0"
                assert tp_level("tp")=="-10.0" and tp_level("maxTp")=="0.4"
                silent=meter_row(None,None,None,None,generation="3")
                reply(settings,rows_override=[silent],tp=None,max_tp=None,segment="3",seconds=.2)
                assert level("inputL")=="−∞" and tp_level("tp")=="−∞" and tp_level("maxTp")=="−∞"
                page.wait_for_function("()=>document.querySelector('#mxNativeLimiter [data-level=inputL]').textContent==='—'")
                page.wait_for_function("()=>document.querySelector('#mxNativeLimiter [data-key=tp] output').textContent==='—'")
                print("LIMITER_NUMERIC_PEAK_HOLD_LIFECYCLE_PASS",flush=True)
            # Real registered editors share a bounded stacking and Escape owner.
            if dpr==1:
                state["graph"]["channels"][1]["fxRackBypassed"]=False
                state["graph"]["channels"][1]["inserts"]=[{"id":"peq-workspace-1","catalogId":"armix.builtin.channel-eq.v1","name":"PEQ","bypassed":False}]
                state["mixerSession"]["channels"]=copy.deepcopy(state["graph"]["channels"])
                emit(page,"arMixConsoleSnapshot",state)
                assert page.evaluate("""()=>{const v=window.__ARMIX_NATIVE_M2__,s=window.__ARMIX_NATIVE_SCOPE__;
                  const t=s.tracks.find(x=>v.nativeIdFor(x)==='9007199254740995');
                  if(!t)return false;window.ArSonMixNativeEq.open(t,0);return true;}""")
                eq=page.locator("#mxNativePeq");eq.wait_for(state="visible")
                assert page.evaluate("()=>window.ArSonMixFxWorkspace.raise(document.getElementById('mxNativePeq'))")
                assert page.evaluate("()=>window.ArSonMixFxWorkspace.activeEditor().id")== "mxNativePeq"
                assert page.evaluate("()=>+getComputedStyle(document.getElementById('mxNativePeq')).zIndex>+getComputedStyle(document.getElementById('mxNativeLimiter')).zIndex")
                assert page.evaluate("()=>window.ArSonMixFxWorkspace.raise(document.getElementById('mxNativeLimiter'))")
                assert page.evaluate("()=>window.ArSonMixFxWorkspace.activeEditor().id")== "mxNativeLimiter"
                assert page.evaluate("()=>+getComputedStyle(document.getElementById('mxNativeLimiter')).zIndex<10018")
                page.keyboard.press("Escape")
                assert panel.is_hidden() and eq.is_visible()
                page.keyboard.press("Escape")
                assert eq.is_hidden()
            else:
                panel.locator(".armix-builtin-fx-close").click()
            assert panel.is_hidden()
            before=page.evaluate("()=>window.__actions.filter(x=>x.action==='nativeLimiterSnapshot').length")
            page.wait_for_timeout(300)
            assert page.evaluate("()=>window.__actions.filter(x=>x.action==='nativeLimiterSnapshot').length")==before
            # Exercise actual browser editor lifecycle on the same admitted insert.
            if dpr==1:
                for i in range(200):
                    assert page.evaluate("""()=>{const v=window.__ARMIX_NATIVE_M2__,s=window.__ARMIX_NATIVE_SCOPE__;
                     const t=s.tracks.find(x=>v.nativeIdFor(x)==='SOURCE_PLACEHOLDER');return !!t&&window.ArSonMixNativeLimiter.open(t,0);}""".replace("SOURCE_PLACEHOLDER",SOURCE))
                    page.evaluate("()=>window.ArSonMixNativeLimiter.close()")
                assert panel.is_hidden()
                assert page.locator("#mxNativeLimiter").count()==1
                before=page.evaluate("()=>window.__actions.filter(x=>x.action==='nativeLimiterSnapshot').length")
                page.wait_for_timeout(300)
                assert page.evaluate("()=>window.__actions.filter(x=>x.action==='nativeLimiterSnapshot').length")==before
                # An unchanged offline insert must refresh on graph revision change.
                # No native PCM is implied by this logical fixture.
                page.reload()
                page.wait_for_function("()=>window.ArSonMixNativeLimiter&&window.__ARMIX_NATIVE_M2__?.enabled")
                last_ids.clear()
                logical=logical_snapshot("1")
                logical["logicalMixer"]["graph"]["channels"][0]["inserts"]=[
                    {"id":INSTANCE,"catalogId":ID,"name":"Limiter","bypassed":False}]
                emit(page,"arMixConsoleSnapshot",logical)
                page.wait_for_function("()=>document.documentElement.dataset.armixNativeAuthority==='logical-editable'")
                page.locator('.fxslot-row[data-insert-id="'+INSTANCE+'"] [data-action="openPlugin"]').click()
                panel.wait_for(state="visible")
                read=request("nativeLimiterSnapshot")
                assert read["deviceEpoch"]=="0" and read["graphRevision"]=="1"
                def offline_packet(req,gain_db):
                    return {**req,"status":"ACCEPTED","settings":{**DEFAULT,"gainDb":gain_db},
                            "preset":-1,"delivery":delivery,"pending":False,"pinned":False,
                            "sampleRate":48000,"addedLatencySamples":0,
                            "metadata":{"presets":PRESETS,"targets":[{"name":"Balanced","lufs":-16,"dbtp":-1}]}}
                old=offline_packet(read,2)
                emit(page,"arMixBuiltinLimiterSnapshot",old)
                page.wait_for_function("()=>document.querySelector('#mxNativeLimiter [data-knob=thresholdDb] input').value==='-3'")
                before=page.evaluate("()=>window.__actions.filter(x=>x.action==='nativeLimiterSnapshot').length")
                page.wait_for_timeout(200)
                assert page.evaluate("()=>window.__actions.filter(x=>x.action==='nativeLimiterSnapshot').length")==before
                logical["logicalMixer"]["revision"]="2"
                logical["logicalMixer"]["graph"]["revision"]="2"
                logical["logicalMixer"]["graph"]["rosterRevision"]="2"
                emit(page,"arMixConsoleSnapshot",logical)
                fresh=request("nativeLimiterSnapshot")
                assert fresh["graphRevision"]=="2" and fresh["deviceEpoch"]=="0",fresh
                assert gain.is_disabled(),"old accepted settings must not authorize edits"
                emit(page,"arMixBuiltinLimiterSnapshot",old)
                assert gain.is_disabled(),"late old-revision snapshot must not re-enable controls"
                emit(page,"arMixBuiltinLimiterSnapshot",offline_packet(fresh,4))
                page.wait_for_function("()=>document.querySelector('#mxNativeLimiter [data-knob=thresholdDb] input').value==='-5'")
                assert gain.is_enabled() and panel.locator("[data-pin]").is_disabled()
                panel.locator(".armix-builtin-fx-close").click()
            assert not errors,errors
            page.close()
        browser.close()
    print("PASS assembled Limiter hardware editor, PNG decode, native fixture readback/ACK, actual mixer meter reuse and closed polling")
if __name__=="__main__":main()
