"""Approved rounded micro key shape, composed in the existing CSS owner.

Keep the historical V28 source and original PNG state tiles byte-identical.
Only deployed control material changes; no event, native or audio state change.
"""
from pathlib import Path
from urllib.parse import quote

def apply_rounded_micro_keys(assets: Path) -> None:
    path = assets / "mixer-utility-controls.css"
    css = path.read_text(encoding="utf-8")
    # Width/min-width occur in base, phase and remove rules. Height remains 17px.
    # The 25x15 format key retains its existing independent dimensions.
    anchors = (("width:17px;", "width:21px;", 6),
               ("border-radius:0;", "border-radius:4px;", 1))
    for before, after, count in anchors:
        if css.count(before) != count:
            raise ValueError("Rounded micro key CSS anchor drift: " + before)
        css = css.replace(before, after)
    css = css.replace("V20 true-square metal faces", "Rounded rectangular metal faces")
    # The vacant insert is not a control, but it reserves the exact same
    # horizontal lane and height as the instantiated 24x24 FX power key.
    rack = assets / "mixer-fx-rack.css"
    rack_css = rack.read_text(encoding="utf-8")
    old = "flex:0 0 17px;width:17px;height:17px;min-width:17px;"
    new = "flex:0 0 24px;width:24px;height:24px;min-width:24px;"
    if rack_css.count(old) != 1:
        raise ValueError("Rounded micro key FX placeholder anchor drift")
    rack_css = rack_css.replace(old, new, 1).replace(
        "Preserve its 17px hardware", "Preserve its 24px hardware", 1)
    path.write_text(css, encoding="utf-8")
    rack.write_text(rack_css, encoding="utf-8")


    # V2.1: shared recessed face; rack hit target grows vertically only.
    rack_key = '.app .console-body .strip button.mx-util-key:is([data-util-kind="fx-main"],[data-util-kind="fx-slot"])[aria-pressed]'
    editor_key = 'body :is(.mx-peq-global,.mx-comp-power,.mx-harm-power,.armix-builtin-fx-power)'
    # Approved prototype: one normalized circle, all layers share (50,50).
    # Outer rim 100%, well 96.2%, raised cap 71.3%, inner face 63.7%.
    # Static vector material, no filters, external glow or motion.
    def svg_url(svg):
        return 'url("data:image/svg+xml,' + quote(svg, safe="") + '")'

    def material(led, bright, mid, dim):
        return svg_url(f"""<svg xmlns="http://www.w3.org/2000/svg" viewBox="0 0 100 100">
        <defs>
          <linearGradient id="rim" x1="0" y1="0" x2="0" y2="1">
            <stop offset="0" stop-color="#111"/><stop offset=".28" stop-color="#292929"/>
            <stop offset=".62" stop-color="#686868"/><stop offset="1" stop-color="#c2c2c2"/>
          </linearGradient>
          <radialGradient id="well">
            <stop offset=".724" stop-color="#212121"/><stop offset=".735" stop-color="{dim}"/>
            <stop offset=".772" stop-color="{bright}"/><stop offset=".791" stop-color="{led}"/>
            <stop offset=".85" stop-color="{mid}"/><stop offset=".94" stop-color="{dim}"/>
            <stop offset=".99" stop-color="#191919"/><stop offset="1" stop-color="#191919"/>
          </radialGradient>
          <linearGradient id="cap" x1="0" y1="0" x2="0" y2="1">
            <stop offset="0" stop-color="#535353"/><stop offset=".45" stop-color="#363636"/><stop offset="1" stop-color="#171717"/>
          </linearGradient>
          <linearGradient id="face" x1="0" y1="0" x2="0" y2="1">
            <stop offset="0" stop-color="#191919"/><stop offset=".4" stop-color="#2a2a2a"/><stop offset="1" stop-color="#4d4d4d"/>
          </linearGradient>
        </defs>
        <circle cx="50" cy="50" r="50" fill="url(#rim)"/>
        <circle cx="50" cy="50" r="48.1" fill="url(#well)"/>
        <circle cx="50" cy="50" r="35.65" fill="url(#cap)"/>
        <circle cx="50" cy="50" r="31.8711" fill="url(#face)"/>
        <path d="M18.129 50 A31.871 31.871 0 0 1 81.871 50" fill="none" stroke="#fff" stroke-opacity=".16" stroke-width=".55"/>
        </svg>""")

    def palette(state="off"):
        colors = {
            "on": ("#38f568","#83ff9b","#159f3b","#194b28","#38f568"),
            "delete": ("#e83c48","#ff6971","#a52232","#4c1920","#ff737b"),
            "rack-off": ("#c38b42","#e7b86e","#93602d","#513b27","#f0c483"),
            "off": ("#34393b","#42494c","#292e30","#24282a","#9ba8ae"),
        }
        led, bright, mid, dim, ink = colors[state]
        return (f'--fx-led:{led};--fx-led-bright:{bright};--fx-led-mid:{mid};'
                f'--fx-led-dim:{dim};--fx-ink:{ink};--fx-material:{material(led,bright,mid,dim)};')

    def cap(selector, size):
        return f'''{selector}::after{{
 content:"";display:block;position:absolute;pointer-events:none;
 width:{size}px;height:{size}px;left:50%;top:50%;margin:0;
 transform:translate(-50%,-50%);border-radius:50%;z-index:0;
 background:var(--fx-material) center/100% 100% no-repeat;
}}
'''

    def glyph(selector, size):
        # Owner refinement: power viewport is 54.1% of disc (10% larger).
        # Preserve concentric alignment and the same 3.2-unit SVG stroke.
        # Explicit shared centre, not flex alignment or font-dependent metrics.
        return f'''{selector} > svg.mi-svg{{
 position:absolute;left:50%;top:50%;margin:0;padding:0;
 width:{size}px;height:{size}px;min-width:0;min-height:0;
 max-width:none;max-height:none;transform:translate(-50%,-50%);
 display:block;pointer-events:none;z-index:1;overflow:visible;fill:none;
}}
'''
    # Preserve the SVG glyph and centre; enlarge only rack hit height.
    # FX power and remove share the existing approved 3D face.
    # Input polarity and M/ST use one square metal key material. Historical PNG
    # assets remain available for the locked reference, never stretched.
    input_key = '.app .console-body .strip button.mx-util-key:is([data-util-kind="phase"],[data-util-kind="format"])'
    css += f'''\n{input_key}{{
 width:20px!important;min-width:20px!important;max-width:20px!important;
 height:20px!important;min-height:20px!important;max-height:20px!important;flex:0 0 20px!important;
 box-sizing:border-box!important;padding:0!important;border-radius:2px!important;
 border:1px solid #15181a!important;background:linear-gradient(#747a7e,#4c5155 48%,#35393d)!important;
 box-shadow:inset 0 1px #d6dade55,inset 0 -1px #131619!important;
 color:#edf1f3!important;font:650 10px/1 'Segoe UI',Arial,sans-serif!important;
}}
{input_key}[aria-pressed="true"]{{
 background:linear-gradient(#438195,#245263 55%,#183a46)!important;
 border-color:#17333d!important;box-shadow:inset 0 1px #b2e9f56b,inset 0 -1px #0c242e!important;
 color:#f0fbff!important;
}}
{input_key}[data-util-kind="phase"][aria-pressed="true"]{{
 background:linear-gradient(#a57532,#73501e 55%,#4b3216)!important;
 border-color:#483016!important;color:#fff3d4!important;
}}
{input_key}:disabled{{color:#a9afb3!important;cursor:default!important;}}
{input_key}[data-util-kind="phase"] svg.mi-svg{{width:14px!important;height:14px!important;fill:currentColor!important;}}
'''
    global_key = rack_key.replace('.console-body', '.console-body.global-fx-bypassed')
    css += '\n/* FX Rack V2.6: 24x24 hit box, circular 22px face. */\n'
    css += f'{rack_key}{{{palette()}background:transparent;box-shadow:none;isolation:isolate;color:var(--fx-ink);}}\n'
    css += f'{rack_key}[aria-pressed="true"]{{{palette("on")}}}\n'
    css += f'{global_key}{{{palette()}color:var(--fx-ink);background:transparent;}}\n'
    css += f'{rack_key}{{width:24px!important;min-width:24px!important;max-width:24px!important;height:24px!important;min-height:24px!important;max-height:24px!important;}}\n'
    css += cap(rack_key, 22)
    css += glyph(rack_key, 13.5)
    # Collapsed 23px rail retains a compact master switch without clipping.
    collapsed_main = rack_key.replace('.console-body', '.console-body.collapsed-fx').replace('[aria-pressed]', '[data-util-kind="fx-main"][aria-pressed]')
    css += f'{collapsed_main}{{width:21px!important;min-width:21px!important;max-width:21px!important;height:21px!important;min-height:21px!important;max-height:21px!important;}}\n'
    css += cap(collapsed_main, 19)
    css += glyph(collapsed_main, 11.5)
    # Momentary destructive action: neutral socket at rest, red LED only
    # during the existing native button press. Never use aria-pressed or
    # change the click action or global FX state.
    remove_key = '.app .console-body .strip button.mx-util-key[data-util-kind="fx-remove"]'
    css += f'{remove_key}{{{palette()}--fx-ink:#c1b8bb;background:transparent;box-shadow:none;isolation:isolate;color:var(--fx-ink);}}\n'
    css += f'{remove_key}:active:not(:disabled){{{palette("delete")}background:transparent;border:0;box-shadow:none;color:var(--fx-ink);}}\n'
    css += f'{remove_key}{{width:24px!important;min-width:24px!important;max-width:24px!important;height:24px!important;min-height:24px!important;max-height:24px!important;}}\n'
    css += cap(remove_key, 22)
    css += glyph(remove_key, 14)
    path.write_text(css, encoding="utf-8")

    # Replace only the shared editor power chrome in the composed owner.
    # Keep accepted state, rack gate, unavailable state and hit dimensions.
    context = assets / "mixer-contextual-buttons.css"
    editor = context.read_text(encoding="utf-8")
    start = editor.index(editor_key + '{')
    end = editor.index('\n', editor.index(editor_key + ':focus-visible', start))
    old = editor[start:end]
    if old.count('[data-fx-state=') != 4:
        raise ValueError("Built-in FX power chrome anchor drift")
    new = f'''{editor_key}{{
 display:inline-flex!important;align-items:center!important;justify-content:center!important;
 box-sizing:border-box!important;flex:0 0 26px!important;width:26px!important;min-width:26px!important;max-width:26px!important;
 height:24px!important;min-height:24px!important;max-height:24px!important;
 position:relative!important;isolation:isolate;opacity:1!important;padding:0!important;
 border:0!important;border-radius:50%!important;background:transparent!important;box-shadow:none!important;
 font-size:0!important;font-family:"Segoe UI Symbol","DejaVu Sans",sans-serif!important;
 font-weight:700!important;line-height:1!important;letter-spacing:0!important;text-align:center!important;
 filter:none!important;margin:0!important;transition:none!important;text-shadow:none!important;
 {palette()}color:var(--fx-ink)!important;
}}
{editor_key}[data-fx-state="on"]{{{palette("on")}}}
{editor_key}[data-fx-state="rack-off"]{{{palette("rack-off")}cursor:not-allowed!important;}}
{editor_key}[data-fx-state="unknown"]{{--fx-ink:#647078;cursor:not-allowed!important;}}
{editor_key}:focus-visible{{outline:2px solid #9cdbe7!important;outline-offset:2px!important;}}
'''
    new += cap(editor_key, 24)
    # Keep accessible button text/ARIA, paint the same font-independent SVG.
    power_mask = svg_url("""<svg xmlns="http://www.w3.org/2000/svg" viewBox="0 0 24 24"><path d="M7 5.5a9 9 0 1 0 10 0M12 2v10" fill="none" stroke="white" stroke-width="3.2" stroke-linecap="round" stroke-linejoin="round"/></svg>""")
    new += f'''{editor_key}::before{{
 content:"";display:block;position:absolute;left:50%;top:50%;
 width:12.99px;height:12.99px;margin:0;padding:0;
 transform:translate(-50%,-50%);pointer-events:none;z-index:1;
 background:currentColor;mask:{power_mask} center/contain no-repeat;
}}
'''
    editor = editor[:start] + new + editor[end:]
    # SonKu's old rectangle-specific exception must not paint a second rim.
    sonku_start = editor.index('body #mxNativeSonKu #skPower:not(')
    sonku_end = editor.index('}', sonku_start) + 1
    editor = editor[:sonku_start] + editor[sonku_end:]
    context.write_text(editor, encoding="utf-8")
