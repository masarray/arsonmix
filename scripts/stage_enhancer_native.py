# SPDX-License-Identifier: AGPL-3.0-only
"""Stage approved V6 into the existing native resource bundle, never another public route."""
import json, re, shutil
from pathlib import Path
ROOT=Path(__file__).resolve().parents[1]
def stage_enhancer(assets):
    source=ROOT/"design-references/enhancer"
    seed=ROOT/"site/preview-v2/assets"
    text=lambda p:p.read_text("utf-8")
    markup=re.search(r'<section class="unit".*?</section><div id="closed-preview"',text(source/"index.html"),re.S).group(0).rsplit('<div id="closed-preview"',1)[0]
    markup=markup.replace('class="head"','class="head enhancer-header"').replace('ArSonMix Enhancer design preview','ArSonMix Enhancer').replace('Illustrative stereo output meter, not live audio','Native stereo output sample-peak meter')
    shared="\n".join(text(seed/name) for name in ("mixer-contextual-buttons.css","mixer-meter-display.css","mixer-fx-rack.css"))
    # Adapt canonical document selectors to the existing native shadow scope.
    # Keep all shared declarations, colors, geometry and icon unchanged.
    shared=shared.replace(":is(.app,body) :is(",":is(.app,body,.enhancer-shell) :is(")
    shared=shared.replace("body :is(.mx-peq-global,",":is(body,.enhancer-shell) :is(.mx-peq-global,")
    shared=shared.replace("body .armix-fx-caption-pair",":is(body,.enhancer-shell) .armix-fx-caption-pair")
    own=text(source/"enhancer.css")
    fonts="\n".join(re.findall(r'@font-face\{[^}]*\}',own))
    own=re.sub(r'@font-face\{[^}]*\}','',own)
    style=(shared+"\n"+own).replace(":root",":host")
    style+="\n:host{display:block;background:transparent!important}:host([hidden]){display:none!important}.enhancer-shell{width:100%;font-family:Inter,Arial,sans-serif}.unit{width:100%;box-shadow:0 6px 18px #000b}.enhancer-header{touch-action:none}.peak-led.is-on{background:#f34b35!important;box-shadow:0 0 4px #ff512e!important}"
    copies={"kt88-cold.png":source/"assets/kt88-cold.png","kt88-warm.png":source/"assets/kt88-warm.png",
            "Doto.woff2":source/"fonts/Doto.woff2","Doto-LICENSE.txt":source/"fonts/Doto-LICENSE.txt",
            "InterVariable.woff2":ROOT/"site/fonts/InterVariable.woff2",
            "knob.png":seed/"mixer-gain-knob-brushed-steel.png","brushed-metal.jpg":seed/"geq31-brushed-metal.jpg"}
    for name,path in copies.items():
        shutil.copy2(path,assets/("enhancer-"+name))
        style=style.replace('url("'+name+'")','url("assets/enhancer-'+name+'")')
        fonts=fonts.replace('url("'+name+'")','url("assets/enhancer-'+name+'")')
    sources=[text(source/name) for name in ("EnhancerViewModel.mjs","editor.mjs","native_entry.mjs")]
    code="\n".join(re.sub(r"^export ","",re.sub(r"^import .*?;\s*$","",part,flags=re.M),flags=re.M) for part in sources)
    (assets/"enhancer-native.js").write_text("(()=>{\n'use strict';\nconst enhancerMarkup="+json.dumps(markup)+";\nconst enhancerStyle="+json.dumps(style)+";\nconst enhancerFonts="+json.dumps(fonts)+";\n"+code+"\n})();\n",encoding="utf-8")
