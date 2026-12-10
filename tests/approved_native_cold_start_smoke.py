"""Real compiled DOM: hide reference G0, first drag without OUT priming, first native
FX picker insert on original CH with structural=false, then vendor editor.
Backend isolation is emulated; actual latency/sample evidence is CTest.
"""
import copy
import importlib.util
import json
from pathlib import Path
import tempfile
from playwright.sync_api import sync_playwright
from native_event_fixture import NATIVE_EVENTS
from approved_native_wire_gain_smoke import snapshot, emit, ack, SOURCE, RECEIVER, MAIN, open_audio_io_command, open_verified_audio_io, select_ribbon_workflow, open_menu_category

ROOT = Path(__file__).resolve().parents[1]


def drag(page, source, destination):
    a = page.locator(f'#tracks .strip[data-id="{source}"] .wire-node-out').bounding_box()
    b = page.locator(f'#tracks .strip[data-id="{destination}"] .wire-node-in').bounding_box()
    assert a and b
    page.mouse.move(a['x'] + a['width']/2, a['y'] + a['height']/2)
    page.mouse.down()
    page.mouse.move(b['x'] + b['width']/2, b['y'] + b['height']/2, steps=12)
    page.mouse.up()


def verify_workspace_restore(browser, out):
    """Exercise the actual assembled GUI and all mounted banks, with emulated native transport."""
    page = browser.new_page(viewport={'width':1366,'height':768})
    errors=[]
    page.on('pageerror', lambda e: errors.append(str(e)))
    page.add_init_script(NATIVE_EVENTS + """window.__events=[];
      window.__JUCE__={backend:{emitEvent(name,payload){window.__events.push({name,payload});},
        ...window.__nativeListenerMethods}};""")
    page.goto((out/'index.html').as_uri())
    page.wait_for_function('()=>window.__ARMIX_NATIVE_M2__?.enabled')
    state=snapshot()
    state['workspaceGeneration']='1'
    g=state['graph']
    g['capabilities']['supportedOps'].append('SET_FADER')
    base=copy.deepcopy(g['channels'][0])
    rows=[]
    for i in range(12):
        row=copy.deepcopy(base)
        row.update(id=str(9007199254741100+i),name=f'Restore {i+1:02d}')
        row['controls']['faderDb']=-60
        rows.append(row)
    master=g['channels'][-1]
    master['controls']['faderDb']=-60
    g['channels']=rows+[master]
    g['edges']=[dict(edgeId=str(9223372036854775900+i),tap='POST_FADER',
        enabled=True,signalKind='AUDIO',primaryOutput=True,gainLinear=1,
        **{'from':row['id'],'to':MAIN}) for i,row in enumerate(rows)]
    g['destinations']=[{k:row[k] for k in ('id','role','name')} for row in g['channels']]
    state['mixerSession'].update(channels=copy.deepcopy(g['channels']),main={'db':-60,'mute':False})
    emit(page,'arMixConsoleSnapshot',state)
    strip=page.locator("#tracks .strip .strip-identity-top").first
    strip.click(button="right")
    page.get_by_role("menuitem",name="Latency Check").click()
    card=page.get_by_role("dialog",name="Latency Check")
    assert card.is_visible()
    assert card.locator("[data-latency-advanced]").get_attribute("open") is None
    assert not card.get_by_role("button",name="Device RTL…").is_visible()
    request=page.evaluate("""()=>window.__events.map(e=>e.payload)
        .filter(p=>p?.action?.startsWith('latencyCheck')).at(-1)""")
    assert request['action']=="latencyCheckRead" and request['channelId']==rows[0]['id']
    main=dict(key="15",name="MAIN",role="MAIN",first=0,last=0,firstFx=0,firstPdc=0)
    bus=dict(key="20",name="BUS",role="BUS",first=256,last=256,firstFx=0,firstPdc=256)
    data=dict(channel="CH 01",paths=[main,bus],path=main,rack=[],
              device="ASIO Fixture",rate=48000,buffer=64,driver=304)
    emit(page,"arMixLatencyCheck",dict(requestId=request['requestId'],state="SNAPSHOT",data=data))
    assert "Graph latency · 0.00 ms" in card.inner_text()
    assert card.locator("[data-latency-path]").is_visible()
    card.get_by_role("button",name="Copy Result").click()
    assert page.evaluate("()=>window.__events.at(-1).payload.action")=="latencyCheckCopy"
    card.get_by_label("Destination").select_option("20")
    read_bus=page.evaluate("()=>window.__events.at(-1).payload")
    assert read_bus['action']=="latencyCheckRead" and read_bus['key']=="20"
    emit(page,"arMixLatencyCheck",dict(requestId=read_bus['requestId'],state="SNAPSHOT",data={**data,'path':bus}))
    assert card.get_by_role("button",name="Measure & Copy").is_disabled()
    card.get_by_label("Destination").select_option("15")
    read_main=page.evaluate("()=>window.__events.at(-1).payload")
    emit(page,"arMixLatencyCheck",dict(requestId=read_main['requestId'],state="SNAPSHOT",data=data))
    card.get_by_role("button",name="Measure & Copy").click()
    measure=page.evaluate("()=>window.__events.at(-1).payload")
    assert measure['action']=="latencyCheckMeasure" and measure['key']=="15"
    assert measure['physical'] is False
    emit(page,"arMixLatencyCheck",dict(requestId=measure['requestId'],state="CAPTURING",message="Observing"))
    # Other native bridge traffic can follow Escape (focus or workspace
    # readback). Verify cancellation of this measurement, not the last event.
    before_escape = page.evaluate("()=>window.__events.length")
    page.keyboard.press("Escape")
    assert not card.is_visible()
    escape_events = page.evaluate("(start)=>window.__events.slice(start)", before_escape)
    cancellations = [
        e["payload"] for e in escape_events
        if e["name"] == "arMixAction" and e["payload"].get("action") == "latencyCheckCancel"
    ]
    assert len(cancellations) == 1, escape_events
    assert cancellations[0]["requestId"] == measure["requestId"], escape_events
    assert cancellations[0]["key"] == measure["key"], escape_events
    open_verified_audio_io(page,state,"performance")
    page.locator("[data-perf-open]").click()
    monitor=page.get_by_role("dialog",name="Performance Monitor")
    assert monitor.is_visible()
    assert page.evaluate("()=>!window.__events.some(e=>e.payload?.action==='performanceStart')")
    monitor.locator("[data-perf-live]").click()
    perf=page.evaluate("()=>window.__events.map(e=>e.payload).filter(p=>p?.action==='performanceStart').at(-1)")
    assert perf['workspaceGeneration']=='1'
    payload=dict(config=dict(rate=48000),seconds=2,cpu=1.5,ram=120,
        callback=dict(calls=1500,loadPct=5,headroomPct=95,over=0),rows=[
        dict(instance="fixture-a",name="Small FX",channel="CH 01",state="ENABLED",declaredSamples=48,stats=dict(avgUs=2,p99Us=4,peakUs=5,totalUs=20,loadPct=.1)),
        dict(instance="fixture-b",name="Large FX",channel="CH 02",state="ENABLED",declaredSamples=0,stats=dict(avgUs=8,p99Us=16,peakUs=20,totalUs=80,loadPct=.4)),
        dict(instance="fixture-c",name="Bypassed FX",channel="CH 03",state="BYPASS_REQUESTED",declaredSamples=0,stats=None)])
    emit(page,"arMixPerformanceCheck",dict(requestId=perf["requestId"],state="OBSERVING",data=payload))
    table=page.locator("[data-perf-rows]")
    assert "Large FX" in table.locator("tr").first.inner_text()
    assert "—" in table.locator("tr").last.inner_text()
    page.locator('[data-perf-sort="latency"]').click()
    assert "Small FX" in table.locator("tr").first.inner_text()
    assert monitor.locator("[data-perf-bench]").is_disabled()
    monitor.locator("[data-perf-stop]").click()
    assert page.evaluate("()=>window.__events.at(-1).payload.action")=="performanceFinish"
    emit(page,"arMixPerformanceCheck",dict(requestId=perf["requestId"],state="COMPLETE",data={**payload,"captureStatus":"EARLY_STOP"}))
    monitor.locator("[data-perf-bench]").click()
    bench=page.evaluate("()=>window.__events.map(e=>e.payload).filter(p=>p?.action==='performanceBenchmark').at(-1)")
    assert bench['requestId']!=perf['requestId']
    emit(page,"arMixPerformanceCheck",dict(requestId=perf["requestId"],state="OBSERVING",data=payload))
    assert table.locator("tr").count()==1 and "Small FX" not in table.inner_text()
    paired={**payload,"seconds":10.1,"baselineInterval":{"seconds":10.0},"activeInterval":{"seconds":10.1},"captureStatus":"PAIRED_BENCHMARK"}
    emit(page,"arMixPerformanceCheck",dict(requestId=bench["requestId"],state="COMPLETE",data=paired))
    assert "Benchmark" in monitor.locator("[data-perf-note]").inner_text()
    monitor.locator("[data-perf-copy]").click()
    assert page.evaluate("()=>window.__events.at(-1).payload.action")=="performanceCopy"
    emit(page,"arMixPerformanceCheck",dict(requestId=bench["requestId"],state="COPIED",data=paired))
    assert "copied" in monitor.locator("[data-perf-note]").inner_text()
    monitor.locator("[data-perf-close]").click()
    # Bank commands belong to the actual Mixer ribbon, not the FX workflow.
    page.get_by_role("tab",name="Mixer",exact=True).click()
    bank=page.locator('#bankSelect')
    assert bank.is_visible()
    assert bank.locator('option').count()>1
    previous_bank=str(bank.locator('option').count()-1)
    bank.select_option(previous_bank)
    restored=copy.deepcopy(state)
    restored['workspaceGeneration']='2'
    expected={}
    for i,row in enumerate(restored['graph']['channels']):
        db=-42+i*3
        row['controls']['faderDb']=db
        row['controls']['pan']=(-.4 if i%2 else .3)
        row['controls']['mute']=i%3==0
        expected[row['name']]=db
    restored['mixerSession'].update(channels=copy.deepcopy(restored['graph']['channels']),
        main={'db':expected['MAIN'],'mute':True if 12%3==0 else False})
    emit(page,'arMixConsoleSnapshot',restored)
    assert bank.input_value()==previous_bank, 'Open unexpectedly reset active bank'
    def check_all():
        seen=set()
        bank=page.locator('#bankSelect')
        for i in range(bank.locator('option').count()):
            bank.select_option(str(i))
            result=page.locator('#tracks .strip, #master .strip').evaluate_all("""rows=>rows.map(root=>{
              const name=root.querySelector('.identity-name').textContent;
              const slider=root.querySelector('input.fader'),box=root.querySelector('.fader-box');
              const cap=root.querySelector('.cap').getBoundingClientRect();
              const travel=root.querySelector('.fader-travel').getBoundingClientRect();
              const v=Number(slider.value),pct=window.ArSonMixMeterCalibration.faderPercent(v,false);
              return {name,v,readout:root.querySelector('.fader-readout').textContent,
                y:parseFloat(box.style.getPropertyValue('--fader-y')),expectedY:100-pct,
                actual:(cap.top+cap.height/2-travel.top)/travel.height*100};
            })""")
            for row in result:
                name=row['name']
                assert row['v']==expected[name], row
                assert abs(row['y']-row['expectedY'])<.01, row
                assert abs(row['actual']-row['expectedY'])<5, row
                assert row['readout']==f"{expected[name]:.1f} dB", row
                seen.add(name)
        assert seen==set(expected), seen
    check_all()
    emit(page,'arMixNativeSessionAck',{'operation':'OPEN','ok':False,'error':'Invalid test .smix'})
    check_all()  # failed file open retains current accepted project
    # Repeated Open with identical native values and an intentionally stale
    # mounted cap/range must repair DOM without a synthetic audio command.
    page.locator('#tracks .fader').first.evaluate("(el)=>{el.value=-60;el.closest('.fader-box').style.setProperty('--fader-y','100%');}")
    again=copy.deepcopy(restored);again['workspaceGeneration']='3'
    emit(page,'arMixConsoleSnapshot',again)
    emit(page,'arMixConsoleSnapshot',state)  # delayed old project
    check_all()
    assert page.evaluate("""()=>window.__events.every(e=>
      e.name!=='arMixConsoleIntent'&&e.name!=='arMixLogicalIntent'&&
      e.payload?.action!=='routingM4Control')""")
    assert not errors, errors
    print('PASS LIVE-OPS workspace restore: 12 channels, all banks, cap/range/readout, stale snapshot rejection')
    page.close()


