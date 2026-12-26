// Follow tests/js/convert.test.cjs, but run the converter at the same commit as
// the public download. These checks never launch the Windows app or use a clipboard.
import assert from 'node:assert/strict';
import { execFileSync } from 'node:child_process';
import { readFileSync } from 'node:fs';
import { createContext, runInContext } from 'node:vm';
import { load } from 'cheerio';

const { commit, tag } = JSON.parse(readFileSync('src/generated/release.json', 'utf8'));
const ctx = createContext({ console: undefined });
const files = [
  'third_party/js/katex.min.js',
  'third_party/js/markdown-it.umd.min.js',
  'third_party/js/cdn.umd.js',
  'third_party/js/parse5.min.js',
  'scripts/math-rules.js',
  'scripts/office-math.js',
  'scripts/rich-input.js',
  'scripts/convert.js',
];
for (const file of files) {
  const source = execFileSync('git', ['-C', '..', 'show', commit + ':' + file], {
    encoding: 'utf8',
    maxBuffer: 4 << 20,
  });
  runInContext(source, ctx, { filename: file });
}

let count = 0,
  math = 0;
let ids;
for (const prefix of ['', 'en/']) {
  const $ = load(readFileSync('dist/' + prefix + 'examples/index.html', 'utf8'));
  const headings = $('[data-example] h2')
    .map((_, el) => el.attribs.id)
    .get();
  assert.ok(headings.length > 0);
  if (ids) assert.deepEqual(headings, ids, 'Example anchors must match across languages');
  ids = headings;

  for (const el of $('[data-example]').toArray()) {
    const title = $(el).find('h2').text();
    const input = $(el).find('.copy-example').attr('data-source');
    const expected = $(el).find('.math .katex').length;
    const result = ctx.convert(input, {
      enableSingleDollar: true,
      maxFormulas: 500,
      maxFormulaBytes: 30000,
      maxOutputBytes: 8 << 20,
    });
    assert.ok(expected > 0, title);
    assert.equal(result.code, undefined, title);
    assert.equal(result.inlineCount + result.displayCount, expected, title);
    assert.equal(result.html.match(/<math /g)?.length, expected, title);
    count++;
    math += expected;
  }
}
console.log(`Checked ${count} examples and ${math} equations with the TeXHop ${tag} converter.`);
