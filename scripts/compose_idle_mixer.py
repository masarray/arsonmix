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
    return without_mixer_tooltips(html)
