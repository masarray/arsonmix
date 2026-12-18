#!/usr/bin/env bash
# Launch the extracted end-user executable without flags on an isolated X11
# desktop. This is a GUI/package smoke, not a physical audio test.
set -euo pipefail
asset="$(realpath "${1:?path to packaged Linux tar.gz}")"
if [[ "${2:-}" != "--under-xvfb" ]]; then
  exec timeout --kill-after=5s 75s xvfb-run -a -s "-screen 0 1440x900x24" bash "$0" "$asset" --under-xvfb
fi
tmp="$(mktemp -d)"
pid=""
cleanup() {
  if [[ -n "$pid" ]]; then
    kill -TERM "$pid" 2>/dev/null || true
    for _ in {1..10}; do
      if ! kill -0 "$pid" 2>/dev/null; then break; fi
      sleep 0.1
    done
    kill -KILL "$pid" 2>/dev/null || true
    wait "$pid" 2>/dev/null || true
  fi
  rm -rf -- "$tmp"
}
trap cleanup EXIT
mkdir -p "$tmp/extract" "$tmp/home" "$tmp/config" "$tmp/data" "$tmp/cache" "$tmp/runtime" "$tmp/launch"
chmod 700 "$tmp/runtime"
python3 - "$asset" "$tmp/extract" <<'PY'
import pathlib, sys, tarfile
asset, destination = sys.argv[1:]
with tarfile.open(asset, "r:gz") as archive:
    expected = {"ArSonMix": "dir", "ArSonMix/ArSonMix": "file", "ArSonMix/README-TEST.txt": "file"}
    for member in archive:
        kind = expected.pop(member.name, None)
        if not ((kind == "dir" and member.isdir()) or (kind == "file" and member.isfile())):
            raise SystemExit(f"Unexpected Linux package member: {member.name!r}")
    if expected:
        raise SystemExit(f"Missing Linux package members: {sorted(expected)}")
    archive.extractall(pathlib.Path(destination), filter="data")
PY
app="$tmp/extract/ArSonMix/ArSonMix"
test -x "$app"
deps="$(ldd "$app")"
if grep -Eqi 'not found|lib(webkit|javascriptcore|gtk)' <<< "$deps"; then
  printf '%s\n' "$deps" >&2
  exit 1
fi

# Use a different working directory and no inherited overrides, test flags,
# setup XML, audio profile, or package-local configuration for a true first run.
cd "$tmp/launch"
env -i PATH="$PATH" LANG=C.UTF-8 DISPLAY="$DISPLAY" XAUTHORITY="$XAUTHORITY" \
  HOME="$tmp/home" XDG_CONFIG_HOME="$tmp/config" XDG_DATA_HOME="$tmp/data" \
  XDG_CACHE_HOME="$tmp/cache" XDG_RUNTIME_DIR="$tmp/runtime" "$app" > "$tmp/launch.log" 2>&1 &
pid=$!
window=""
for _ in {1..120}; do
  if ! kill -0 "$pid" 2>/dev/null; then break; fi
  tree="$(xwininfo -root -tree)"
  # JUCE's native primary window identifies itself independently of a
  # splash/recovery/legacy window. Require the mapped main window, not merely a process.
  window="$(awk '/"ArSonMix - Native SVG \/ JUCE FIELD"/ { print $1; exit }' <<< "$tree")"
  if [[ -n "$window" ]] &&
     [[ "$(xprop -id "$window" _NET_WM_PID)" == "_NET_WM_PID(CARDINAL) = $pid" ]] &&
     xwininfo -id "$window" | grep -q 'Map State: IsViewable'; then break; fi
  window=""
  sleep 0.25
done
if [[ -z "$window" ]]; then
  echo "No viewable Native JUCE main window from the packaged executable" >&2
  xwininfo -root -tree >&2 || true
  cat "$tmp/launch.log" >&2
  exit 1
fi
sleep 2
kill -0 "$pid"
xwininfo -id "$window" | grep 'Map State: IsViewable'
printf 'ARSONMIX_LINUX_PACKAGE_LAUNCH_PASS SHA256=%s (GUI only, no physical audio claim)\n' "$(sha256sum "$asset" | cut -d' ' -f1)"
