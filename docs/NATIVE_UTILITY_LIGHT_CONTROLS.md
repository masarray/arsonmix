# Native utility controls · WebView Beta.6 parity audit

Reference: [WebView Beta.6](https://github.com/masarray/arsonmix/tree/b12142f5a624602f5425817a5aa738a211a340bc), its composed Plugin Manager rule in `scripts/compose_operator_ux.py` (`--plugin-control-height:34px`), and the [editable light states](https://www.figma.com/design/fI4OYD8s0Tj91TmIZKQpcW?node-id=878-13520). All dimensions below are JUCE logical pixels, before monitor scaling. Do not infer native dimensions from the scaled WebView screenshots alone.

| Surface | What was too short | Layout after audit |
|---|---|---|
| MIDI Quick Learn | 183 px outer height clipped the 34 px footer allocation; visible key about 20 px in the report | 384 × 202 when work area allows, 34 px selector, 32 px actions. Fixed-size action row is reserved before the status text. Full MIDI Control Surface retains its already approved hardware-pad identity. |
| Plugin Manager | 28 px footer controls next to larger filters | 34 px actions, search, dropdowns and footer controls; 36 px inventory rows retained |
| WIRE Navigator / Routing Matrix | 26–28 px command keys | 32 px commands, 34 px navigator search/selection, 30 px list rows; matrix crosspoints remain a dense grid |
| Logical I/O | 26–28 px tabs, fields and actions | 32 px tabs/actions and 34 px fields, existing confirmation and readback retained |
| Performance Monitor | 28 px actions after padding | 32 px actions; metric cards and 25 px readout rows are not controls |
| Audio I/O / Named Presets | 30 px primary actions, 26 px preset fields after padding | 32 px Apply/Refresh and preset actions, 34 px ordinary selectors/fields; 35 px Setup tabs already adequate; dense, uniquely spaced hardware pin rows untouched |
| Show Library / FX Picker / Project confirmation / secondary output | Actions and inputs from 28 to 30 px | 32 px actions, 34 px fields where present; grid/readouts retain their density |
| Hotkey / Channel Identity | 26–29 px fields/actions; 23 px identity tabs | 34 px editor fields and 32 px actions; 26 px identity tabs and icon/swatch geometry retained |
| Close | 24 px, but inactive JUCE caption disabled its mouse states | Same original 24 px hitbox and SVG; warm hover, red press and independent keyboard focus |

A utility lamp stays restrained at rest. Momentary commands illuminate only while pressed; toggles illuminate only while their state is selected, and catalog Favorite reflects its accepted snapshot. No new timers, per-frame blurs, asset decodes or DSP work. The size tokens apply to first-party utility views, not the approved DSP editor, Player, SoundPad, OS or vendor chrome. Asset-specific rulers, toggles and routing cells are not enlarged to form height. See [WCAG2ICT target sizing](https://www.w3.org/TR/wcag2ict/) for the distinction between visible face size and target size.

CI checks the native renderer, exact source, packaged startup and the control hierarchy. Manual pointer interaction, physical DPI appearance and pixel parity with WebView are separate Windows acceptance checks.
