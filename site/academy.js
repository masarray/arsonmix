"use strict";
(() => {
  const box = document.querySelector(".search");
  if (!box) return;
  const input = document.getElementById("query"), list = document.getElementById("search-results"),
        status = document.getElementById("search-status"), id = document.documentElement.lang === "id";
  const norm = v => v.normalize("NFKD").toLowerCase().replace(/\p{M}/gu,"");
  let pending, revision = 0;
  const load = () => {
    if (!pending) pending = fetch(box.dataset.index, {credentials:"same-origin"}).then(r => {
      if (!r.ok) throw Error("index");
      return r.json();
    }).then(rows => {
      if (!Array.isArray(rows)) throw Error("index");
      return rows.filter(r => typeof r.path === "string" &&
        /^(?:id\/)?(?:learn|guide|workflows|help|effects)\/[a-z0-9-]+\/$/.test(r.path) &&
        [r.title,r.summary,r.text].every(v => typeof v === "string"))
        .map(r => ({...r, titleText:norm(r.title), full:norm(r.title+" "+r.summary+" "+r.text)}));
    }).catch(e => { pending = undefined; throw e; });
    return pending;
  };
  input.disabled = false;
  input.addEventListener("input", async () => {
    const current = ++revision, words = norm(input.value.trim()).split(/\s+/).filter(Boolean).slice(0,12);
    list.replaceChildren(); list.hidden = true;
    if (!words.length) { status.textContent = ""; return; }
    status.textContent = id ? "Mencari…" : "Searching…";
    try {
      const rows = await load();
      if (current !== revision) return;
      const hits = rows.filter(r => words.every(w => r.full.includes(w)))
        .sort((a,b) => words.reduce((n,w)=>n+Number(b.titleText.includes(w))-Number(a.titleText.includes(w)),0));
      for (const r of hits) {
        const li = document.createElement("li"), a = document.createElement("a"), p = document.createElement("p");
        li.className = "topic"; a.href = box.dataset.root + r.path; a.textContent = r.title;
        p.textContent = r.summary; li.append(a,p); list.append(li);
      }
      list.hidden = !hits.length;
      status.textContent = hits.length ? (id ? hits.length+" hasil" : hits.length+" results") :
        (id ? "Tidak ada hasil. Coba kata lain atau jelajahi materi di bawah." : "No results. Try another term or browse the lessons below.");
    } catch {
      if (current === revision) status.textContent = id ? "Pencarian tidak tersedia. Jelajahi materi di bawah." : "Search is unavailable. Browse the lessons below.";
    }
  });
})();
