// SPDX-License-Identifier: AGPL-3.0-only
// First-party page compatibility: omit only ad descriptors, not media or transport.
// Technique reference: Brave's default filter catalog includes uAssets; compare
// uAssets filters/quick-fixes.txt at 4d6a3276a74cf860acd7b741ae864d9ec0c69f43.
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
    // Current-document diagnostics, not telemetry. Counts only, with no URLs,
    // video identifiers, player data, cookies, or background polling.
    let recognized = 0, descriptors = 0, observedAddress = location.href;
    function accountForAddress() {
        if (location.href === observedAddress) return;
        observedAddress = location.href;
        recognized = descriptors = 0;
    }
    const has = Object.prototype.hasOwnProperty;
    const isObject = v => v !== null && typeof v === 'object' && !Array.isArray(v);
    function clean(player, scoped) {
        if (!isObject(player) || player.playabilityStatus?.status !== 'OK' ||
            !isObject(player.videoDetails) || typeof player.videoDetails.videoId !== 'string' ||
            !player.videoDetails.videoId.length) return false;
        // Some Watch envelopes omit stream formats. Only the already scoped
        // first-party response hook can admit that shape. Global parsing and
        // the initial page object still require positive media evidence.
        if (!isObject(player.streamingData) &&
            (!scoped || Reflect.apply(has, player, ['streamingData']))) return false;
        accountForAddress();
        if (recognized < 65535) ++recognized;
        // Keep the real video, manifest, audio and playback authorization unchanged.
        let changed = false;
        for (const k of keys) {
            if (!Reflect.apply(has, player, [k]) || !Reflect.deleteProperty(player, k)) continue;
            if (descriptors < 65535) ++descriptors;
            changed = true;
        }
        return changed;
    }
    function prune(value, scoped) {
        if (!enabled) return false;
        let changed = false;
        try {
            changed = clean(value, scoped);
            if (isObject(value)) {
                changed = clean(value.playerResponse, scoped) || changed;
                // YouTube prefetches a watch response while resolving a
                // link or Mix entry. Match the documented envelope, not
                // arbitrary nested keys, and leave navigation data intact.
                changed = clean(value.endpoint?.watchEndpoint?.unserializedPrefetchData?.playerResponse, scoped) || changed;
            }
            if (Array.isArray(value) && value.length <= 32)
                for (const item of value) if (isObject(item))
                    changed = clean(item.playerResponse, scoped) || changed;
        } catch (_) { /* Original player response remains usable. */ }
        return changed;
    }
    function shape(value) { prune(value, false); return value; }
    function shapeScoped(value) { prune(value, true); return value; }

    // If the browser finishes arming after the initial object was published,
    // inspect an own data property's value without running page getters.
    // Never redefine a site-owned property or restart an already loaded player.
    const initialName = 'ytInitialPlayerResponse';
    function filterPublishedInitial() {
        if (!enabled) return;
        const descriptor = Object.getOwnPropertyDescriptor(window, initialName);
        if (descriptor && Reflect.apply(has, descriptor, ['value'])) shape(descriptor.value);
    }
    // Initial watch pages may assign a JavaScript object without JSON.parse.
    if (!Reflect.apply(has, window, [initialName])) {
        let initial;
        Object.defineProperty(window, initialName, {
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

    function playerEndpoint(address) {
        try {
            const url = new URL(address);
            return url.origin === 'https://www.youtube.com' &&
                (/^\/youtubei\/v1\/(?:player|get_watch|resolve_url)\/?$/.test(url.pathname) ||
                 url.pathname === '/get_watch' || url.pathname === '/resolve_url' ||
                 (url.pathname === '/playlist' && !!url.searchParams.get('list')) ||
                 (url.pathname === '/watch' && !!url.searchParams.get('v')));
        } catch (_) { return false; }
    }
    const stringify = JSON.stringify;
    function filterText(text) {
        // Bounded, fail open and keep the original text byte-for-byte on no match.
        if (!enabled || typeof text !== 'string' || text.length > 1048576 ||
            !keys.some(k => text.includes('"' + k + '"'))) return text;
        try {
            const value = Reflect.apply(origParse, JSON, [text]);
            if (prune(value, true)) return Reflect.apply(stringify, JSON, [value]);
        } catch (_) { /* Non-JSON body or unsupported payload. */ }
        return text;
    }

    if (typeof Response === 'function') {
        for (const [method, filter] of [['json', shapeScoped], ['text', filterText]]) {
            const original = Response.prototype[method];
            if (typeof original !== 'function') continue;
            Response.prototype[method] = function () {
                const result = Reflect.apply(original, this, arguments);
                return enabled && playerEndpoint(this.url) ? result.then(filter) : result;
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
                if (!enabled || this.readyState !== 4 || !playerEndpoint(this.responseURL)) return value;
                if (typeof value === 'string') return filterText(value);
                return property === 'response' && this.responseType === 'json' ? shapeScoped(value) : value;
            }});
        }
    }

    let style;
    function syncPage(on) {
        if (enabled !== on) recognized = descriptors = 0;
        enabled = on;
        if (!enabled) { style?.remove(); style = undefined; return; }
        filterPublishedInitial();
        if (style || !document.head) return;
        style = document.createElement('style');
        // Only dedicated ad containers, never the video, player overlay or controls.
        style.textContent = 'ytd-display-ad-renderer,ytd-promoted-sparkles-web-renderer,' +
            'ytd-ad-slot-renderer,ytd-in-feed-ad-layout-renderer,#player-ads{display:none!important}';
        document.head.append(style);
    }
    Object.defineProperty(syncPage, 'receipt', {
        value: () => {
            accountForAddress();
            return {enabled, recognized, descriptors};
        }
    });
    Object.defineProperty(window, key, {value: syncPage});
    filterPublishedInitial();
    if (document.readyState === 'loading')
        document.addEventListener('DOMContentLoaded', () => syncPage(enabled), {once:true});
    else
        syncPage(true);
})();
)ARSONYT"
