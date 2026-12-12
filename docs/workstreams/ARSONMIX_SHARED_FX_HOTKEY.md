# Shared FX power shortcuts

Assign the same chord to separate FX power targets via the existing FX
context menu. In the native primary mixer choose **Assign or edit FX shortcut**
from the insert menu, select the key/modifiers and click **Save**. The rack
menu offers the same editor for rack bypass. Both renderers use the same
canonical registry and persistence. The WebView registry labels compatible active rows as **GROUP · N**.
The first press bypasses the whole group if any member is enabled; once all
members are bypassed, the next press enables them all. This reads saved local
FX bypass flags, not the independent Global FX A/B override.

A rack master cannot share a chord with an insert belonging to that rack.
Distinct racks and inserts on other channels can share; emergency, SoundPad,
mute/solo and parameter mappings remain exclusive. A stale channel, replaced
instance, ambiguous token, stale PCM revision or unavailable graph rejects
the whole group before any power flag is applied. Remove or retarget an
obsolete mapping in the register. No device restart, plugin reload, audio
thread waits, or topology publish is involved; per-FX fades retain their
normal timing and may not start on the same sample.

The local journal and .smix retain a legacy-compatible one-row-per-chord
projection plus optional additional group members. Old versions can still
load primary mappings, but do not use resaving in an old app to preserve
new group members. The native Windows poll still reads each configured key
once per tick and fires once until release; capture and global-priority
behavior is unchanged.

FIELD: assign two FX across channels, begin with mixed bypass flags, press
twice and confirm that the FX racks show all bypassed and all enabled in
turn. Repeat with a held key, save/open, and with an old FX instance removed.
Check audio continuity and confirm emergency/SoundPad shortcuts remain
exclusive. The Linux fixture does not replace physical Windows keyboard,
WebView or ASIO validation.
