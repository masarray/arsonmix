"""Single official /preview/ FX interaction composer; historical V28 stays immutable."""
from pathlib import Path
ROOT=Path(__file__).resolve().parent

def once(source, before, after, label):
    if source.count(before)!=1:
        raise ValueError("FX composer anchor drift: "+label)
    return source.replace(before,after,1)

RACK_V2_CSS = """
/* FX Rack V2.6: taller machined plates, readable compact controls. */
.console-body .strip .fx-section{background:var(--v13-insert)!important}
.console-body:not(.collapsed-fx) .strip .fx-section{overflow:hidden!important}
.console-body.collapsed-fx .strip .fx-section{padding:0 3px!important}
.console-body.collapsed-fx .strip .fxslot-list,.console-body.narrow .strip .fxslot-list{display:none!important}
.console-body .strip .fx-section>.subhead{
 box-sizing:border-box!important;
 background:var(--armix-panel)!important;background-size:100% 100%,256px 128px,100% 100%!important;
 border:1px solid #484d50!important;border-bottom-color:#181b1d!important;
 border-radius:2px 2px 0 0;box-shadow:var(--armix-relief)!important;
}
.console-body .strip .fx-section.is-rack-v2>.subhead{
 flex:0 0 30px!important;height:30px!important;min-height:30px!important;
 display:flex;align-items:center;gap:3px;padding:0 3px 0 6px;
 background:var(--armix-panel)!important;
 background-size:100% 100%,256px 128px,100% 100%!important;
 border:1px solid #34383b!important;border-top-color:#141719!important;border-left-color:#202326!important;border-right-color:#505558!important;border-bottom-color:#080a0b!important;
 border-radius:2px 2px 0 0;box-shadow:inset 0 2px 3px -1px #080a0bd9,inset 1px 0 #080a0b99,inset -1px -1px #858a8e33!important;
}
.console-body.collapsed-fx .strip .fx-section.is-rack-v2>.subhead{
 flex:0 0 23px!important;height:23px!important;min-height:23px!important;
}
.console-body .strip .fx-section.is-rack-v2>.subhead .hint{
 flex:0 1 auto;min-width:0;overflow:hidden;text-overflow:ellipsis;white-space:nowrap;
 font:600 10px/1 'Segoe UI',Arial,sans-serif!important;letter-spacing:.065em;color:#dfe3e5!important;
}
.console-body .strip .fx-section.is-rack-v2>.subhead .push{flex:1 1 0;min-width:0}
.fx-capacity{flex:none;color:#9da5a9;font:500 10px/1 'Segoe UI',Arial,sans-serif;font-variant-numeric:tabular-nums}
.console-body .strip .fx-section.is-rack-v2>.fxslot-list{
 box-sizing:border-box!important;flex:1 1 0!important;min-height:0!important;min-width:0;
 background:linear-gradient(#111416e0,#111416e0),var(--armix-grain),#111416!important;
 background-size:100% 100%,256px 128px!important;
 border:1px solid #232729!important;border-right-color:#484d50!important;border-bottom-color:#484d50!important;border-top:0!important;
 border-radius:0 0 2px 2px;box-shadow:var(--armix-fader-seat)!important;padding:2px;
 overflow-y:auto!important;overflow-x:hidden!important;overscroll-behavior:contain;
 scrollbar-width:thin;scrollbar-color:#4a5054 #101314;
}
.console-body .strip .fx-section.is-rack-v2 .fxslot-row{
 box-sizing:border-box;position:relative;display:flex;align-items:center;
 height:30px!important;min-height:30px!important;flex:0 0 30px!important;
 gap:2px;margin:0 0 2px;padding:0 1px;min-width:0;
 border:1px solid #484e52!important;border-top-color:#555a5d!important;border-left-color:#54595c!important;border-right-color:#24282a!important;border-bottom-color:#080a0b!important;border-radius:2px;
 background:var(--armix-chassis)!important;
 background-size:100% 100%,256px 128px,100% 100%!important;
 box-shadow:inset 0 1px #ffffff12!important;
}
.console-body .strip .fx-section.is-rack-v2 .fxslot-row:last-child{margin-bottom:0}
.console-body .strip .fx-section.is-rack-v2 .fxslot-row:not(.is-empty){cursor:grab;user-select:none;touch-action:none}
.console-body .strip .fx-section.is-rack-v2 .fxslot-row:not(.is-empty):active{cursor:grabbing}
.console-body .strip .fx-section.is-rack-v2 .fx-pick{
 flex:1 1 0;min-width:0;max-width:100%;height:24px!important;
 text-align:left;overflow:hidden;text-overflow:ellipsis;white-space:nowrap;appearance:none;
 background:transparent!important;border:0;padding:0 1px;cursor:pointer;
 color:#e0e8ec!important;font:500 12px/1.2 'Segoe UI',Arial,sans-serif!important;letter-spacing:-.15px;
}
.console-body .strip .fx-section.is-rack-v2 .fx-pick:focus-visible{outline:1px solid #95d8ea;outline-offset:-1px}
.console-body .strip .fx-section.is-rack-v2 .fxslot-row:not(.is-empty)[data-fx-effective="false"]{
 background:linear-gradient(#202426d9,#202426d9),var(--armix-grain),#202426!important;
 background-size:100% 100%,256px 128px!important;
 border-top-color:#42484b!important;border-left-color:#393e41!important;border-right-color:#24282a!important;border-bottom-color:#080a0b!important;box-shadow:none!important;
}
.console-body .strip .fx-section.is-rack-v2 .fxslot-row:not(.is-empty)[data-fx-effective="false"] .fx-pick{color:#a2aaae!important}
.console-body .strip .fx-section.is-rack-v2 .fxslot-row.is-empty{
 background:#1b1e20!important;border:1px dashed #555a5d!important;box-shadow:none!important;
}
.console-body .strip .fx-section.is-rack-v2 .fx-pick.empty{color:#9aaeb6!important;font-weight:500!important}
"""

