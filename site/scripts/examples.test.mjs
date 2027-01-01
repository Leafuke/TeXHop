import test from 'node:test';
import assert from 'node:assert/strict';
import { exampleEngine, exampleFile, extractExamples } from './examples.mjs';

const page = '<section data-example><h2 id="text">Title</h2>' +
  '<button class="copy-example" data-source="🧲 &amp; \\[x\\]"></button><pre>🧲 &amp; \\[x\\]</pre>' +
  '<div class="math"><span class="katex-display"><span class="katex"></span></span></div></section>';

test('legacy and native checks are selected from the verified release', () => {
  const old = 'project(TeXHop VERSION 0.12.1 LANGUAGES C CXX RC)';
  const next = old.replace('0.12.1', '0.13.0');
  assert.equal(exampleEngine('v0.12.1', old), 'legacy');
  assert.equal(exampleEngine('v0.13.0', next + '\nset(TEXHOP_EXAMPLE_SCHEMA 1)\n'), 'native');
  assert.throws(() => exampleEngine('v0.13.0', next), /Missing native/);
  assert.throws(() => exampleEngine('v0.13.0', next + '\nset(TEXHOP_EXAMPLE_SCHEMA 2)'), /Unsupported/);
  assert.throws(() => exampleEngine('v0.12.1', next));
});

test('the extracted file preserves the actual copy text, languages, mode and commit', () => {
  const samples = extractExamples(() => page);
  assert.deepEqual(samples.map((s) => s.lang), ['zh', 'en']);
  const commit = 'a'.repeat(40);
  const [header, zh, en] = exampleFile({ tag: 'v0.13.0', commit }, samples).split('\n');
  assert.equal(header, 'texhop-examples-v1 ' + commit + ' v0.13.0 2');
  assert.match(zh, /^zh text 0 1 /);
  assert.equal(zh.slice(2), en.slice(2));
  assert.equal(Buffer.from(zh.split(' ').at(-1), 'hex').toString('utf8'), '🧲 & \\[x\\]');
  assert.throws(() => exampleFile({ tag: 'main', commit }, samples));
  assert.throws(() => exampleFile({ tag: 'v0.13.0', commit: 'HEAD' }, samples));
});

test('missing, inconsistent or duplicate example evidence blocks the release check', () => {
  for (const broken of [
    '', page + page, page.replace('id="text"', 'id="other"'),
    page.replace('data-source', 'data-other'), page.replace('<pre>', '<pre>wrong'),
    page.replace('class="katex"', 'class="plain"'),
  ]) assert.throws(() => extractExamples((lang) => lang === 'en' ? broken : page));
});
