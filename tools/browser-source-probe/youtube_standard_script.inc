// SPDX-License-Identifier: AGPL-3.0-only
// First-party page compatibility: omit only ad descriptors, not media or transport.
// Technique reference: Brave's default filter catalog includes uAssets; compare
// uAssets filters/filters.txt (desktop Shorts rule) and filters/quick-fixes.txt at 4d6a3276a74cf860acd7b741ae864d9ec0c69f43.
// Independently implemented here; no upstream scriptlets or remote code executed.
R"ARSONYT(
(() => {
    'use strict';
    if (window !== window.top || location.origin !== 'https://www.youtube.com' ||
        /^\/(?:embed|tv)(?:\/|$)/.test(location.pathname)) return;
    const key = Symbol.for('arsonmix.youtube.standard.v1');
    if (typeof window[key] === 'function') { window[key](true); return; }

    let enabled = true;
    const keys = ['adPlacements', 'adSlots', 'playerAds'];
    const has = Object.prototype.hasOwnProperty;
    const isObject = v => v !== null && typeof v === 'object' && !Array.isArray(v);
    function clean(player) {
        if (!isObject(player) || player.playabilityStatus?.status !== 'OK' ||
            !isObject(player.videoDetails) || typeof player.videoDetails.videoId !== 'string' ||
            !isObject(player.streamingData)) return;
        // Keep the real video, manifest, audio and playback authorization unchanged.
        let changed = false;
        for (const k of keys) if (Reflect.apply(has, player, [k])) changed = Reflect.deleteProperty(player, k) || changed;
        return changed;
    }
    function prune(value) {
        if (!enabled) return false;
        let changed = false;
        try {
            changed = !!clean(value);
            if (isObject(value)) {
                changed = !!clean(value.playerResponse) || changed;
                // YouTube prefetches a watch response while resolving a
                // link or Mix entry. Match the documented envelope, not
                // arbitrary nested keys, and leave navigation data intact.
                changed = !!clean(value.endpoint?.watchEndpoint?.unserializedPrefetchData?.playerResponse) || changed;
            }
            if (Array.isArray(value) && value.length <= 32)
                for (const item of value) if (isObject(item))
                    changed = !!clean(item.playerResponse) || changed;
        } catch (_) { /* Original player response remains usable. */ }
        return changed;
    }
    function shape(value) { prune(value); return value; }
    function pruneShorts(value) {
        if (!enabled || !isObject(value)) return false;
        const sequence = isObject(value.reelWatchSequenceResponse) ? value.reelWatchSequenceResponse : value;
        const entries = sequence.entries;
        if (!Array.isArray(entries) || entries.length > 128) return false;
        const kept = entries.filter(entry =>
            entry?.command?.reelWatchEndpoint?.adClientParams?.isAd !== true);
        if (kept.length === entries.length) return false;
        return Reflect.set(sequence, 'entries', kept);
    }
    function shapeShorts(value) {
        try { pruneShorts(value); } catch (_) { /* Frozen or unknown body stays usable. */ }
        return value;
    }

    // Initial watch pages may assign a JavaScript object directly, without JSON.parse.
    // Do not replace any property already owned by the site or another filter.
    if (!Reflect.apply(has, window, ['ytInitialPlayerResponse'])) {
        let initial;
        Object.defineProperty(window, 'ytInitialPlayerResponse', {
            configurable: true, enumerable: true,
            get() { return initial; },
            set(response) { initial = shape(response); }
        });
    }

    const origParse = JSON.parse;
    JSON.parse = function parse(text, reviver) {
        const value = Reflect.apply(origParse, this, arguments);
        // Preserve reviver semantics; only touch recognizable player payloads.
        return enabled && typeof reviver !== 'function' ? shape(value) : value;
    };

    function responseKind(address) {
        try {
            const url = new URL(address);
            if (url.origin !== 'https://www.youtube.com') return '';
            if (/^\/youtubei\/v1\/reel\/reel_watch_sequence\/?$/.test(url.pathname)) return 'shorts';
            return (/^\/youtubei\/v1\/(?:player|get_watch|resolve_url)\/?$/.test(url.pathname) ||
                 url.pathname === '/get_watch' || url.pathname === '/resolve_url' ||
                 (url.pathname === '/playlist' && !!url.searchParams.get('list')) ||
                 (url.pathname === '/watch' && !!url.searchParams.get('v'))) ? 'player' : '';
        } catch (_) { return ''; }
    }
    const stringify = JSON.stringify;
    function filterText(text, kind) {
        // Bounded, fail open and keep the original text byte-for-byte on no match.
        if (!enabled || typeof text !== 'string' || text.length > 1048576 ||
            !(kind === 'shorts' ? text.includes('"isAd"') :
                keys.some(k => text.includes('"' + k + '"')))) return text;
        try {
            const value = Reflect.apply(origParse, JSON, [text]);
            if (kind === 'shorts' ? pruneShorts(value) : prune(value))
                return Reflect.apply(stringify, JSON, [value]);
        } catch (_) { /* Non-JSON body or unsupported payload. */ }
        return text;
    }

    if (typeof Response === 'function') {
        for (const [method, filter] of [['json', shape], ['text', filterText]]) {
            const original = Response.prototype[method];
            if (typeof original !== 'function') continue;
            Response.prototype[method] = function () {
                const result = Reflect.apply(original, this, arguments);
                const kind = enabled && responseKind(this.url);
                if (!kind) return result;
                return result.then(method === 'text' ? text => filter(text, kind) :
                    kind === 'shorts' ? shapeShorts : shape);
            };
        }
    }

    if (typeof XMLHttpRequest === 'function') {
        const proto = XMLHttpRequest.prototype;
        for (const property of ['response', 'responseText']) {
            const desc = Object.getOwnPropertyDescriptor(proto, property);
            if (!desc?.configurable || typeof desc.get !== 'function') continue;
            Object.defineProperty(proto, property, {...desc, get() {
                const value = Reflect.apply(desc.get, this, []);
                const kind = enabled && this.readyState === 4 && responseKind(this.responseURL);
                if (!kind) return value;
                if (typeof value === 'string') return filterText(value, kind);
                return property === 'response' && this.responseType === 'json' ?
                    (kind === 'shorts' ? shapeShorts(value) : shape(value)) : value;
            }});
        }
    }

    let style;
    function syncPage(on) {
        enabled = on;
        if (!enabled) { style?.remove(); style = undefined; return; }
        if (style || !document.head) return;
        style = document.createElement('style');
        // Only dedicated ad containers, never the video, player overlay or controls.
        style.textContent = 'ytd-display-ad-renderer,ytd-promoted-sparkles-web-renderer,' +
            'ytd-ad-slot-renderer,ytd-in-feed-ad-layout-renderer,#player-ads{display:none!important}';
        document.head.append(style);
    }
    Object.defineProperty(window, key, {value: syncPage});
    if (document.readyState === 'loading')
        document.addEventListener('DOMContentLoaded', () => syncPage(enabled), {once:true});
    else
        syncPage(true);
})();
)ARSONYT"
