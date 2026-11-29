/* Enhance approved screenshot links; native dialog keeps focus and Escape semantics. */
(() => {
  "use strict";
  const dialog = document.getElementById("showcase-viewer");
  if (!dialog || typeof dialog.showModal !== "function") return;
  const image = document.getElementById("showcase-image");
  const caption = document.getElementById("showcase-caption");
  const title = document.getElementById("showcase-title");
  const count = document.getElementById("showcase-count");
  const original = document.getElementById("showcase-original");
  const previous = dialog.querySelector('[data-viewer-step="-1"]');
  const next = dialog.querySelector('[data-viewer-step="1"]');
  const links = [...document.querySelectorAll("a[data-showcase]")];
  const idLang = document.documentElement.lang === "id";
  const labels = idLang ? {
    overview: ["Konsol mixer", "Lihat channel, routing, efek, dan fader dalam satu tampilan."],
    routing: ["WIRE routing & gain input", "Ikuti koneksi visual dari sumber hingga tujuan."],
    faders: ["Level & fader", "Periksa fader, bacaan level, dan meter stereo."]
  } : {
    overview: ["Mixing console", "See your channels, routing, effects and faders together."],
    routing: ["WIRE routing & input gain", "Trace the visual connections from source to destination."],
    faders: ["Levels & faders", "Inspect the tactile faders, level readouts and stereo meters."]
  };
  const items = [...new Map(links.map(a => [a.dataset.showcase, a])).values()]
    .filter(a => labels[a.dataset.showcase] && a.origin === location.origin &&
                 a.querySelector("img") && /\/media\/console-(overview|routing|faders)\.jpg$/.test(a.pathname));
  let index = 0, opener = null;
  function render() {
    const a = items[index], label = labels[a.dataset.showcase];
    title.textContent = label[0];
    caption.textContent = label[1];
    count.textContent = (index + 1) + " / " + items.length;
    image.alt = a.querySelector("img").alt;
    image.src = a.href;
    original.href = a.href;
    previous.disabled = index === 0;
    next.disabled = index === items.length - 1;
  }
  function move(delta) {
    const target = index + delta;
    if (target < 0 || target >= items.length) return;
    index = target;
    render();
    if (document.activeElement === previous && previous.disabled) next.focus();
    if (document.activeElement === next && next.disabled) previous.focus();
  }
  links.forEach(a => a.addEventListener("click", event => {
    if (event.defaultPrevented || event.button !== 0 || event.metaKey || event.ctrlKey || event.shiftKey || event.altKey) return;
    const target = items.findIndex(item => item.dataset.showcase === a.dataset.showcase);
    if (target < 0) return;
    opener = a;
    index = target;
    render();
    try { dialog.showModal(); } catch { opener = null; return; }
    event.preventDefault();
  }));
  previous.addEventListener("click", () => move(-1));
  next.addEventListener("click", () => move(1));
  dialog.querySelector(".viewer-close").addEventListener("click", () => dialog.close());
  dialog.addEventListener("keydown", e => {
    if (e.key === "ArrowLeft" || e.key === "ArrowRight") {
      e.preventDefault(); move(e.key === "ArrowLeft" ? -1 : 1);
    }
  });
  dialog.addEventListener("click", e => {
    if (e.target !== dialog) return;
    const rect = dialog.getBoundingClientRect();
    if (e.clientX < rect.left || e.clientX > rect.right || e.clientY < rect.top || e.clientY > rect.bottom) dialog.close();
  });
  dialog.addEventListener("close", () => {
    image.removeAttribute("src");
    if (opener && opener.isConnected) opener.focus({preventScroll:true});
    opener = null;
  });
})();
