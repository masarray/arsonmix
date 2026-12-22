// Copyright (c) 2026 The Brave Authors. All rights reserved.
// Mozilla Public License 2.0, https://mozilla.org/MPL/2.0/
// Adapted from brave-core/components/cosmetic_filters/common/scriptlet_constants.cc;
// debug and de-AMP disabled for this qualification fixture.
R"JS(
const scriptletGlobals = (() => {
  const forwardedMapMethods = ["has", "get", "set"];
  const handler = {
    get(target, prop) {
      if (forwardedMapMethods.includes(prop)) return Map.prototype[prop].bind(target);
      return target.get(prop);
    },
    set(target, prop, value) {
      if (!forwardedMapMethods.includes(prop)) target.set(prop, value);
    }
  };
  return new Proxy(new Map(), handler);
})();
let deAmpEnabled = false;
)JS"
