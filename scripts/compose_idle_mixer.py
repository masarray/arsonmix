"""Canonical /preview/ idle UX composition; historical HTML remains immutable.

HTML title is advisory hover chrome, not the document <title> or song metadata.
Convert known markup and DOM writes to nonvisual accessible descriptions before
the parser runs. Native hooks use the same reversible conversion.
"""
import re

_MARKUP_TITLE = re.compile(r"""(?<!const)(?<!let)(?<!var)([ \t])title=(?=\\?["'])""")
_INLINE_RECEIVER = re.compile(r"\b(railFx|main|el\.parentElement|rail|btn|button)\.title\b")

def without_mixer_tooltips(source: str) -> str:
    source = _MARKUP_TITLE.sub(r"\1aria-description=", source)
    return _INLINE_RECEIVER.sub(r"\1.ariaDescription", source)

def apply_idle_mixer_policy(html: str) -> str:
    # Route preview on passive hover rebuilt the entire SVG, queried geometry,
    # and reconciled all strips. Explicit source selection and real drag/drop
    # remain authoritative; the small OUT proximity click envelope is retained.
    begin = "document.querySelector('.console-body').addEventListener('pointerover',e=>{\n const btn=e.target.closest?.('[data-action=\"wireRoute\"]');"
    end = "// Pointer-relative knob:"
    if html.count(begin) != 1:
        raise ValueError("Passive WIRE hover handler anchor drift")
    start = html.index(begin)
    stop = html.index(end, start)
    removed = html[start:stop]
    if removed.count("renderWireRouting();") != 2 or "pointerout" not in removed:
        raise ValueError("Passive WIRE hover ownership changed")
    html = html[:start] + "// Passive WIRE hover does not redraw routing; explicit gestures own it.\n" + html[stop:]
    old = " if(!dragging&&!!focus&&wireHoverId!==null&&wireHoverId!==source.id&&!outgoing.some(e=>e.destId===wireHoverId))\n  outgoing.push({sourceId:source.id,destId:wireHoverId,kind:'preview',preview:true});"
    if html.count(old) != 1:
        raise ValueError("Passive WIRE preview anchor drift")
    html = html.replace(old, "", 1)
    # No owner remains for the passive preview state.
    if html.count("wireHoverId=null") != 5:
        raise ValueError("Passive WIRE state anchor drift")
    html = html.replace(",wireHoverId=null", "").replace("wireHoverId=null;", "")
    return without_mixer_tooltips(html)

def apply_idle_mixer_chrome(assets) -> None:
    """Remove actual expensive passive-hover rules from the existing owner.

    Never add an override stylesheet; preserve base material, active/selected,
    keyboard focus, WIRE jack intent and all popup/menu interaction cues.
    """
    path = assets / "mixer-chrome-material.css"
    css = path.read_text(encoding="utf-8")
    rules = (
        ".console-body .strip-identity-top:hover{filter:brightness(1.10)!important}",
        ".console-body .switch-section .switch:hover{border-color:#91a9b3!important;filter:brightness(1.05)!important}",
    )
    for rule in rules:
        if css.count(rule) != 1:
            raise ValueError("Passive mixer paint anchor drift: " + rule)
        css = css.replace(rule, "", 1)
    # The copied production asset sizes tracks, MAIN and SoundPad from one
    # channel unit. Keep the historical V28 relocation source byte-exact.
    grid = ".console-body .tracks{grid-template-columns:repeat(var(--bank-columns,10),minmax(0,1fr))!important}"
    if css.count(grid) != 1:
        raise ValueError("Canonical channel-grid width anchor drift")
    css = css.replace(grid, grid.replace("minmax(0,1fr)", "var(--channel-w)"), 1)
    path.write_text(css, encoding="utf-8")