def apply_fx_rack_interaction(html, assets=None):
    start=html.index('function paintMainWireFragment(strip,edge,isMain){')
    end=html.index('\nfunction syncMainWireFragments()',start)
    html=html[:start]+'''function paintMainWireFragment(strip,edge,isMain){
 strip?.querySelectorAll('.wire-main-fragment').forEach(layer=>layer.remove());
}'''+html[end:]
    anchor='function moveReferenceFx(t,from,to){\n'
    html=once(html,anchor,anchor+''' if(window.__JUCE__?.backend){
  ensureFxInsertIds(t);
  return !!window.ArSonFxRackAuthority?.move?.(t.id,from,t.id,to,t.fxInsertIds[from]?.id);
 }
''',"native MOVE_INSERT bridge")
    html=once(html,
        "document.querySelector('.strip[data-id=\"'+t.id+'\"] .fx-grip[data-insert-id=\"'+id+'\"]')?.focus();",
        "document.querySelector('.strip[data-id=\"'+t.id+'\"] .fxslot-row[data-insert-id=\"'+id+'\"] .fx-pick')?.focus({preventScroll:true});",
        "preserve keyboard focus after handle-free reorder")
    html=once(html,'Ctrl+Z on grip to undo','Ctrl+Z on FX name to undo',
              "retire grip keyboard tooltip")
    anchor='function undoReferenceFx(t){\n'
    html=once(html,anchor,anchor+' if(undoFxTransfer(t))return true;\n',"transfer undo")
    before="const i=Number(btn.dataset.slot);t.fx[i]='None';t.slotBypass[i]=false;if(t.fxInsertIds)t.fxInsertIds[i]=null;fxReorderUndo=null;refreshStrip(t);"
    html=once(html,before,"const i=Number(btn.dataset.slot);removeFxReference(t,i);","remove compactly")

    # The whole occupied FX slot is the drag surface. Power and Delete keep
    # their native click semantics; there is no extra grab handle or DnD owner.
    grip_start="if(name!=='None')out+='<button type=\"button\" class=\"grip fx-grip\""
    grip_end='<button class="mx-util-key" data-util-kind="fx-remove"'
    if html.count(grip_start)!=1:
        raise ValueError("FX grip markup drift")
    a=html.index(grip_start)
    b=html.index(grip_end,a)
    html=html[:a]+"if(name!=='None')out+='"+html[b:]
    # V2 material scope and capacity are derived from existing rack state.
    start=html.index('function sectionFx(t){')
    stop=html.index("\n}",start)
    rack=html[start:stop]
    rack=once(rack,'class="section fx-section'+ "'",'class="section fx-section is-rack-v2'+ "'", "rack-only material scope")
    rack=once(rack,'<span class="sym">fx</span><span class="hint">FX \'+used.length+\'</span><span class="push"></span>',
        '<span class="hint">FX RACK</span><span class="push"></span><span class="fx-capacity" aria-label="\'+used.length+\' of \'+t.fx.length+\' inserts">\'+used.length+\'/\'+t.fx.length+\'</span>', "rack capacity")
    import re
    rack=re.sub(r' title="[^"\n]*"', '', rack)
    rack=once(rack,"Choose plugin for '+escapeHtml(t.name)+' insert '+(i+1)",
        "'+(name==='None'?'Add FX':'Open '+escapeHtml(name))+' · '+escapeHtml(t.name)+' insert '+(i+1)", "accessible full plugin name")
    html=html[:start]+rack+html[stop:]
    # Only the deployed rack/slot glyphs change. SVG inherits the button ink;
    # 3.2-unit strokes and the shared centre are preserved by V2.1 geometry.
    for icon, path, count in (
        ("power_settings_new", "M7 5.5a9 9 0 1 0 10 0M12 2v10", 2),
        ("delete_forever", "M6 6l12 12M18 6L6 18", 1),
    ):
        before = 'materialIcon("' + icon + '")'
        after = """'<svg class="mi-svg" viewBox="0 0 24 24" width="16" height="16" fill="none" focusable="false" aria-hidden="true"><path d="PATH" fill="none" stroke="currentColor" stroke-width="3.2" stroke-linecap="round" stroke-linejoin="round"/></svg>'""".replace("PATH", path)
        if html.count(before) != count:
            raise ValueError("FX micro glyph anchor drift: " + icon)
        html = html.replace(before, after)
    a=html.index("/* FX V53: the focused 16px grip alone owns drag;")
    b=html.index("document.querySelector('.console-body').addEventListener('pointerover'",a)
    html=html[:a]+'''/* Native and Pages share one row-wide pointer gesture (see assembled JS).
   Keyboard move/undo lives on the existing, focusable plugin-name button. */
consoleBody.addEventListener('keydown',e=>{
 const button=e.target.closest?.('.fx-pick:not(.empty)');
 if(!button)return;
 const t=findTrack(button),from=Number(button.dataset.slot);
 if(!t)return;
 if((e.ctrlKey||e.metaKey)&&e.key.toLowerCase()==='z'){
  e.preventDefault();undoReferenceFx(t);return;
 }
 if(e.altKey&&!e.ctrlKey&&!e.metaKey&&['ArrowUp','ArrowDown'].includes(e.key)){
  e.preventDefault();
  const used=t.fx.map((name,i)=>name==='None'?-1:i).filter(i=>i>=0);
  const current=used.indexOf(from),next=used[current+(e.key==='ArrowUp'?-1:1)];
  if(Number.isInteger(next)&&!moveReferenceFx(t,from,next))say('FX move unavailable');
 }
},true);
'''+html[b:]
    anchor='restorePluginPreferences();init();\n})();'
    html=once(html,anchor,(ROOT/'approved_fx_rack_interaction.js').read_text()+'\n'+anchor,"pointer drag composer")
    if assets is not None:
        sheet=Path(assets)/'mixer-fx-rack.css'
        css=sheet.read_text(encoding='utf-8')
        a=css.index('.fxslot-row .grip{')
        b=css.index('@media(max-height:750px)',a)
        css=css[:a]+css[b:]
        css=once(css,
          '.console-body .strip .fxslot-row .grip .mi-svg{width:13px;height:14px;pointer-events:none}\n\n.console-body .fx-section .grip{display:inline-flex;align-items:center;justify-content:center}\n.console-body .fx-section .grip .mi-svg{width:13px;height:15px}\n\n',
          '',"remove retired grip visual selectors")
        css=once(css,'.fx-grip{touch-action:none;}',
          '.fxslot-row:not(.is-empty){touch-action:none;}',"row pointer touch ownership")
        css=once(css,'.fxslot-row{cursor:default}',
          '.fxslot-row{cursor:default}\n'
          '.fxslot-row:not(.is-empty){cursor:grab;user-select:none}\n'
          '.fxslot-row:not(.is-empty):active{cursor:grabbing}\n'
          '.fxslot-row:not(.is-empty) .fx-pick{cursor:grab}',
          "row drag pointer affordance")
        # Replace obsolete rack row/material declarations in their owner.
        # Preserve the placeholder, rail layout, drag ghost and editor CSS.
        begin=css.index('.fxslot-list{height:auto;')
        end=css.index('/* M3: a vacant insert',begin)
        css=css[:begin]+RACK_V2_CSS+css[end:]
        css=once(css,'.fxslot-row{display:flex;align-items:center;height:20px;border-bottom:1px solid #303234;gap:2px}',
            '.fxslot-row{display:flex;align-items:center;gap:2px}',"remove legacy row dimensions")
        css=once(css,'.fxslot-row:last-child{border-bottom:0}\n','',"uniform module edges")
        css=once(css,'@media(max-height:750px){\n.fxslot-row{height:18px;min-height:18px;flex-basis:18px}\n\n}\n@media(max-height:610px){\n\n}\n','',"remove retired responsive rows")
        sheet.write_text(css,encoding='utf-8')
    return html
