R"JS((() => {
  let sheet;
  return (expected, selectors) => {
    if (location.href !== expected) return;
    if (sheet) document.adoptedStyleSheets = document.adoptedStyleSheets.filter(value => value !== sheet);
    sheet = undefined;
    if (!selectors.length) return;
    const next = new CSSStyleSheet();
    for (const selector of selectors) {
      // Don't admit a CSS rule body, comments or CSS escapes. Unsupported selectors
      // are skipped independently; the rule body itself is a fixed constant.
      if (!selector || selector.length > 1024 || /[{}\\\u0000-\u001f\u007f]|\/\*/.test(selector)) continue;
      try { next.insertRule(selector + '{display:none!important}', next.cssRules.length); }
      catch (_) { /* Only this selector failed to parse. */ }
    }
    if (next.cssRules.length) {
      document.adoptedStyleSheets = [...document.adoptedStyleSheets, next];
      sheet = next;
    }
  };
}))JS"
