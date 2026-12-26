import test from 'node:test';
import assert from 'node:assert/strict';
import { execFileSync } from 'node:child_process';
import { collectPages, releaseInfo, repository } from './content.mjs';

const tag = 'v0.11.0';
const published = {
  tag_name: tag,
  published_at: '2026-12-25T17:18:37Z',
  assets: ['TeXHop.exe', 'TeXHop-v0.11.0-windows-x64.zip', 'SHA256SUMS.txt'].map((name) => ({
    name,
    state: 'uploaded',
    size: 100,
    browser_download_url: repository + '/releases/download/' + tag + '/' + name,
  })),
};
const read = (path) =>
  execFileSync('git', ['-C', '..', 'show', tag + ':' + path], { encoding: 'utf8' }).replaceAll('\r\n', '\n');

test('all downloads point to one published stable release', () => {
  assert.ok(releaseInfo(published).zip.url.endsWith('/v0.11.0/TeXHop-v0.11.0-windows-x64.zip'));
  for (const mismatch of [
    { draft: true },
    { prerelease: true },
    { tag_name: 'main' },
    { tag_name: 'v0.12.0' },
    { assets: published.assets.slice(1) },
    { assets: published.assets.map((a) => ({ ...a, state: 'new' })) },
  ]) {
    assert.throws(() => releaseInfo({ ...published, ...mismatch }));
  }
});

test('the unequal guide headings map to the same topics without copying worktree changes', () => {
  const zh = collectPages({ read, lang: 'zh', tag });
  const en = collectPages({ read, lang: 'en', tag });
  assert.deepEqual(
    [...zh.keys()].map((file) => 'en/' + file),
    [...en.keys()],
  );
  assert.match(zh.get('docs/troubleshooting.md'), /使用边界与隐私/);
  assert.match(zh.get('docs/troubleshooting.md'), /粘贴后仍看到源码/);
  assert.match(en.get('en/docs/troubleshooting.md'), /Keep Source Formatting/);
  assert.match(zh.get('docs/compatibility.md'), /\/TeXHop\/docs\/writer\//);
  assert.match(en.get('en/docs/compatibility.md'), /\/TeXHop\/en\/docs\/slides\//);
  assert.doesNotMatch([...zh.values(), ...en.values()].join('\n'), /blob\/main\/|单次原始数据捕获/);
});

test('the privacy page links to the tagged original without a release label in the text', () => {
  for (const lang of ['zh', 'en']) {
    const pages = collectPages({ read, lang, tag });
    const prefix = lang === 'en' ? 'en/' : '';
    const source = pages.get(prefix + 'privacy.md');
    assert.ok(source.includes(repository + '/blob/' + tag + '/PRIVACY'));
    assert.ok(!source.replace(/\]\([^)]+\)/g, ']').includes(tag));
    assert.ok(pages.get(prefix + 'changelog.md').includes(tag.slice(1)));
  }
});

test('an unmapped guide section blocks publication', () => {
  const changed = (name) => read(name) + (name === 'docs/user/README.md' ? '\n## 新增章节\n新内容' : '');
  assert.throws(() => collectPages({ read: changed, tag, lang: 'zh' }), /新增章节/);
});
