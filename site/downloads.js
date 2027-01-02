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
  const windowsHold = document.body?.dataset.windowsSecurityHold === "true";
  const windowsMinRelease = document.body?.dataset.windowsMinRelease;
  const beta16SetupSha = "1cb305762221574ac5d38d6b351a3e8d64de97988695251b34423393d364dec5";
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
    if (platform === "windows" && data.tag === "v0.5.0-beta.17") return false;
    if (platform === "windows" && data.tag === "v0.5.0-beta.18" && (data.sha256 !== "f616d9eba73d0399a98cad716a883a21af2569e32c6787fe96afa8e28675e62f" || !data.name.endsWith("-Setup.exe"))) return false;
    if (platform === "windows" && data.tag === "v0.5.0-beta.19" && (data.sha256 !== "db43f944e24be6a0285aded4bcb2ea5fe15806eb853f484aaf314c96931770bc" || !data.name.endsWith("-Setup.exe"))) return false;
    if (platform === "windows" && data.tag === "v0.5.0-beta.20" && (data.sha256 !== "9170df7bf2026ad09a697aaa7b73db5cd0eb7d5b1aea46001e76f97de1f937d0" || !data.name.endsWith("-Setup.exe"))) return false;
    if (platform === "windows" && windowsMinRelease) {
      if (!versionParts(windowsMinRelease) || compareTags(data.tag, windowsMinRelease) < 0) return false;
      if (data.tag === "v0.5.0-beta.16" && (data.sha256 !== beta16SetupSha || !data.name.endsWith("-Setup.exe"))) return false;
    }
    return suffixes[platform].some(s => data.name === "ArSonMix-" + data.tag + "-" + s)
      && validUrl(data.url, data.name, data.tag);
  }
  function isPreferred(candidate, current, platform) {
    if (!validAsset(candidate, platform)) return false;
    if (!validAsset(current, platform)) return true;
    const order = compareTags(candidate.tag, current.tag);
    if (order !== 0) return order > 0;
    const rank = item => suffixes[platform].findIndex(s => item.name.endsWith("-" + s));
    if (rank(candidate) >= 0 && rank(candidate) < rank(current)) return true;
    // Refresh date metadata for the identical verified asset, never replace its bytes.
    return candidate.name === current.name && candidate.sha256 === current.sha256 &&
      candidate.size === current.size && validReleaseTime(candidate.publishedAt) &&
      (!validReleaseTime(current.publishedAt) || candidate.publishedAt > current.publishedAt);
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
  const countNode = stats?.querySelector("[data-download-count]");
  const formatter = new Intl.NumberFormat(idLang ? "id-ID" : "en-US");
  const canRoll = countNode && typeof countNode.animate === "function"
    && typeof IntersectionObserver === "function" && typeof matchMedia === "function";
  let desiredCount = "", shownCount = "", watched = false, played = false, rolling = false;
  let meterVisibility;
  function element(tag, className, content) {
    const node = document.createElement(tag);
    node.className = className;
    if (content !== undefined) node.textContent = content;
    return node;
  }
  function paintDrums(text, animate, parked = false) {
    const reading = element("span", "download-meter-reading", text);
    const drums = element("span", "download-reels");
    drums.setAttribute("aria-hidden", "true");
    const rolls = [];
    const digitCount = (text.match(/[0-9]/g) || []).length;
    let rank = 0;
    for (const char of text) {
      if (!/[0-9]/.test(char)) {
        drums.append(element("span", "download-reel-separator", char));
        continue;
      }
      const reel = element("span", "download-reel");
      const strip = element("span", "download-reel-strip");
      const place = digitCount - ++rank - 1;
      if (animate) {
        // The units drum rolls fastest; higher places turn fewer times.
        // Limit both the DOM and animation to a small, fixed number of faces.
        const steps = Number(char) + (place === 0 ? 20 : place <= 2 ? 10 : 0);
        for (let step = 0; step <= steps; ++step)
          strip.append(element("span", "download-reel-face", String(step % 10)));
        if (steps) rolls.push({strip, steps, char, duration: 570 + Math.min(240, Math.round(720 / (place + 3)))});
      } else {
        strip.append(element("span", "download-reel-face", parked ? "0" : char));
      }
      reel.append(strip);
      drums.append(reel);
    }
    countNode.replaceChildren(reading, drums);
    shownCount = text;
    if (!rolls.length) return;
    rolling = true;
    const motions = rolls.map(({strip, steps, duration}) => strip.animate(
      [{transform:"translateY(0)"}, {transform:"translateY(-" + steps + "em)"}],
      {duration, easing:"cubic-bezier(.22,.65,.23,1)", fill:"forwards"}));
    Promise.allSettled(motions.map(motion => motion.finished)).then(() => {
      rolling = false;
      // The last visible face is replaced by the same face, never a reset to 0.
      // Coalesce any late catalog updates while the drums are moving.
      paintDrums(desiredCount, false);
    });
  }
  function showDownloadCount(count) {
    if (!countNode || !Number.isSafeInteger(count) || count <= 0) return;
    const text = formatter.format(count);
    if (text === desiredCount) return;
    desiredCount = text;
    if (!canRoll) {
      if (countNode.textContent !== text) countNode.textContent = text;
      stats.hidden = false;
      return;
    }
    if (played) {
      if (!rolling && shownCount !== text) paintDrums(text, false);
      return;
    }
    if (matchMedia("(prefers-reduced-motion: reduce)").matches) {
      played = true;
      meterVisibility?.disconnect();
      paintDrums(text, false);
      stats.hidden = false;
      return;
    }
    // Park every drum at zero before revealing/observing it. A catalog update
    // before entry changes only the target, never flashes the final face.
    paintDrums(text, false, true);
    stats.hidden = false;
    if (watched) return;
    watched = true;
    meterVisibility = new IntersectionObserver(entries => {
      if (!entries.some(entry => entry.isIntersecting)) return;
      meterVisibility.disconnect();
      played = true;
      paintDrums(desiredCount, !matchMedia("(prefers-reduced-motion: reduce)").matches);
    }, {threshold: 0.35});
    meterVisibility.observe(stats);
  }
  function validReleaseTime(value) {
    return typeof value === "string" && /^\d{4}-\d{2}-\d{2}T\d{2}:\d{2}:\d{2}(?:\.\d{3})?Z$/.test(value)
      && Number.isFinite(Date.parse(value))
      && new Date(value).toISOString().replace(".000Z", "Z") === value.replace(".000Z", "Z");
  }
  function platformReleaseTime(release, binary, platform) {
    const published = release.published_at;
    const names = new Set([binary.name, provenance[platform]]);
    if (platform !== "windows") {
      names.add(platform === "linux" ? "SHA256SUMS-Linux.txt" : "SHA256SUMS-macOS.txt");
      names.add("RELEASE_TRUST-" + platform + ".json");
    }
    let latest = published;
    for (const asset of release.assets) {
      if (!asset || !names.has(asset.name) || !signedAsset(asset, asset.name, release.tag_name)) continue;
      const {created_at:created, updated_at:updated} = asset;
      if (validReleaseTime(created) && created > published) {
        const time = validReleaseTime(updated) && updated >= created ? updated : created;
        if (time > latest) latest = time;
      }
    }
    return latest;
  }
  function updateReleaseDate(card, item) {
    const date = card.querySelector("[data-release-date]");
    if (!date) return;
    const published = item?.publishedAt;
    if (!validReleaseTime(published)) {
      date.hidden = true;
      date.removeAttribute("datetime");
      date.textContent = "";
      return;
    }
    const instant = new Date(Date.parse(published) + (idLang ? 7 * 3600000 : 0));
    const months = tr("Jan Feb Mar Apr May Jun Jul Aug Sep Oct Nov Dec", "Jan Feb Mar Apr Mei Jun Jul Agu Sep Okt Nov Des").split(" ");
    const pad = n => String(n).padStart(2, "0");
    const copy = tr("Released", "Rilis") + " " + instant.getUTCDate() + " " + months[instant.getUTCMonth()] +
      " " + instant.getUTCFullYear() + " · " + pad(instant.getUTCHours()) + ":" + pad(instant.getUTCMinutes()) + tr(" UTC", " WIB");
    if (date.textContent !== copy) date.textContent = copy;
    date.setAttribute("datetime", published);
    date.hidden = false;
  }
  function liveCatalog(releases) {
    if (!Array.isArray(releases)) throw Error("Invalid GitHub Releases response");
    const selected = emptyCatalog();
    for (const release of releases) {
      if (!release || release.draft || !versionParts(release.tag_name)
          || !/^[a-f0-9]{40}$/.test(release.target_commitish)
          || !Array.isArray(release.assets) || !validReleaseTime(release.published_at)) continue;
      const tag = release.tag_name, assets = release.assets;
      const nativeOnly = tag === "v0.5.0-beta.17";
      const synced = tag === "v0.5.0-beta.18" || tag === "v0.5.0-beta.19" || tag === "v0.5.0-beta.20";
      const syncSource = tag === "v0.5.0-beta.20" ? "e097954190fc27fc5e437200efc12c635c8e9d0a" : tag === "v0.5.0-beta.19" ? "f84d8953051905c51b3686507a317512fe02f84f" : "e69d917573330e4532c0375e8d79beec0e539538";
      const syncSetup = tag === "v0.5.0-beta.20" ? "sha256:9170df7bf2026ad09a697aaa7b73db5cd0eb7d5b1aea46001e76f97de1f937d0" : tag === "v0.5.0-beta.19" ? "sha256:db43f944e24be6a0285aded4bcb2ea5fe15806eb853f484aaf314c96931770bc" : "sha256:f616d9eba73d0399a98cad716a883a21af2569e32c6787fe96afa8e28675e62f";
      if (synced) {
        const setup = assets.filter(a => signedAsset(a, "ArSonMix-" + tag + "-Windows-x64-Setup.exe", tag, 2097152));
        const custody = ["CORRESPONDING_SOURCE.json", "NATIVE_INSTALLER_MIGRATION.json", "RELEASE_CUSTODY.json", "INSTALLER_PROVENANCE.json"];
        if (release.target_commitish !== syncSource || !release.prerelease || setup.length !== 1 || setup[0].digest !== syncSetup || custody.some(name => assets.filter(a => signedAsset(a, name, tag)).length !== 1)) continue;
      }
      if (nativeOnly && (release.target_commitish !== "4105366b03eb4f3070d473c81cc837e4d79c35d4" || !release.prerelease)) continue;
      if (!nativeOnly && assets.filter(a => signedAsset(a, "SHA256SUMS.txt", tag)).length !== 1) continue;
      for (const platform of keys) {
        if (nativeOnly && platform === "windows") continue;
        if (nativeOnly || (synced && platform !== "windows")) {
          const sums = platform === "linux" ? "SHA256SUMS-Linux.txt" : "SHA256SUMS-macOS.txt";
          if ([sums, "RELEASE_TRUST-" + platform + ".json"].some(name => assets.filter(a => signedAsset(a, name, tag)).length !== 1)) continue;
        }
        if (assets.filter(a => signedAsset(a, provenance[platform], tag)).length !== 1) continue;
        for (const suffix of suffixes[platform]) {
          const name = "ArSonMix-" + tag + "-" + suffix;
          const matches = assets.filter(a => signedAsset(a, name, tag, 2097152));
          if (matches.length !== 1) continue;
          const candidate = { tag, name, url: matches[0].browser_download_url,
            sha256: matches[0].digest.slice(7), size: matches[0].size,
            prerelease: Boolean(release.prerelease), publishedAt: platformReleaseTime(release, matches[0], platform) };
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
    updateReleaseDate(card, null);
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
    updateReleaseDate(card, item);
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
    const nativePortPreview = ["v0.5.0-beta.14", "v0.5.0-beta.16", "v0.5.0-beta.17", "v0.5.0-beta.18", "v0.5.0-beta.19", "v0.5.0-beta.20"].includes(item.tag) && card.dataset.platform !== "windows";
    const stageLabel = nativePortPreview ? (card.dataset.platform === "linux"
      ? tr(" · Native preview · Ubuntu 24.04 · Extract and open", " · Versi uji · Ubuntu 24.04 · Ekstrak lalu buka")
      : tr(" · Native preview · macOS 13.3+ target · Not notarized", " · Versi uji · Target macOS 13.3+ · Belum dinotarisi Apple")) : {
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
      if (key === "windows" && windowsHold) {
        unavailable(card, tr("Security review in progress. Older Windows downloads are not offered during this review.",
          "Pemeriksaan keamanan sedang berlangsung. Unduhan Windows versi lama tidak ditawarkan selama pemeriksaan ini."));
        card.querySelector("[data-release-state]").textContent = tr("SECURITY HOLD", "DITAHAN SEMENTARA");
        card.querySelector("[data-link-label]").textContent = tr("Download paused", "Unduhan ditahan");
      } else if (validAsset(item, key)) { available(card, item); ++count; }
      else unavailable(card);
    }
    const availablePlatforms = keys.filter(k => !(windowsHold && k === "windows") && validAsset(selected[k], k));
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
  const seededCount = countNode?.textContent.trim().replace(/[,.]/g, "");
  if (seededCount && /^[0-9]+$/.test(seededCount)) showDownloadCount(Number(seededCount));
  load();
})();