def main():
    spec = importlib.util.spec_from_file_location('bundle', ROOT/'scripts/build_approved_native_gui.py')
    bundle = importlib.util.module_from_spec(spec)
    spec.loader.exec_module(bundle)
    with tempfile.TemporaryDirectory() as directory, sync_playwright() as p:
        out = Path(directory)
        bundle.stage(out)
        browser = p.chromium.launch()
        verify_workspace_restore(browser, out)
        for width, height in [(1366,768),(1680,900),(1920,1080)]:
            page = browser.new_page(viewport={'width':width,'height':height})
            errors=[]
            page.on('pageerror', lambda e:errors.append(str(e)))
            page.add_init_script(NATIVE_EVENTS + """window.__events=[];window.__nativeIntents=[];
              window.__JUCE__={backend:{emitEvent(name,payload){window.__events.push({name,payload});
                if(payload?.action==='audioDeviceApply')
                  window.__applyPainted=getComputedStyle(document.querySelector('[data-audio-progress]')).display!=='none';
                if(name==='arMixConsoleIntent')window.__nativeIntents.push(payload);},
                ...window.__nativeListenerMethods}};""")
            if width == 1920:
                page.emulate_media(reduced_motion='reduce')
            page.goto((out/'index.html').as_uri())
            page.wait_for_function('()=>window.__ARMIX_NATIVE_M2__?.enabled')
            # Native Console is ALWAYS visible, even with no callback/device.
            # Bridge still rejects unadmitted PCM edits until accepted readback.
            assert page.locator('.console-pane').is_visible()
            assert not page.evaluate('()=>window.__nativeIntents.length')
            # Built-in JUCE DSP must be discoverable before ANY third-party
            # VST3 catalog response. The native host never inserts demo FX.
            # The first BUILT-IN FX group has specialized native controls
            # for established processors, plus registry-driven Guitar FX.
            # Do not accidentally require duplicate native catalog buttons
            # under the VST3 PLUGINS section (the old broken behavior).
            for selector in ('[data-fast-native-eq]',
                             '[data-fast-native-comp]',
                             '[data-fast-native-harmony]',
                             '[data-fast-id="armix.builtin.guitar-rig.v1"]'):
                assert page.locator('#fastResults '+selector).count()==1, (
                    'Compiled native FX missing from first cold-start picker: '+selector)
            assert page.locator('#fastResults').evaluate("""root=>{
                const guitar=root.querySelector('[data-fast-id="armix.builtin.guitar-rig.v1"]');
                const headings=[...root.querySelectorAll('.fast-fx-category')];
                if(!guitar||headings.length<2)return false;
                return headings[0].textContent.trim()==='BUILT-IN FX' &&
                    headings[1].textContent.trim()==='VST3 PLUGINS' &&
                    !!(headings[0].compareDocumentPosition(guitar)&Node.DOCUMENT_POSITION_FOLLOWING) &&
                    !!(guitar.compareDocumentPosition(headings[1])&Node.DOCUMENT_POSITION_FOLLOWING);
            }"""), "Guitar FX is not in the first BUILT-IN FX section"
            # Output-only playback is a REAL Audio I/O choice, not a hidden
            # capture prerequisite. Verify native intent/ACK on the approved
            # assembled Windows GUI at every supported viewport.
            open_audio_io_command(page)
            assert page.evaluate("""()=>Boolean(
                window.ArSonApprovedChannelStripViewModel &&
                window.ArSonApprovedFxRackViewModel &&
                window.ArSonApprovedWireViewModel &&
                window.__ARMIX_NATIVE_M2__?.inputChoices &&
                window.__ARMIX_NATIVE_M2__?.outputChoices)"""), (
                'native assembled GUI missing MVVM presentation modules')
            io_inventory={
                'types':[{'name':'Windows Audio','separate':True,
                          'inputs':['Studio Mic'],'outputs':['Speakers']}],
                'active':{'backend':'Windows Audio','captureDevice':'Studio Mic',
                          'playbackDevice':'Speakers','open':True,
                          'authorized':True,'deviceGeneration':23,
                          'inputNames':['Mic 1'],'outputNames':['L','R'],
                          'enabledInputs':[0],'enabledOutputs':[0,1],
                          'rate':48000,'buffer':480,
                          'rates':[48000],'buffers':[480]}}
            emit(page,'arMixAudioDeviceInventory',io_inventory)
            capture_select=page.locator('.armix-audio-dialog [data-audio-field="capture"]')
            capture_select.select_option(value='')
            assert capture_select.input_value()==''
            assert page.locator('.armix-audio-dialog [data-audio-apply]').is_enabled()
            page.locator('.armix-audio-dialog [data-audio-apply]').click()
            progress=page.locator('[data-audio-progress]')
            apply=page.locator('[data-audio-apply]')
            assert progress.is_visible() and apply.is_disabled() and capture_select.is_disabled()
            assert apply.get_attribute('aria-busy')=='true'
            assert progress.locator('svg animate').count()==4
            assert progress.locator('svg').evaluate('(svg)=>svg.animationsPaused()')==(width==1920)
            # The transient request lives in the ViewModel, not in a DOM attribute.
            apply_calls=[0]
            def wait_apply():
                apply_calls[0]+=1
                page.wait_for_function("""count=>window.__events.filter(e=>
                    e.name==='arMixAction'&&e.payload?.action==='audioDeviceApply').length===count""",
                    arg=apply_calls[0])
                assert page.evaluate('()=>window.__applyPainted')

            def emit_device_readback(actual, epoch):
                # Native schema-v6 device proof without an installed PCM graph.
                fresh=copy.deepcopy(json.loads(
                    (ROOT/'integration/console-v6/fixtures.json').read_text())['g0'])
                inputs=actual['enabledInputs']
                outputs=actual['enabledOutputs']
                fresh['device'].update(
                    epoch=str(epoch),backend=actual['backend'],
                    captureDevice=actual['captureDevice'],
                    playbackDevice=actual['playbackDevice'],
                    sampleRate=actual['rate'],bufferFrames=actual['buffer'],
                    enabledInputs=inputs,enabledOutputs=outputs,
                    inputEndpoints=[dict(id=f'in:{pin}',port=pin,callback=i,
                        label=f'IN {pin+1}',active=True)
                        for i,pin in enumerate(inputs)],
                    outputEndpoints=[dict(id=f'out:{pin}',port=pin,callback=i,
                        label=f'OUT {pin+1}',active=True)
                        for i,pin in enumerate(outputs)],
                    outputArmed=False)
                emit(page,'arMixConsoleSnapshot',fresh)
            wait_apply()
            request=page.evaluate("""()=>window.__events.filter(e=>
              e.payload?.action==='audioDeviceApply').at(-1)?.payload""")
            assert request and request['config']['captureDevice']==''
            assert request['config']['playbackDevice']=='Speakers'
            assert request['config']['enabledInputs']==[]
            assert request['config']['enabledOutputs']==[]
            # Close dismisses the view, not the in-flight device transaction.
            # Returning to Audio I/O shows the same pending operation.
            close=page.locator('[data-audio-close]')
            assert close.is_enabled()
            close.click()
            assert page.locator('.armix-audio-shade').is_hidden()
            open_audio_io_command(page)
            assert progress.is_visible() and apply.is_disabled() and capture_select.is_disabled()
            assert page.evaluate("""()=>window.__events.filter(e=>
                e.payload?.action==='audioDeviceApply').map(e=>e.payload.requestId)""")==[request['requestId']]
            out_active={**io_inventory['active'],'captureDevice':'',
                        'inputNames':[],'enabledInputs':[],'deviceGeneration':70,
                        'outputNames':['WDM L','WDM R','Realtek L','Realtek R']}
            emit(page,'arMixAudioDeviceApplyAck',{
                'requestId':request['requestId'],'ok':True,
                'state':'ACCEPTED_MUTED','active':out_active,
                'outputMuted':True,'mixerBound':True})
            assert progress.is_visible() and apply.is_disabled(), (
                'ACK-only must never announce an installed playback device')
            emit_device_readback(out_active,'70')
            # Device discovery stays open until fresh inventory proves the
            # new endpoint. Only an explicit Hardware Pins Apply closes it.
            assert page.locator('.armix-audio-shade').is_visible()
            assert progress.is_hidden()
            io_inventory['active']=out_active
            emit(page,'arMixAudioDeviceInventory',io_inventory)
            assert capture_select.input_value()=='' # never auto-patch a mic
            page.get_by_role('tab',name='Audio Device').click()
            assert page.locator('[data-audio-field="rate"]').is_visible()
            assert page.locator('[data-audio-field="buffer"]').is_visible()
            page.get_by_role('tab',name='Hardware Pins').click()
            assert page.get_by_role('region',name='Driver channel inventory').is_visible()
            assert page.locator('[data-audio-pin-summary]').is_visible()
            assign_main=page.locator('[data-audio-main-pins]')
            def playback_pin(index):
                return page.locator(f'[data-audio-pin="output"][data-pin-index="{index}"]')
            playback_pin(0).uncheck()
            assert assign_main.is_hidden()
            playback_pin(1).uncheck()
            playback_pin(2).check()
            playback_pin(3).check()
            assign_main.click()
            wait_apply()
            repatch=page.evaluate("""()=>window.__events.filter(e=>
              e.payload?.action==='audioDeviceApply').at(-1)?.payload""")
            assert repatch['config']['assignSelectedPlaybackPinsToMain'] is True
            assert repatch['config']['enabledOutputs']==[2,3]
            assert repatch['config']['enabledInputs']==[]
            main_active={**out_active,'deviceGeneration':71,'enabledOutputs':[2,3]}
            emit(page,'arMixAudioDeviceApplyAck',{
                'requestId':repatch['requestId'],'ok':True,
                'state':'ACCEPTED_MUTED','active':main_active,
                'outputMuted':True,'mixerBound':False})
            assert progress.is_visible() and apply.is_disabled()
            emit_device_readback(main_active,'71')
            assert page.locator('.armix-audio-shade').is_hidden()
            # P0 field replay: ASIO opens, but saved MAIN no longer matches.
            # Discovery is not a failed driver. Expose the verified inventory
            # and request explicit MAIN selection without changing the mixer.
            open_audio_io_command(page)
            aggregate='ASIO4ALL v2'
            generic_active=dict(backend='ASIO',captureDevice=aggregate,
                playbackDevice=aggregate,open=True,authorized=True,deviceGeneration=71,
                inputNames=['Input 1','Input 2'],
                outputNames=['HD Audio output 1','HD Audio output 2'],
                enabledInputs=[0,1],enabledOutputs=[0,1],
                rates=[48000],buffers=[256],rate=48000,buffer=256)
            generic_inventory={'types':[dict(name='ASIO',separate=False,
                inputs=[aggregate],outputs=[aggregate])],'active':generic_active}
            emit(page,'arMixAudioDeviceInventory',generic_inventory)
            page.get_by_role('tab',name='Audio Device').click()
            apply.click()
            wait_apply()
            discovered=page.evaluate("""()=>window.__events.filter(e=>
              e.payload?.action==='audioDeviceApply').at(-1)?.payload""")
            assert 'assignSelectedPlaybackPinsToMain' not in discovered['config']
            emit(page,'arMixAudioDeviceApplyAck',{
                'requestId':discovered['requestId'],'ok':False,'state':'NEEDS_REMAP',
                'error':'NEEDS_REMAP: saved MAIN pair unavailable on the active playback pins',
                'active':generic_active,'outputMuted':True,'mixerBound':False,'canReusePins':False})
            assert progress.is_hidden() and page.locator('.armix-audio-shade').is_visible()
            assert 'Device connected' in page.locator('[data-audio-active]').inner_text()
            emit(page,'arMixAudioDeviceInventory',generic_inventory)
            assert page.get_by_role('tab',name='Hardware Pins').get_attribute('aria-selected')=='true'
            assert assign_main.is_visible() and assign_main.is_enabled()
            # Inventory refresh must not repeatedly navigate away from operator.
            page.get_by_role('tab',name='Audio Device').click()
            emit(page,'arMixAudioDeviceInventory',generic_inventory)
            assert page.get_by_role('tab',name='Audio Device').get_attribute('aria-selected')=='true'
            page.get_by_role('tab',name='Hardware Pins').click()
            assign_main.click()
            wait_apply()
            explicit_main=page.evaluate("""()=>window.__events.filter(e=>
              e.payload?.action==='audioDeviceApply').at(-1)?.payload""")
            assert explicit_main['config']['assignSelectedPlaybackPinsToMain'] is True
            assert explicit_main['config']['enabledOutputs']==[0,1]
            assert explicit_main['expectedDeviceGeneration']==71
            # No real driver in this Chromium fixture. End the simulated
            # transaction with a NACK, not a fabricated physical success.
            emit(page,'arMixAudioDeviceApplyAck',{
                'requestId':explicit_main['requestId'],'ok':False,'state':'REJECTED',
                'error':'Fixture ends native transaction'})
            assert progress.is_hidden()
            close.click()

            # Optional calibration is a native request with an explicit
            # consent boundary. Browser fixtures never emit real PCM.
            open_audio_io_command(page)
            asio='Studio ASIO'
            io_inventory={
                'types':[dict(name='ASIO',separate=False,inputs=[asio],outputs=[asio])],
                'active':dict(backend='ASIO',captureDevice=asio,playbackDevice=asio,
                    open=True,authorized=True,deviceGeneration=71,
                    inputNames=['Mic','Spare line 2'],outputNames=['Line left','Line right'],
                    enabledInputs=[0,1],enabledOutputs=[0,1],rates=[48000],buffers=[256],
                    rate=48000,buffer=256,driverInputLatencyFrames=240,
                    driverOutputLatencyFrames=360,hostFxLatencyFrames=96,
                    latencyClockScope='SINGLE_CLOCK_DRIVER_HINTS',
                    physicalLoopback=dict(deviceEpoch=71,inputs=[1],outputs=[0,1])),
            }
            emit(page,'arMixAudioDeviceInventory',io_inventory)
            latency=page.locator('[data-audio-latency]')
            assert latency.inner_text().strip()==(\
                'MAIN round-trip (estimated) 14.50 ms · Device 12.50 ms · FX/PDC 2.00 ms'), latency.inner_text()
            io_inventory['active']['hostFxLatestLatencyFrames']=5708
            emit(page,'arMixAudioDeviceInventory',io_inventory)
            assert latency.inner_text().strip()==(
                'MAIN round-trip (estimated) 14.50 ms–131.42 ms · Device 12.50 ms · FX/PDC 2.00 ms–118.92 ms'
            ), latency.inner_text()
            # The approved native context menu strips Chromium title bubbles.
            # The visible estimated label and explicit measured-loopback flow
            # below are the real operator contract, not a browser tooltip.
            assert latency.get_attribute('title') is None
            titles=page.locator('[title]').evaluate_all("""els=>els.map(e=>({tag:e.tagName,id:e.id,owner:e.closest(\'section\')?.id,title:e.getAttribute(\'title\')}))""")
            assert not titles, f"Native mixer generated a tooltip during I/O readback: {titles}"
            page.get_by_role('tab',name='Diagnostics').click()
            details=page.locator('[data-audio-loopback-details]')
            details.locator('summary').click()
            measure=page.locator('[data-audio-loopback-start]')
            assert measure.is_disabled()
            assert page.evaluate("""()=>window.__events.every(e=>
                e.payload?.action!=='audioLoopbackMeasure')""")
            page.locator('[data-audio-loopback-output]').select_option('1')
            page.locator('[data-audio-loopback-confirmed]').check()
            measure.click()
            measured=page.evaluate("""()=>window.__events.filter(e=>
                e.payload?.action==='audioLoopbackMeasure').at(-1)?.payload""")
            assert measured['wiredLineLevel'] is True
            assert (measured['deviceEpoch'],measured['inputPin'],measured['outputPin'])==(71,1,1)
            emit(page,'arMixPhysicalLoopback',dict(requestId=measured['requestId'],
                state='MEASURED_LOOPBACK',result=dict(rate=48000,frames=720,confidence=0.98)))
            assert 'Measured wired round-trip 15.00 ms' in page.locator(
                '[data-audio-loopback-result]').inner_text()
            assert measure.is_disabled()
            page.locator('[data-audio-close]').click()
            g0=json.loads((ROOT/'integration/console-v6/fixtures.json').read_text())['g0']
            g0['device']['epoch']='72'
            g0['mixerSession']={'authority':'NONE','deviceEpoch':g0['device']['epoch'],'channels':[]}
            g0['legacyM4']={'active':True,'routeAccepted':False,'routingRevision':'1'}
            emit(page,'arMixConsoleSnapshot',g0)
            select_ribbon_workflow(page,"mixer")
            add_track=page.locator('.command-bar #addTrack')
            assert add_track.is_enabled()
            add_track.click()
            create='()=>window.__events.filter(e=>e.payload?.action==="routingNativeTrackCreate")'
            bootstrap=page.evaluate(create)[-1]['payload']
            assert bootstrap['bootstrapRevision']=='1'
            assert bootstrap['deviceEpoch']==g0['device']['epoch']
            assert add_track.is_disabled()
            emit(page,'arMixNativeBusAck',{'requestId':bootstrap['requestId'],
                'ok':False,'error':'Test stale starter graph'})
            assert add_track.is_enabled()
            # Native-only Studio controls must use real JUCE Show I/O; the
            # public Pages scene model must never acknowledge a persisted Show.
            show_id = "11111111-2222-4333-8444-555555555555"
            corrupt_id = "aaaaaaaa-bbbb-4ccc-8ddd-eeeeeeeeeeee"
            def show_click(text):
                panel=open_menu_category(page,"scenes")
                button=panel.get_by_role("button",name=text,exact=True)
                assert button.is_visible()
                button.click()
            def show_select(value):
                panel=open_menu_category(page,"scenes")
                node=panel.get_by_label("Saved native Show")
                assert node.is_visible()
                node.select_option(value)
                return {key:panel.get_by_role("button",name=label,exact=True).is_enabled()
                        for key,label in (("recall","Recall Show"),("recover","Recover Last Good"))}
            # File commands now live in the first application menu, not
            # on the toolbar surface. Exercise the visible controls, including
            # the original native action and icon, rather than bypassing them.
            toolbar=page.locator(".command-bar")
            application_menu=toolbar.locator("#moreTools")
            assert application_menu.evaluate("el=>el===el.parentElement.firstElementChild")
            assert toolbar.locator(":scope > .mixer-file-tool").count()==0
            was_open=application_menu.get_attribute("open") is not None
            for caption,icon in [("Save","mixer-save.svg"),("Open","mixer-open.svg")]:
                if application_menu.get_attribute("open") is None:
                    application_menu.locator(":scope > summary").click()
                button=application_menu.locator(".mixer-file-tool").filter(has_text=caption)
                assert button.count()==1 and button.is_visible()
                assert button.locator("img").get_attribute("src")=="assets/"+icon
                assert button.locator("img").evaluate("el=>el.complete && el.naturalWidth>0")
                button.click()
                assert page.evaluate("()=>window.__events.at(-1).payload.action")=="nativeMixerFile"+caption
            if (application_menu.get_attribute("open") is not None)!=was_open:
                application_menu.locator(":scope > summary").click()
            for name in ["Save Mixer Session","Restore Saved Mixer",
                         "Rebind Current Device…","Recover Previous Mixer"]:
                assert page.get_by_role("button",name=name,exact=True).count()==0
            emit(page,"arMixNativeSessionAck",{"operation":"OPEN","ok":False,"error":"Invalid mixer JSON"})
            assert page.get_by_text("Invalid mixer JSON",exact=True).count()>=1
            assert not page.evaluate("()=>window.__events.some(e=>e.payload?.action==='monitor')")
            select_ribbon_workflow(page,"io")
            page.locator(".command-bar > [data-native-io]").click()
            page.locator('[data-audio-tab="diagnostics"]').click()
            page.locator(".armix-audio-diagnostics").get_by_text("Test MAIN output",exact=True).click()
            assert page.evaluate("()=>window.__events.at(-1).payload")=={
                "action":"diagnosticRoute","value":"TOGGLE_MAIN_OUTPUT_TONE"}
            page.locator("[data-audio-close]").click()
            select_ribbon_workflow(page,"scenes")
            def show_ack(event,payload):
                request=page.evaluate("()=>window.__events.filter(e=>e.payload?.action?.startsWith('routingDryShow')).at(-1).payload")
                assert request["requestId"].startswith("show-")
                emit(page,event,{**payload,"requestId":request["requestId"]})
            show_click("Browse Shows")
            assert page.evaluate("()=>window.__events.at(-1).payload.action")=="routingDryShowList"
            show_ack("arMixNativeShowListAck",{"ok":True,"items":[
                {"id":show_id,"name":"Valid Performance","hasPrevious":True,"needsRecovery":False},
                {"id":corrupt_id,"name":"Damaged HEAD","hasPrevious":True,"needsRecovery":True}]})
            assert show_select(show_id)=={"recall":True,"recover":True}
            assert show_select(corrupt_id)=={"recall":False,"recover":True}
            show_click("Recover Last Good")
            recovery=page.evaluate("()=>window.__events.at(-1).payload")
            assert recovery["requestId"].startswith("show-")
            assert {k:v for k,v in recovery.items() if k!="requestId"}=={"action":"routingDryShowRecover","value":corrupt_id}
            assert not page.evaluate("()=>window.__events.some(e=>e.payload?.action==='monitor')")
            show_ack("arMixNativeShowRecoverAck",{"ok":True,"showId":corrupt_id})
            assert page.evaluate("()=>window.__events.at(-1).payload.action")=="routingDryShowList"
            show_ack("arMixNativeShowListAck",{"ok":True,"items":[
                {"id":corrupt_id,"name":"Recovered Performance","hasPrevious":True,"needsRecovery":False}]})
            assert show_select(corrupt_id)["recall"] is True
            show_click("Recall Show")
            recalled=page.evaluate("()=>window.__events.at(-1).payload")
            assert recalled["requestId"].startswith("show-")
            assert {k:v for k,v in recalled.items() if k!="requestId"}=={"action":"routingDryShowRecall","value":corrupt_id}
            show_ack("arMixNativeShowRecallAck",{"ok":False,"error":"DEVICE_REBIND_REQUIRED"})
            # Clean menu omits operation status; rejection must remain actionable.
            rejected_text="Change not applied · Open Audio I/O and rebind the device"
            assert page.locator("#info").inner_text()==rejected_text
            toast=page.locator("#armixNativeToast")
            assert toast.is_visible() and toast.inner_text()==rejected_text
            assert "DEVICE_REBIND_REQUIRED" not in page.locator("#moreTools").inner_text()
            assert not page.evaluate("()=>window.__events.some(e=>e.payload?.action==='monitor')")
            assert show_select(corrupt_id)=={"recall":True,"recover":True}
            show_click("Save New Version")
            updated=page.evaluate("()=>window.__events.at(-1).payload")
            assert updated["requestId"].startswith("show-")
            assert {k:v for k,v in updated.items() if k!="requestId"}=={
                "action":"routingDryShowSave","value":corrupt_id}
            show_ack("arMixNativeShowSaveAck",{"ok":True,"showId":corrupt_id})
            assert page.evaluate("()=>window.__events.at(-1).payload.action")=="routingDryShowList"
            show_ack("arMixNativeShowListAck",{"ok":True,"items":[
                {"id":corrupt_id,"name":"Recovered Performance","hasPrevious":True,"needsRecovery":False}]})
            show_click("Save Show")
            assert page.evaluate("()=>window.__events.at(-1).payload.action")=="routingDryShowSave"
            show_ack("arMixNativeShowSaveAck",{"ok":True,"showId":show_id})
            assert page.evaluate("()=>window.__events.at(-1).payload.action")=="routingDryShowList"
            show_ack("arMixNativeShowListAck",{"ok":False,"error":"Show storage unavailable"})
            assert page.locator("#info").inner_text()=="Browse rejected: Show storage unavailable"
            assert page.locator("#armixNativeToast").is_visible()
            assert show_select("")=={"recall":False,"recover":False}
            show_click("Browse Shows")
            show_ack("arMixNativeShowListAck",{"ok":True,"items":[]})
            assert page.locator("#info").inner_text()=="0 saved Shows"
            assert not page.evaluate("()=>window.__events.some(e=>e.payload?.action==='monitor')")
            select_ribbon_workflow(page,"mixer")
            # Failed preflight and an unbound audio device must not blank the
            # operator workspace. No unadmitted intent can escape to JUCE.
            assert page.locator('.console-pane').is_visible()
            assert not page.evaluate('()=>window.__nativeIntents.length')
            state=snapshot()
            state['device'].update(epoch='72',enabledInputs=[],inputEndpoints=[])
            state['mixerSession']['deviceEpoch']='72'
            state['graph']['edges'].pop(1)  # genuinely no existing channel send
            state['graph']['capabilities']['supportedOps'] += ['LOAD_INSERT']
            for ident, role, name in [('101','GROUP','Vocal Group'),
                                      ('102','FX_RETURN','Reverb Return')]:
                state['graph']['channels'].insert(-1, {
                    'id':ident,'role':role,'name':name,'processingFormat':'STEREO',
                    'controls':{'faderDb':-5,'pan':0,'mute':False,'solo':False},
                    'inserts':[],'sends':[]})
                state['graph']['destinations'].append({'id':ident,'role':role,'name':name})
            state['legacyM4']={'active':True,'routeAccepted':True,'routingRevision':'77',
                'nativeBusStructural':False,'fxInstances':[[] for _ in range(14)]}
            emit(page,'arMixConsoleSnapshot',state)
            page.locator('.console-pane').wait_for(state='visible')
            if 'collapsed-send' in (page.locator('.console-body').get_attribute('class') or ''):
                page.locator('.section-rail [data-section="send"]').click()
            drag(page,1,2)
            page.wait_for_function('()=>window.__nativeIntents.length===1')
            route=page.evaluate('()=>window.__nativeIntents[0]')
            assert route['operation']=='APPLY_WIRE_TRANSACTION'
            assert route['payload']['changes'][0]['from']==SOURCE
            assert route['payload']['changes'][0]['to']==RECEIVER
            assert route['payload']['changes'][0]['op']=='CONNECT'
            # Source admission can advance after the GUI's last readback.
            # Reject once as stale, independently refresh, then rebase only
            # the same explicit connection with a new request ID.
            emit(page,'arMixConsoleAck',{'requestId':route['requestId'],'status':'REJECTED',
                'errorCode':'STALE_NATIVE_CONTROL_REVISION','deviceEpoch':state['device']['epoch'],
                'graphRevision':'3','rosterRevision':'3'})
            state['graph'].update(revision='3',rosterRevision='3')
            emit(page,'arMixConsoleSnapshot',state)
            page.wait_for_function('()=>window.__nativeIntents.length===2')
            retry=page.evaluate('()=>window.__nativeIntents.at(-1)')
            assert retry['baseGraphRevision']=='3' and retry['requestId']!=route['requestId']
            assert retry['payload']==route['payload']
            route=retry
            state['graph'].update(revision='4',rosterRevision='4')
            state['graph']['edges'].append({'edgeId':'9223372036854775810','from':SOURCE,'to':RECEIVER,
                'primaryOutput':False,'enabled':True,'gainLinear':1,'tap':'POST_FADER','signalKind':'AUDIO'})
            state['mixerSession'].update(routeRevision='4',rosterRevision='4',channels=copy.deepcopy(state['graph']['channels']))
            ack(page,state,route)
            emit(page,'arMixConsoleSnapshot',state)
            page.wait_for_function('()=>!window.__ARMIX_NATIVE_M2__.state().pending')
            # First FX on original CH: native authority even when the legacy
            # structural marker is false and its independent revision is 77.
            emit(page,'arMixCatalog',{'items':[{'id':'test-vst-64','name':'Latency VST','vendor':'Fixture',
                'category':'EQ','favorite':True}],'scanning':False})
            page.locator('#tracks .strip[data-id="1"] .fx-section [data-action="openPlugin"]').first.click()
            page.locator('#fastPicker [data-fast-id="test-vst-64"]').click()
            page.wait_for_function('()=>window.__nativeIntents.length===3')
            fx=page.evaluate('()=>window.__nativeIntents.at(-1)')
            assert fx['operation']=='LOAD_INSERT' and fx['baseGraphRevision']=='4'
            assert not page.evaluate("()=>window.__events.some(e=>e.payload?.action==='routingFxInsert')")
            state['graph'].update(revision='5',rosterRevision='5')
            state['graph']['channels'][0]['inserts']=[{'id':'g5c-actual','catalogId':'test-vst-64',
                'name':'Latency VST','bypassed':False,'latencySamples':64}]
            state['mixerSession'].update(routeRevision='5',rosterRevision='5',channels=copy.deepcopy(state['graph']['channels']))
            assert not page.evaluate("()=>window.__events.some(e=>e.payload?.action==='routingFxEditor')")
            ack(page,state,fx)
            assert not page.evaluate("()=>window.__events.some(e=>e.payload?.action==='routingFxEditor')")
            emit(page,'arMixConsoleSnapshot',state)
            page.wait_for_function("()=>document.getElementById('fastPicker').hidden")
            emit(page,'arMixCatalog',{'items':[{'id':'test-vst-64','name':'Latency VST','vendor':'Fixture',
                'category':'EQ','favorite':True}],'scanning':False})
            assert page.locator('#tracks .strip[data-id="1"] .fx-section [data-action="openPlugin"]').first.inner_text()=='Latency VST', 'catalog refresh overwrote the accepted native rack'

            # Selection itself opens the committed editor. Do not click the rack again.
            page.wait_for_function("()=>window.__events.filter(e=>e.payload?.action==='routingFxEditor').length===1")
            editor=page.evaluate("()=>window.__events.filter(e=>e.payload?.action==='routingFxEditor').at(-1)?.payload")
            assert editor and editor['channelId']==SOURCE and editor['instanceId']=='g5c-actual'
            assert editor['revision']=='5' and 'channel' not in editor
            # A new device epoch publishes the same document without a
            # callback, port assignment, meter evidence or write capability.
            retained=copy.deepcopy(state)
            retained['device'].update(epoch='92',outputArmed=False,sampleRate=0,
                bufferFrames=0,inputEndpoints=[],outputEndpoints=[],
                enabledInputs=[],enabledOutputs=[])
            retained['graph']['bindingState']='NEEDS_REMAP'
            retained['graph']['capabilities'].update(callbackOwnsChannelIds=False,supportedOps=[])
            retained['graph']['channels'][0]['source']={
                'bindingState':'NEEDS_REMAP','sourceFormat':'MONO'}
            retained['telemetry']['channelMeterRmsPeak']={}
            retained['legacyM4']={'active':False,'routeAccepted':False,'routingRevision':'0'}
            retained['mixerSession'].update(deviceEpoch='92',bindingState='NEEDS_REMAP',
                channels=copy.deepcopy(retained['graph']['channels']))
            emit(page,'arMixConsoleSnapshot',retained)
            page.wait_for_function('()=>window.__ARMIX_NATIVE_M2__.state().current?.retained')
            assert page.locator('.status-bar .warning').inner_text().startswith('PLAYBACK UNAVAILABLE')
            assert page.locator('.command-bar [data-native-monitor]').count()==0
            assert page.locator('[data-native-emergency-output]').is_disabled()
            assert add_track.is_disabled()
            assert page.locator('#tracks .strip').count()==4
            assert 'Output disconnected' in page.locator('#transport').inner_text()
            page.locator('#tracks .strip[data-id="1"] .wire-node-out').click()
            emit(page,'arMixConsoleSnapshot',retained)
            assert page.locator('#tracks .strip[data-id="2"] .wire-gain').is_disabled()
            strip=page.locator('#tracks .strip[data-id="1"]')
            # The native bridge deliberately uses the current non-technical
            # loss-state label, not an obsolete "Waiting for device" fixture
            # or a user-facing NEEDS_REMAP workflow. Hardware pins remain
            # inaccessible until a new accepted device epoch is published.
            loss=strip.locator('select[data-field="input"]').input_value()
            assert loss=='Audio connection lost', f"wrong retained IN state: {loss!r}"
            assert 'REMAP' not in loss.upper()
            assert strip.locator('.fx-section [data-action="openPlugin"]').first.inner_text()=='Latency VST'
            before=page.evaluate('()=>window.__events.filter(e=>e.payload?.action==="routingFxEditor").length')
            strip.locator('.fx-section [data-action="openPlugin"]').first.click()
            assert page.evaluate('()=>window.__events.filter(e=>e.payload?.action==="routingFxEditor").length')==before
            assert page.evaluate('()=>window.__nativeIntents.length')==3
            # Late readback from the disconnected epoch cannot re-admit audio.
            emit(page,'arMixConsoleSnapshot',state)
            assert page.evaluate('()=>window.__ARMIX_NATIVE_M2__.state().current.retained')
            # One explicit Apply accepts the verified replacement binding.
            open_audio_io_command(page)
            backend='Windows Audio'
            active={'backend':backend,'captureDevice':'New Capture','playbackDevice':'New Playback',
                'open':True,'authorized':True,'deviceGeneration':92,'rate':48000,'buffer':256,
                'inputNames':['Input 1'],'outputNames':['Output 1','Output 2'],
                'enabledInputs':[0],'enabledOutputs':[0,1],'rates':[48000],'buffers':[256]}
            emit(page,'arMixAudioDeviceInventory',{'active':active,'types':[
                {'name':backend,'inputs':['New Capture'],'outputs':['New Playback'],'separate':True}]})
            remap=page.locator('[data-audio-remap]')
            assert remap.is_hidden()
            # This recovery already has a verified endpoint/pin inventory.
            # Only explicit Hardware Pins Apply closes on installed readback;
            # Audio Device Apply intentionally stays open for discovery.
            page.get_by_role('tab',name='Hardware Pins').click()
            assert apply.inner_text()=='Apply pins'
            apply.click()
            read_apply='()=>window.__events.filter(e=>e.payload?.action==="audioDeviceApply").at(-1).payload'
            wait_apply()
            opened=page.evaluate(read_apply)
            assert 'confirmRetainedPinMapping' not in opened['config']
            emit(page,'arMixAudioDeviceApplyAck',{'requestId':'old','state':'NEEDS_REMAP',
                'active':active,'canReusePins':True})
            assert progress.is_visible() and apply.is_disabled()
            assert remap.is_hidden()
            applied={**active,'deviceGeneration':93}
            emit(page,'arMixAudioDeviceApplyAck',{'requestId':opened['requestId'],'ok':True,
                'state':'ACCEPTED_LIVE','active':applied,'mixerBound':True,'outputMuted':False})
            assert progress.is_visible() and apply.is_disabled()
            rebound=copy.deepcopy(state)
            rebound['device'].update(epoch='93',backend=backend,
                captureDevice=active['captureDevice'],playbackDevice=active['playbackDevice'],
                sampleRate=48000,bufferFrames=256,outputArmed=True,
                enabledInputs=active['enabledInputs'],enabledOutputs=active['enabledOutputs'],
                inputEndpoints=[dict(id=f'in:{pin}',port=pin,callback=i,
                    label=active['inputNames'][pin],active=True)
                    for i,pin in enumerate(active['enabledInputs'])],
                outputEndpoints=[dict(id=f'out:{pin}',port=pin,callback=i,
                    label=active['outputNames'][pin],active=True)
                    for i,pin in enumerate(active['enabledOutputs'])])
            rebound['graph']['revision']='6'
            rebound['graph']['capabilities']['supportedOps'].extend([
                'CREATE_CHANNEL', 'SET_FADER', 'SET_WIRE_SUM_GAIN'])
            # The receiver LVL is the independent incoming WIRE sum gain,
            # not the previous independent WIRE EdgeId gain. A recovered
            # producer must advertise SET_WIRE_SUM_GAIN before it can be enabled.
            rebound['mixerSession'].update(deviceEpoch='93',routeRevision='6')
            monitor_events=page.evaluate('()=>window.__events.filter(e=>e.payload?.action==="monitor").length')
            emit(page,'arMixConsoleSnapshot',rebound)
            assert page.locator('.armix-audio-shade').is_hidden(), (
                'correlated installed PCM readback must settle device apply')
            page.wait_for_function('()=>window.__ARMIX_NATIVE_M2__.state().current?.admitted')
            assert page.locator('.command-bar [data-native-monitor]').count()==0
            assert page.locator('[data-native-emergency-output]').is_enabled()
            assert page.evaluate('()=>window.__ARMIX_NATIVE_M2__.state().current?.device?.outputArmed') is True
            assert page.locator('#tracks .strip').count()==4
            assert strip.locator('.fx-section [data-action="openPlugin"]').first.inner_text()=='Latency VST'
            assert strip.locator('select[data-field="input"]').is_enabled()
            assert strip.locator('select[data-field="output"]').is_enabled()
            strip.locator('.wire-node-out').click()
            assert page.locator('#tracks .strip[data-id="2"] .wire-gain').is_enabled()
            strip.locator('.fx-section .fx-pick.empty').click()
            assert page.locator('#fastPicker [data-fast-id="test-vst-64"]').is_visible()
            page.locator('#fastClose').click()
            # Apply again while MAIN is live. The native transaction owns
            # temporary mute and restoration without an extra browser command.
            open_audio_io_command(page)
            emit(page,'arMixAudioDeviceInventory',{'active':applied,'types':[
                {'name':backend,'inputs':['New Capture'],'outputs':['New Playback'],'separate':True}]})
            page.get_by_role('tab',name='Hardware Pins').click()
            assert apply.inner_text()=='Apply pins'
            apply.click()
            wait_apply()
            rejected=page.evaluate(read_apply)
            assert rejected['expectedDeviceGeneration']==93
            emit(page,'arMixAudioDeviceApplyAck',{'requestId':rejected['requestId'],'ok':False,
                'state':'REJECTED','active':applied,'error':'Test driver rejected'})
            assert progress.is_hidden() and apply.is_enabled() and capture_select.is_enabled()
            emit(page,'arMixAudioDeviceApplyAck',{'state':'REJECTED','error':'Unsolicited ACK'})
            assert 'Test driver rejected' in page.locator('[data-audio-active]').inner_text()
            apply.click()
            wait_apply()
            repeated=page.evaluate(read_apply)
            assert repeated['requestId']!=rejected['requestId']
            next_active={**applied,'deviceGeneration':94}
            emit(page,'arMixAudioDeviceApplyAck',{'requestId':repeated['requestId'],'ok':True,
                'state':'ACCEPTED_LIVE','active':next_active,'mixerBound':True,'outputMuted':False})
            assert progress.is_visible() and apply.is_disabled()
            rebound['device']['epoch']='94'
            rebound['mixerSession']['deviceEpoch']='94'
            emit(page,'arMixConsoleSnapshot',rebound)
            assert page.locator('.armix-audio-shade').is_hidden()
            assert page.evaluate('()=>window.__events.filter(e=>e.payload?.action==="monitor").length')==monitor_events
            select_ribbon_workflow(page,"mixer")
            add_track.click()
            request=page.evaluate(create)[-1]['payload']
            assert (request['deviceEpoch'],request['graphRevision'],request['rosterRevision'])==(
                '94','6',rebound['graph']['rosterRevision'])
            assert add_track.is_disabled()
            created_id='9007199254740997'
            emit(page,'arMixNativeBusAck',{'requestId':request['requestId'],
                'ok':True,'createdId':created_id,'graphRevision':'7'})
            assert add_track.is_disabled()
            assert page.locator('#tracks .strip').count()==4
            rebound['graph'].update(revision='7',rosterRevision='7')
            new_track=copy.deepcopy(rebound['graph']['channels'][1])
            new_track.update(id=created_id,name='Track 11',inserts=[],sends=[])
            new_track.pop('source',None)
            rebound['graph']['channels'].insert(-1,new_track)
            rebound['graph']['edges'].append(dict(edgeId='9223372036854775818',
                tap='POST_FADER',enabled=True,signalKind='AUDIO',
                **{'from':created_id,'to':MAIN,'primaryOutput':True,'gainLinear':1}))
            rebound['mixerSession'].update(routeRevision='7',rosterRevision='7',
                channels=copy.deepcopy(rebound['graph']['channels']))
            emit(page,'arMixConsoleSnapshot',rebound)
            assert add_track.is_enabled()
            selected=page.locator('#tracks .strip.selected')
            assert 'Track 11' in selected.inner_text()
            assert selected.locator('select[data-field="input"]').is_enabled()
            assert page.evaluate('()=>window.__ARMIX_NATIVE_M2__.state().current?.device?.outputArmed') is True
            assert not errors, errors
            page.screenshot(path=f'native-cold-start-{width}.png')
            page.close()
        browser.close()
    print('PASS G0 first drag without OUT priming; original-channel FX/editor; retained GROUP/FX/WIRE and disarm; 3 sizes (UI isolation)')


if __name__=='__main__':
    main()
