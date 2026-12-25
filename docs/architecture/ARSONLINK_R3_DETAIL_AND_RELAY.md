# ArSonLink R3: canonical FX / WIRE details and Internet relay prototype

R3 retains R2's opt-in developer flag, single owner consent, immediate Stop,
private invitation, TLS 1.3 pin and local input priority. It is not a public
feature or full mixer authority claim. No network operations execute in the audio
callback. The helper can close the detail window without ending the session.

## Accepted control surface

The native detail window uses host-issued immutable channel and edge IDs,
bounded complete page snapshots, actual FX slot instance IDs and catalog IDs,
and a monotonic transaction sequence. Its actions are rack and insert power,
built-in FX add/remove/reorder, primary route, silent send add/remove, PRE/POST
tap, send gain and enable. The host rechecks the workspace/device/graph/roster,
detail revision fence, exact slot/edge identity, admitted built-in catalog and
local pointer/structural activity. The existing MixerIntentGate and dispatcher
own all actual mutation and later canonical readback. No arbitrary action or file
paths are accepted. A structural edit waits independently; regular fader/pan/
mute/solo can continue. A send is added silent; changing gain is explicit. No
new audio processor or audio callback allocation/locking is introduced.

The UI shows only capabilities delivered by a complete authoritative snapshot.
Pending UI actions are resolved by the actual terminal result AND minimum later
readback revision; timeout is not success. Local edits supersede conflicting
remote targets. Details are never inferred from the helper's local mixer.

## Remaining scope (do not advertise FullMixerSupport yet)

Individual FX editor parameter control and external plugins need canonical
typed parameter descriptors, not arbitrary JSON or plugin paths. Audio device
inventory already exists in Main.cpp via collectDeviceInventory(false),
applyCustomAudioDevice and publishAudioDeviceApplyAck; design a read-only
opaque host-issued profile/endpoint identity and revision-matched native apply
receipt. Do not expose free-form driver names, paths or open the device driver
from the network thread. Preserve the actual serialized device lifecycle and
separate it from normal scalar mixer controls, including rollback to working
route. Channels/buses lifecycle and dedicated audio I/O controls need additional
authority and physical two-PC acceptance. A one-time full mixer grant remains
the product goal, never per-action prompts; it cannot be advertised until these
specific controls are implemented and verified. No operating-system or shell
control and no arbitrary filesystem access.

## Internet transport prototype

tools/arsonlink_relay is an opt-in, standalone small service candidate. It
pairs random 128-bit room handles over outer TLS 1.3 and forwards bounded
opaque byte chunks. It has bounded room/IP admission, expiry, one pair and no
payload logging. Its default is loopback; there is no hosted service, account,
secret deployment or default public network listener. Outer TLS authenticates
the operator, NOT the mixer owner. Inner host TLS pin/one-use private token and
actual owner grant remain required and independent of room matching. The
loopback test performs a second TLS handshake through the relay using memory
BIOs, exact host fingerprint and bidirectional application payloads.
The native mixer still uses direct LAN TLS. Future work: bound native outer
TLS transport and OpenSSL BIO pair for the unchanged inner protocol, explicit
trusted relay discovery/endpoint, cancellation/reconnect/lease and field
interoperability. Raw TLS on 443 may not pass HTTP proxies; a future HTTPS
WebSocket front door is separate and must preserve inner ciphertext.

References: RFC 9846 TLS 1.3, RFC 6455 WebSocket; OpenSSL BIO_s_bio manual.
