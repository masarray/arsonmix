// SPDX-License-Identifier: AGPL-3.0-only
import { readFileSync } from 'node:fs';
import { test } from 'node:test';
import { runInNewContext } from 'node:vm';
import assert from 'node:assert/strict';

const text = readFileSync(new URL('./document_filter_style.inc', import.meta.url), 'utf8');
const source = /^R"JS\(([\s\S]*)\)JS"\s*$/.exec(text)[1];
function fixture() {
  const location = { href: 'https://fixture.example/watch' };
  const pageSheet = {};
  const document = { adoptedStyleSheets: [pageSheet] };
  class CSSStyleSheet {
    cssRules = [];
    insertRule(rule) {
      if (rule.startsWith('!')) throw new SyntaxError();
      this.cssRules.push(rule);
    }
  }
  const factory = runInNewContext(source, { document, location, CSSStyleSheet });
  return { location, pageSheet, document, apply: factory() };
}
test('inserts bounded plain CSS and removes only its own sheet on Off', () => {
  const { location, document, pageSheet, apply } = fixture();
  apply(location.href, ['.ad', '!.invalid', '.another', 'x{color:red}', 'x/*', 'x\\']);
  assert.deepEqual(document.adoptedStyleSheets[1].cssRules,
    ['.ad{display:none!important}', '.another{display:none!important}']);
  apply(location.href, []);
  assert.equal(document.adoptedStyleSheets.length, 1);
  assert.equal(document.adoptedStyleSheets[0], pageSheet);
});
test('stale URL is ignored and a refresh replaces rather than accumulates', () => {
  const { location, document, apply } = fixture();
  apply('https://fixture.example/old', ['.ad']);
  assert.equal(document.adoptedStyleSheets.length, 1);
  apply(location.href, ['.before']);
  apply(location.href, ['.after']);
  assert.equal(document.adoptedStyleSheets.length, 2);
  assert.deepEqual(document.adoptedStyleSheets[1].cssRules, ['.after{display:none!important}']);
});
