/* Only verified official ArSonMix release assets; prefer the Windows installer ZIP. */
(() => {
  "use strict";
  const idLang = document.documentElement?.lang === "id";
  const tr = (en, id) => idLang ? id : en;
  const cards = [...document.querySelectorAll("[data-platform]")];
  const summary = document.getElementById("release-summary");
  const stats = document.getElementById("download-stat");
  // All top-level Download links are normal #download anchors.
  // Only the three OS-specific cards may point to verified release files.
  if (!summary || cards.length !== 3) return;
  const keys = ["windows", "linux", "macos"];
  const labels = { windows: "Windows", linux: "Linux", macos: "macOS" };
  const suffixes = {
    windows: ["Windows-x64-Setup.zip", "Windows-x64-Setup.exe"],
    linux: ["Linux-x86_64.AppImage", "Linux-x86_64.tar.gz"],
    macos: ["macOS-universal.dmg", "macOS-arm64.dmg", "macOS-x64.dmg"]
  };
  const provenance = { windows: "INSTALLER_PROVENANCE.json",
    linux: "LINUX_PROVENANCE.json", macos: "MACOS_PROVENANCE.json" };
  const unsafe = /unqualified|debug|symbols?|sources?|manifest|test-fixture/i;
  const latestApi = "https://api.github.com/repos/masarray/arsonmix/releases?per_page=40";
  const tagPattern = /^v(\d+)\.(\d+)\.(\d+)(?:-(alpha|beta|rc)\.(\d+))?$/;

  function versionParts(tag) {
    const found = typeof tag === "string" && tagPattern.exec(tag);
    if (!found) return null;
    const stage = { alpha: 0, beta: 1, rc: 2 };
    return [Number(found[1]), Number(found[2]), Number(found[3]),
      found[4] ? stage[found[4]] : 3, found[5] ? Number(found[5]) : 0];
  }
  function compareTags(a, b) {
    const left = versionParts(a), right = versionParts(b);
    if (!left || !right) return 0;
    for (let i = 0; i < left.length; i++) {
      if (left[i] !== right[i]) return left[i] > right[i] ? 1 : -1;
    }
    return 0;
  }
  function validUrl(value, name, tag) {
    try {
      const url = new URL(value);
      return url.protocol === "https:" && url.hostname === "github.com"
        && url.pathname === "/masarray/arsonmix/releases/download/"
          + encodeURIComponent(tag) + "/" + encodeURIComponent(name)
        && !url.search && !url.hash && !url.username && !url.password;
    } catch { return false; }
  }
  function validAsset(data, platform) {
    if (!data || typeof data !== "object" || !versionParts(data.tag)
        || !/^[a-f0-9]{64}$/.test(data.sha256)
        || !Number.isSafeInteger(data.size) || data.size < 2097152
        || typeof data.name !== "string" || unsafe.test(data.name.toLowerCase())) return false;
    return suffixes[platform].some(s => data.name === "ArSonMix-" + data.tag + "-" + s)
      && validUrl(data.url, data.name, data.tag);
  }
  function isPreferred(candidate, current, platform) {
    if (!validAsset(candidate, platform)) return false;
    if (!validAsset(current, platform)) return true;
    const order = compareTags(candidate.tag, current.tag);
    if (order !== 0) return order > 0;
    const rank = item => suffixes[platform].findIndex(s => item.name.endsWith("-" + s));
    return rank(candidate) >= 0 && rank(candidate) < rank(current);
  }
  function emptyCatalog() { return { windows: null, linux: null, macos: null }; }
  // The published HTML may already contain build-time verified direct links.
  // Keep those links usable when JavaScript, the catalog request, or the public
  // GitHub API is temporarily unavailable; never trust unvalidated DOM data.
  function seededCatalog() {
    const selected = emptyCatalog();
    for (const card of cards) {
      const key = card.dataset.platform;
      if (!keys.includes(key)) continue;
      const value = card.dataset;
      const item = {
        tag: value.releaseTag, name: value.releaseName,
        size: Number(value.releaseSize), sha256: value.releaseSha256,
        url: card.querySelector("[data-release-link]").href,
        prerelease: value.releasePrerelease === "true",
        publishedAt: value.releasePublishedAt
      };
      if (validAsset(item, key)) selected[key] = item;
    }
    return selected;
  }
  function signedAsset(asset, name, tag, minSize = 1) {
    return asset && asset.name === name && asset.state === "uploaded"
      && Number.isSafeInteger(asset.size) && asset.size >= minSize
      && typeof asset.digest === "string" && /^sha256:[a-f0-9]{64}$/.test(asset.digest)
      && validUrl(asset.browser_download_url, name, tag);
  }
  const downloadSuffixes = [...Object.values(suffixes).flat(), "Windows-x64-Portable.zip"];
  function appDownloads(releases) {
    // A full API page may be truncated; keep the complete published snapshot.
    if (releases.length >= 40) return null;
    const counted = new Map();
    for (const release of releases) {
      if (release?.draft !== false || !versionParts(release.tag_name)
          || !Array.isArray(release.assets)) continue;
      const tag = release.tag_name;
      const names = new Set(downloadSuffixes.map(suffix => "ArSonMix-" + tag + "-" + suffix));
      for (const asset of release.assets) {
        if (!names.has(asset?.name) || !signedAsset(asset, asset.name, tag, 2097152)
            || !Number.isSafeInteger(asset.download_count) || asset.download_count < 0) continue;
        counted.set(asset.name, Math.max(counted.get(asset.name) ?? 0, asset.download_count));
      }
    }
    return [...counted.values()].reduce((sum, count) => sum + count, 0);
  }
  function showDownloadCount(count) {
    if (!stats || !Number.isSafeInteger(count) || count <= 0) return;
    const value = stats.querySelector("[data-download-count]");
    if (!value) return;
    value.textContent = new Intl.NumberFormat(idLang ? "id-ID" : "en-US").format(count);
    stats.hidden = false;
  }
  function liveCatalog(releases) {
    if (!Array.isArray(releases)) throw Error("Invalid GitHub Releases response");
    const selected = emptyCatalog();
    for (const release of releases) {
      if (!release || release.draft || !versionParts(release.tag_name)
          || !/^[a-f0-9]{40}$/.test(release.target_commitish)
          || !Array.isArray(release.assets)) continue;
      const tag = release.tag_name, assets = release.assets;
      if (assets.filter(a => signedAsset(a, "SHA256SUMS.txt", tag)).length !== 1) continue;
      for (const platform of keys) {
        if (assets.filter(a => signedAsset(a, provenance[platform], tag)).length !== 1) continue;
        for (const suffix of suffixes[platform]) {
          const name = "ArSonMix-" + tag + "-" + suffix;
          const matches = assets.filter(a => signedAsset(a, name, tag, 2097152));
          if (matches.length !== 1) continue;
          const candidate = { tag, name, url: matches[0].browser_download_url,
            sha256: matches[0].digest.slice(7), size: matches[0].size,
            prerelease: Boolean(release.prerelease), publishedAt: release.published_at };
          if (isPreferred(candidate, selected[platform], platform))
            selected[platform] = candidate;
          break;
        }
      }
    }
    return selected;
  }
  // Use the selected, verified release's publish time, not the page build time.
  const NEW_RELEASE_WINDOW_MS = 14 * 24 * 60 * 60 * 1000;
  function updateNewBadge(card, item) {
    const badge = card.querySelector("[data-release-new]");
    if (!badge) return;
    const age = Date.now() - Date.parse(item?.publishedAt);
    const recent = age >= 0 && age < NEW_RELEASE_WINDOW_MS;
    badge.hidden = !recent;
    badge.textContent = recent ? tr("NEW VERSION", "VERSI BARU") : "";
  }
  function unavailable(card, message) {
    updateNewBadge(card, null);
    card.classList.remove("is-available");
    const link = card.querySelector("[data-release-link]");
    link.removeAttribute("href");
    link.removeAttribute("target");
    link.setAttribute("aria-disabled", "true");
    link.setAttribute("tabindex", "-1");
    card.querySelector("[data-release-state]").textContent = tr("COMING SOON", "SEGERA HADIR");
    card.querySelector("[data-link-label]").textContent = tr("Not available yet", "Belum tersedia");
    card.querySelector("[data-release-note]").textContent =
      message || tr("No verified native package has been published yet.", "Belum ada paket native terverifikasi yang diterbitkan.");
  }
  function available(card, item) {
    const link = card.querySelector("[data-release-link]");
    const zipped = card.dataset.platform === "windows" && item.name.endsWith("-Setup.zip");
    card.classList.add("is-available");
    updateNewBadge(card, item);
    card.querySelector("[data-release-state]").textContent =
      item.prerelease ? tr("FREE DOWNLOAD", "UNDUH GRATIS") : tr("AVAILABLE", "TERSEDIA");
    card.querySelector("[data-link-label]").textContent =
      zipped ? tr("Download installer ZIP", "Unduh installer ZIP") : (card.dataset.platform === "windows"
        ? tr("Download Windows installer", "Unduh installer Windows") : tr("Download for ", "Unduh untuk ") + labels[card.dataset.platform]);
    link.href = item.url;
    link.removeAttribute("target");
    link.removeAttribute("aria-disabled");
    link.removeAttribute("tabindex");
    link.setAttribute("aria-label", tr("Download verified ", "Unduh paket terverifikasi ") + item.name);
    const stage = tagPattern.exec(item.tag)?.[4];
    const stageLabel = {
      alpha: tr(" · Alpha preview", " · Preview alpha"),
      beta: tr(" · Public beta", " · Beta publik"),
      rc: tr(" · Release candidate", " · Kandidat rilis")
    }[stage] || "";
    card.querySelector("[data-release-note]").textContent =
      item.tag + " · " + (item.size / 1048576).toFixed(1) + " MB" +
      (item.prerelease ? stageLabel : "") +
      (zipped ? tr(" · Extract ZIP, run Setup", " · Ekstrak ZIP, jalankan Setup") : "");
  }
  function render(selected, source) {
    let count = 0;
    for (const card of cards) {
      const key = card.dataset.platform, item = selected[key];
      if (validAsset(item, key)) { available(card, item); ++count; }
      else unavailable(card);
    }
    const availablePlatforms = keys.filter(k => validAsset(selected[k], k));
    summary.textContent = count
      ? tr("Ready to download · ", "Siap diunduh · ") + availablePlatforms.map(k =>
          labels[k] + " " + selected[k].tag).join(" · ")
      : tr("Downloads are being prepared. Explore the mixer in your browser.", "Unduhan sedang disiapkan. Jelajahi mixer melalui browser Anda.");
  }
  async function load() {
    let selected = seededCatalog();
    let hasStatic = keys.some(key => validAsset(selected[key], key));
    try {
      const response = await fetch(idLang ? "../release-catalog.json" : "./release-catalog.json", { cache: "no-store" });
      if (!response.ok) throw Error("Static catalog unavailable");
      const data = await response.json();
      if (!data || data.schemaVersion !== 1 || !data.platforms
          || typeof data.platforms !== "object") throw Error("Invalid catalog");
      for (const key of keys)
        if (isPreferred(data.platforms[key], selected[key], key))
          selected[key] = data.platforms[key];
      showDownloadCount(data.appDownloads);
      hasStatic = true;
    } catch { /* Recover from public GitHub Releases if Pages is stale/offline. */ }
    render(selected, "static");
    try {
      // Read-only public release metadata. No user token, no workflow or paid CI.
      // Static same-origin catalog remains usable if GitHub rate limits this API.
      const response = await fetch(latestApi, {
        cache: "no-store", headers: { Accept: "application/vnd.github+json" }
      });
      if (!response.ok) throw Error("Live release query unavailable");
      const releases = await response.json();
      const latest = liveCatalog(releases);
      showDownloadCount(appDownloads(releases));
      for (const key of keys)
        if (isPreferred(latest[key], selected[key], key)) selected[key] = latest[key];
      render(selected, "live");
    } catch {
      if (!hasStatic && !keys.some(k => validAsset(selected[k], k)))
        summary.textContent = tr("Downloads are temporarily unavailable. Please try again.", "Unduhan sementara tidak tersedia. Silakan coba kembali.");
    }
  }
  load();
})();
