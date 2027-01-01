// Use only the release verified by sync-release.mjs. Old tags still have the
// standalone JS converter. Releases with a native converter require Windows.
import assert from 'node:assert/strict';
import { execFileSync } from 'node:child_process';
import { appendFileSync, mkdirSync, readFileSync, writeFileSync } from 'node:fs';
import { createContext, runInContext } from 'node:vm';
import { exampleEngine, exampleFile, extractExamples } from './examples.mjs';

const { commit, tag } = JSON.parse(readFileSync('src/generated/release.json', 'utf8'));
assert.match(commit, /^[a-f0-9]{40}$/);
assert.match(tag, /^v\d+\.\d+\.\d+$/);
const git = (...args) => execFileSync('git', ['-C', '..', ...args], { encoding: 'utf8', maxBuffer: 4 << 20 });
assert.equal(git('rev-parse', '--verify', 'refs/tags/' + tag + '^{commit}').trim(), commit);
const source = (file) => git('show', commit + ':' + file);
const engine = exampleEngine(tag, source('CMakeLists.txt'));
const examples = extractExamples((lang) =>
  readFileSync('dist/' + (lang === 'en' ? 'en/' : '') + 'examples/index.html', 'utf8'),
);

if (engine === 'legacy') {
  const ctx = createContext({ console: undefined });
  for (const file of [
    'third_party/js/katex.min.js',
    'third_party/js/markdown-it.umd.min.js',
    'third_party/js/cdn.umd.js',
    'third_party/js/parse5.min.js',
    'scripts/math-rules.js',
    'scripts/office-math.js',
    'scripts/rich-input.js',
    'scripts/convert.js',
  ]) runInContext(source(file), ctx, { filename: file });
  for (const { id, input, inlines, displays } of examples) {
    const result = ctx.convert(input, {
      enableSingleDollar: true,
      maxFormulas: 500,
      maxFormulaBytes: 30000,
      maxOutputBytes: 8 << 20,
    });
    assert.equal(result.code, undefined, id);
    assert.equal(result.inlineCount, inlines, id);
    assert.equal(result.displayCount, displays, id);
    assert.equal(result.literal ?? 0, 0, id);
    assert.equal(result.html.match(/<math /g)?.length, inlines + displays, id);
  }
  console.log('Verified ' + examples.length + ' examples with the legacy converter at ' + tag);
} else {
  assert.ok(source('tests/integration/examples.cpp').length > 0);
  mkdirSync('.release', { recursive: true });
  writeFileSync('.release/examples-v1.txt', exampleFile({ tag, commit }, examples));
  console.log('Extracted ' + examples.length + ' examples. Native verification pending at ' + commit);
}
if (process.env.GITHUB_OUTPUT)
  appendFileSync(process.env.GITHUB_OUTPUT, 'engine=' + engine + '\ncommit=' + commit + '\ntag=' + tag + '\n');
