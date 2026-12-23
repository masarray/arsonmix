/* Official topic-list embeds load only on user intent on allowed public pages. */
(() => {
  "use strict";
  const allowedPage = () => {
    const url = new URL(location.href);
    if (url.protocol !== "https:" || (url.search && !/^\?lang=(en|id)$/.test(url.search))) return false;
    if (url.hostname === "masarray.github.io") return /^\/arsonmix\/(?:id\/)?(?:community\/)?$/.test(url.pathname);
    if (url.hostname === "arsonmix.pages.dev") return /^\/(?:id\/)?(?:community\/)?$/.test(url.pathname);
    return false;
  };
  for (const section of document.querySelectorAll("details[data-community-embed]")) {
    section.addEventListener("toggle", () => {
      if (!section.open || section.dataset.loaded || !allowedPage()) return;
      const panel = section.querySelector(".community-live-panel");
      if (!panel) return;
      const src = new URL(section.dataset.communityEmbed);
      const directLink = panel.querySelector("a[href]");
      if (!directLink || src.origin !== new URL(directLink.href).origin ||
          src.protocol !== "https:" || !/^[a-z0-9-]+\.discourse\.group$/.test(src.hostname) ||
          src.pathname !== "/embed/topics" || !/^\d+(,\d+){0,5}$/.test(src.searchParams.get("topic_ids") || "")) return;
      const frame = document.createElement("iframe");
      frame.title = panel.dataset.communityFrameTitle || "Public forum topics";
      frame.loading = "lazy";
      // Exact public host allowlist includes path; send the path to the forum
      // only on the verified HTTPS routes above (and only a known locale query).
      frame.referrerPolicy = "no-referrer-when-downgrade";
      frame.setAttribute("sandbox", "allow-top-navigation-by-user-activation");
      frame.src = src.href;
      panel.prepend(frame);
      section.dataset.loaded = "true";
    });
  }
})();
