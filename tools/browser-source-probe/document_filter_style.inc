R"JS((() => {
  let sheet, observer, timer, owner, query, cursor, current;
  let waiting = false, rules = [], generic = false, roots = [], singles = [];
  const seen = new Set(), classes = new Set(), ids = new Set(), inserted = new Set(), marked = new Set();
  const marker = 'data-armix-cosmetic-' + Math.random().toString(36).slice(2);
  const validSelector = s => typeof s === 'string' && s.length > 0 && s.length <= 1024 && !/[{}\\\u0000-\u001f\u007f]|\/\*/.test(s);
  const tokenOK = s => typeof s === 'string' && s.length > 0 && s.length <= 128 && !/[\s\u0000-\u001f\u007f]/.test(s);
  const appendRule = selector => {
    if (!validSelector(selector) || inserted.has(selector) || inserted.size >= 2048) return;
    try {
      if (!sheet) sheet = new CSSStyleSheet();
      sheet.insertRule(selector + '{display:none!important}', sheet.cssRules.length);
      inserted.add(selector);
      if (!document.adoptedStyleSheets.includes(sheet)) document.adoptedStyleSheets = [...document.adoptedStyleSheets, sheet];
    } catch (_) {}
  };
  const clearMark = node => { if (marked.delete(node) && node.hasAttribute(marker)) node.removeAttribute(marker); };
  const stop = () => {
    if (observer) observer.disconnect();
    if (timer !== undefined) clearTimeout(timer);
    observer = timer = query = cursor = current = owner = undefined;
    waiting = generic = false; rules = []; roots = []; singles = [];
    for (const node of marked) clearMark(node);
    if (sheet) document.adoptedStyleSheets = document.adoptedStyleSheets.filter(x => x !== sheet);
    sheet = undefined; inserted.clear(); seen.clear(); classes.clear(); ids.clear();
  };
  // Only reversible default-hide JSON, one selector plus bounded literal rules.
  const compile = json => {
    try {
      const p = JSON.parse(json);
      if (!p || p.action != null || !Array.isArray(p.selector) || p.selector.length < 2 || p.selector.length > 4) return null;
      const [base, ...rest] = p.selector;
      if (base?.type !== 'css-selector' || !validSelector(base.arg) || base.arg.length > 256 || /:has\(/i.test(base.arg)) return null;
      const tests = [];
      for (const op of rest) {
        if (op?.type === 'has-text' && typeof op.arg === 'string' && op.arg.length > 0 && op.arg.length <= 128 && !/^["'/]/.test(op.arg)) tests.push(text => text.includes(op.arg));
        else if (op?.type === 'min-text-length' && /^\d{1,4}$/.test(op.arg) && Number(op.arg) <= 2048) tests.push(text => text.trim().length >= Number(op.arg));
        else return null;
      }
      return { base: base.arg, tests };
    } catch (_) { return null; }
  };
  const enqueue = (node, subtree) => {
    if (!node || node.nodeType !== 1) return;
    const q = subtree ? roots : singles;
    if (q.length < 64 && !q.includes(node)) q.push(node);
  };
  const ancestors = node => {
    for (let n = node?.nodeType === 1 ? node : node?.parentElement, i = 0; n && i < 4; ++i, n = n.parentElement) enqueue(n, false);
  };
  const inspectText = node => {
    const walker = document.createTreeWalker(node, 0xffffffff);
    let count = 0, length = 0, item;
    while ((item = walker.nextNode())) {
      if (++count > 64) return null;
      if (item.nodeType === 3 && (length += item.length) > 2048) return null;
    }
    const text = node.innerText;
    return typeof text === 'string' && text.length <= 2048 ? text : null;
  };
  const processNode = (node, budget) => {
    if (!node.isConnected) { clearMark(node); return true; }
    if (generic) {
      const add = (set, key, token) => {
        if (seen.size >= 4096 || set.size >= 256 || !tokenOK(token) || seen.has(key + token)) return;
        seen.add(key + token); set.add(token);
      };
      for (let n = 0; node.classList && n < Math.min(node.classList.length, 16); ++n) add(classes, '.', node.classList[n]);
      add(ids, '#', node.id);
    }
    const candidates = [];
    if (rules.length && node instanceof HTMLElement && !/^(HTML|BODY|VIDEO|AUDIO|SOURCE|TRACK)$/i.test(node.tagName)) {
      for (const rule of rules) { try { if (node.matches(rule.base)) candidates.push(rule); } catch (_) {} }
    }
    if (!candidates.length) { clearMark(node); return true; }
    if (budget.left === 0) return false;
    --budget.left;
    const value = inspectText(node);
    const match = value !== null && !node.querySelector('video,audio') && candidates.some(rule => rule.tests.every(predicate => predicate(value)));
    if (match && marked.size < 512) {
      if (!marked.has(node)) { marked.add(node); node.setAttribute(marker, '1'); }
    } else if (!match) clearMark(node);
    return true;
  };
  const schedule = () => { if (timer === undefined) timer = setTimeout(pump, 250); };
  const pump = () => {
    timer = undefined;
    if (location.href !== owner) { stop(); return; }
    for (const node of marked) if (!node.isConnected) clearMark(node);
    const budget = { left: 8 };
    for (let count = 0; count < 64; ++count) {
      if (!current) {
        if (singles.length) current = singles.shift();
        else {
          if (cursor) { current = cursor.nextNode(); if (!current) cursor = undefined; }
          if (!current && roots.length) { current = roots.shift(); cursor = document.createTreeWalker(current, 1); }
        }
      }
      if (!current || !processNode(current, budget)) break;
      current = undefined;
    }
    if (generic && query && !waiting && (classes.size || ids.size)) {
      const cls = Array.from(classes).slice(0, 32), names = Array.from(ids).slice(0, 32);
      if (query(cls, names)) {
        waiting = true; for (const item of cls) classes.delete(item); for (const item of names) ids.delete(item);
      } else { generic = false; classes.clear(); ids.clear(); }
    }
    if (current || cursor || singles.length || roots.length || (!waiting && (classes.size || ids.size))) schedule();
  };
  return (expected, selectors, config = null, genericQuery = null, append = false) => {
    if (location.href !== expected) return;
    if (append) {
      if (owner !== expected || !waiting) return;
      waiting = false; for (const selector of selectors) appendRule(selector);
      if (classes.size || ids.size || roots.length || singles.length || cursor || current) schedule();
      return;
    }
    stop(); owner = expected;
    for (const selector of selectors) appendRule(selector);
    if (!config) return;
    generic = config.generic === true && typeof genericQuery === 'function';
    query = generic ? genericQuery : undefined;
    rules = Array.isArray(config.procedural) ? config.procedural.slice(0, 32).map(compile).filter(Boolean) : [];
    if (!generic && !rules.length) return;
    if (rules.length) appendRule('[' + marker + '="1"]');
    observer = new MutationObserver(changes => {
      if (location.href !== owner) { stop(); return; }
      let added = 0;
      for (let i = 0; i < Math.min(changes.length, 64); ++i) {
        const change = changes[i];
        if (change.type === 'attributes') enqueue(change.target, false);
        if (rules.length) ancestors(change.target);
        if (change.type === 'childList') for (let j = 0; j < change.addedNodes.length && added < 64; ++j, ++added) enqueue(change.addedNodes[j], true);
      }
      if (roots.length || singles.length || marked.size) schedule();
    });
    observer.observe(document, {subtree:true,childList:true,attributes:true,attributeFilter:['class','id'],characterData:!!rules.length});
    enqueue(document.documentElement, true); if (roots.length) schedule();
  };
}))JS"
