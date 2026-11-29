"use strict";
(() => {
  const box = document.querySelector(".search");
  if (!box) return;
  const input = document.getElementById("query"), list = document.getElementById("search-results"),
        status = document.getElementById("search-status"), id = document.documentElement.lang === "id";
  const norm = v => v.normalize("NFKD").toLowerCase().replace(/\p{M}/gu,"").replace(/[^\p{L}\p{N}]+/gu," ").trim();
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
        .filter(r => id ? r.path.startsWith("id/") : !r.path.startsWith("id/"))
        .map(r => ({...r, titleText:norm(r.title), summaryText:norm(r.summary), full:norm(r.path+" "+r.title+" "+r.summary+" "+r.text)}));
    }).catch(e => { pending = undefined; throw e; });
    return pending;
  };
  const disclosure = box.closest("details"), limit = 12;
  input.disabled = false;
  if(location.hash === "#academy-search" && disclosure) disclosure.open = true;
  document.querySelectorAll('a[href="#academy-search"]').forEach(a => a.addEventListener("click", e => {
    if(e.button || e.ctrlKey || e.metaKey || e.altKey || e.shiftKey) return;
    e.preventDefault(); if(disclosure) disclosure.open=true; input.focus(); box.scrollIntoView({block:"nearest"});
  }));
  input.addEventListener("keydown",e=>{
    if(e.key === "Enter" && !list.hidden && list.firstElementChild) {e.preventDefault(); list.querySelector("a").focus();}
    if(e.key === "Escape" && disclosure) { disclosure.open=false; disclosure.querySelector("summary").focus(); }
  });
  input.addEventListener("input", async () => {
    const current = ++revision, words = norm(input.value.trim()).split(/\s+/).filter(Boolean).slice(0,12);
    list.replaceChildren(); list.hidden = true;
    if (!words.length) { status.textContent = ""; return; }
    status.textContent = id ? "Mencari…" : "Searching…";
    try {
      const rows = await load();
      if (current !== revision) return;
      const score = r => (r.titleText === words.join(" ") ? 30 : 0) + words.reduce((n,w)=>n+5*Number(r.titleText.includes(w))+2*Number(r.summaryText.includes(w)),0);
      const hits = rows.filter(r => words.every(w => r.full.includes(w))).sort((a,b)=>score(b)-score(a));
      for (const r of hits.slice(0,limit)) {
        const li = document.createElement("li"), a = document.createElement("a"), p = document.createElement("p");
        li.className = "topic"; a.href = box.dataset.root + r.path; a.textContent = r.title;
        p.textContent = r.summary; li.append(a,p); list.append(li);
      }
      list.hidden = !hits.length;
      status.textContent = hits.length ? (id ? Math.min(limit,hits.length)+" dari "+hits.length+" hasil" : Math.min(limit,hits.length)+" of "+hits.length+" results") + (hits.length>limit ? (id?" · Persempit kata kunci.":" · Refine your query."):"") :
        (id ? "Tidak ada hasil. Coba kata lain atau jelajahi materi di bawah." : "No results. Try another term or browse the lessons below.");
    } catch {
      if (current === revision) status.textContent = id ? "Pencarian tidak tersedia. Jelajahi materi di bawah." : "Search is unavailable. Browse the lessons below.";
    }
  });
})();
(() => {
  const openPath = () => {
    if (/^#path-[a-z-]+$/.test(location.hash)) {
      const el = document.getElementById(location.hash.slice(1));
      if(el instanceof HTMLDetailsElement && el.classList.contains("path-item")) el.open=true;
    }
  };
  openPath(); addEventListener("hashchange",openPath);
})();

// Progressive screenshot inspection: real file link is the non-JS fallback.
(() => {
  if (typeof HTMLDialogElement === "undefined" || !HTMLDialogElement.prototype.showModal) return;
  const links = document.querySelectorAll(".screen-zoom");
  if (!links.length) return;
  const id = document.documentElement.lang === "id";
  const dialog = document.createElement("dialog"); dialog.className = "academy-viewer";
  dialog.setAttribute("aria-labelledby","academy-viewer-title");
  const header = document.createElement("header"), title = document.createElement("h2"); title.id="academy-viewer-title";
  const close = document.createElement("button"); close.type="button"; close.textContent="×"; close.setAttribute("aria-label",id?"Tutup screenshot":"Close screenshot");
  const img = document.createElement("img"); img.className="viewer-image";
  const original = document.createElement("a"); original.textContent=id?"Buka gambar asli":"Open original image";
  header.append(title,close); dialog.append(header,img,original); document.body.append(dialog);
  let opener;
  links.forEach(link => link.addEventListener("click", e => {
    if (e.button || e.ctrlKey || e.metaKey || e.altKey || e.shiftKey) return;
    e.preventDefault(); opener=link; title.textContent=link.dataset.title; img.alt=link.querySelector("img").alt;
    img.src=link.href; original.href=link.href; dialog.showModal(); close.focus();
  }));
  close.addEventListener("click",()=>dialog.close());
  dialog.addEventListener("click",e=>{if(e.target===dialog)dialog.close()});
  dialog.addEventListener("close",()=>{img.removeAttribute("src"); opener?.focus()});
})();
