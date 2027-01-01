import assert from 'node:assert/strict';
import { load } from 'cheerio';

export function exampleEngine(tag, cmake) {
  assert.match(tag, /^v\d+\.\d+\.\d+$/);
  const version = cmake.match(/project\(TeXHop VERSION (\d+\.\d+\.\d+)\b/);
  assert.equal('v' + version?.[1], tag, 'Source version and tag must agree');
  const schema = cmake.match(/^set\(TEXHOP_EXAMPLE_SCHEMA ([^)]+)\)\r?$/m);
  if (schema) {
    assert.equal(schema[1], '1', 'Unsupported native example format');
    return 'native';
  }
  const [major, minor] = tag.slice(1).split('.').map(Number);
  assert.ok(major === 0 && minor < 13, 'Missing native release example capability');
  return 'legacy';
}

// Extract the real copy-button payload and rendered preview. Both languages
// must expose the same anchors, in order, with one non-empty source per item.
export function extractExamples(read) {
  const result = [];
  let ids;
  for (const lang of ['zh', 'en']) {
    const $ = load(read(lang));
    const headings = [];
    for (const el of $('[data-example]').toArray()) {
      const section = $(el);
      assert.equal(section.find('h2').length, 1);
      const id = section.find('h2').attr('id');
      assert.match(id, /^[a-z][a-z0-9-]{0,63}$/);
      headings.push(id);
      assert.equal(section.find('.copy-example').length, 1, id);
      const input = section.find('.copy-example').attr('data-source');
      assert.ok(input?.trim() && !input.includes('\0') && Buffer.byteLength(input) <= 1 << 20, id);
      assert.equal(section.find('pre').length, 1, id);
      assert.equal(section.find('pre').text(), input, id);
      const expected = section.find('.math .katex').length;
      const displays = section.find('.math .katex-display > .katex').length;
      assert.ok(expected > 0 && expected <= 500 && displays <= expected, id);
      result.push({ lang, id, input, inlines: expected - displays, displays });
    }
    assert.ok(headings.length > 0 && headings.length <= 128);
    assert.equal(new Set(headings).size, headings.length, 'Duplicate example id');
    if (ids) assert.deepEqual(headings, ids, 'Example anchors must match across languages');
    ids = headings;
  }
  return result;
}

export function exampleFile({ tag, commit }, examples) {
  assert.match(tag, /^v\d+\.\d+\.\d+$/);
  assert.match(commit, /^[a-f0-9]{40}$/);
  const rows = [['texhop-examples-v1', commit, tag, examples.length].join(' ')];
  for (const { lang, id, inlines, displays, input } of examples)
    rows.push([lang, id, inlines, displays, Buffer.from(input, 'utf8').toString('hex')].join(' '));
  const text = rows.join('\n') + '\n';
  assert.ok(Buffer.byteLength(text) <= 4 << 20);
  return text;
}
