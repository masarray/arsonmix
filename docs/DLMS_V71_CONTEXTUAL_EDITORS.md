# DLMS V7.1 — contextual module interaction contract

Figma original design retained; 21 module editor states at 1008 / 700 / 528 px on page 549:18187. Click toolbar or rack to open selected module, X closes, editor stays inside mixer pane. Prototype is a visual navigation model, not live DSP; example values are illustrative. In native, clicked output identity selects canonical session state, no duplicated parameters. Output PEQ, COMP, DELAY/POL, LIMIT, ROUTING, OUTPUT MAP reuse existing edit/route methods and revision checks. Static transfer curves are calculated from accepted settings (not measured PCM). Input PEQ and AFS remain explicitly pending: no fake control state or per-band AFS.

Figma references (narrow 528): [PEQ](https://www.figma.com/design/fI4OYD8s0Tj91TmIZKQpcW/?node-id=620-12866), [COMP](https://www.figma.com/design/fI4OYD8s0Tj91TmIZKQpcW/?node-id=620-12994), [DELAY](https://www.figma.com/design/fI4OYD8s0Tj91TmIZKQpcW/?node-id=620-12942), [LIMIT](https://www.figma.com/design/fI4OYD8s0Tj91TmIZKQpcW/?node-id=620-13053), [ROUTING](https://www.figma.com/design/fI4OYD8s0Tj91TmIZKQpcW/?node-id=620-12729), [MAP](https://www.figma.com/design/fI4OYD8s0Tj91TmIZKQpcW/?node-id=620-13100).

AFS uses existing V3 frames 617:11617, 617:12995, 617:14481, owned by #1206 / #1213. AFS is a single full-range DLMS stage before crossover, no per-output AFS. Coordinate on same page/PRs, preserve each other's nodes; no second AFS engine. Native AFS binding not implemented by this change.

Scope: source interaction increment; Windows raster, exact graphical parity, drag gesture and physical audio acceptance remain unverified. Do not claim Figma prototype = running mixer.
