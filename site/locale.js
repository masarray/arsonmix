/* Explicit choice wins; no tracking or external geo lookup. */
(() => {
  "use strict";
  const lang = document.documentElement.lang;
  const base = new URL(".", document.currentScript.src);
  const url = new URL(location.href);
  const explicit = url.searchParams.get("lang");
  let preference;
  try {
    if (explicit === "en" || explicit === "id") localStorage.setItem("arsonmix-language", explicit);
    preference = localStorage.getItem("arsonmix-language");
  } catch { /* Private browsing may disable storage. */ }
  if (explicit === "en" || explicit === "id" || lang !== "en" || url.pathname !== base.pathname) return;
  const languages = navigator.languages || [navigator.language || ""];
  const timezone = Intl.DateTimeFormat().resolvedOptions().timeZone;
  const indonesia = languages.some(x => /^id(?:-|$)/i.test(x)) ||
    ["Asia/Jakarta","Asia/Pontianak","Asia/Makassar","Asia/Jayapura"].includes(timezone);
  if (preference === "id" || (preference !== "en" && indonesia)) {
    const target = new URL("id/", base);
    target.search = url.search; target.hash = url.hash;
    location.replace(target.href);
  }
})();
