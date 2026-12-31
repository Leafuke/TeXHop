import assert from 'node:assert/strict';
import { existsSync, readFileSync, readdirSync } from 'node:fs';
import { load } from 'cheerio';
import { base, screenshots } from './content.mjs';

const site = 'https://leafuke.github.io';
const release = JSON.parse(readFileSync('src/generated/release.json', 'utf8'));
const dist = (path) => readFileSync('dist/' + path, 'utf8');
const pages = new Map();
const references = [];
const sitemap = dist('sitemap-0.xml');
const counts = { 'zh-cn': 0, en: 0 };

for (const path of readdirSync('dist', { recursive: true })) {
  if (!path.endsWith('.html')) continue;
  const url = new URL(base + path.replaceAll('\\', '/').replace(/index\.html$/, ''), site);
  const $ = load(dist(path));
  const ids = new Set(
    $('[id]')
      .map((_, elem) => elem.attribs.id)
      .get(),
  );
  pages.set(url.pathname, ids);
  assert.equal($('h1').length, 1, 'Expected one h1: ' + path);
  assert.equal($('[id]').length, ids.size, 'Duplicate id: ' + path);
  assert.equal($('.katex-error').length, 0, 'Invalid formula: ' + path);
  $('[href], [src]').each((_, element) => {
    const href = element.attribs.href ?? element.attribs.src;
    const target = new URL(href, url);
    if (target.origin === site) references.push({ url, target });
  });
  if (path === '404.html') continue;
  const local = url.pathname.slice(base.length);
  const en = local.startsWith('en/');
  const lang = en ? 'en' : 'zh-cn';
  counts[lang]++;
  assert.equal($('html').attr('lang').toLowerCase(), lang, path);
  assert.equal($('a.language').attr('href'), base + (en ? local.slice(3) : 'en/' + local), path);
  assert.equal($('link[rel="canonical"]').attr('href'), url.href, path);
  assert.ok($('meta[name="description"]').attr('content'), 'Missing description: ' + path);
  assert.ok(sitemap.includes('<loc>' + url.href + '</loc>'), 'Not in sitemap: ' + path);
  if (local === '' || local === 'en/') {
    assert.equal($('.pitch a[href="' + release.exe.url + '"]').length, 1, 'Missing direct EXE: ' + path);
    assert.equal($('.pitch a[href="' + url.pathname + 'download/#winget"]').length, 1, 'Missing WinGet link: ' + path);
    const expected = screenshots(release.tag, en).map((name) => base + 'screens/' + name + '.png');
    const gallery = $('.gallery');
    assert.deepEqual(gallery.find('[role=tabpanel] img').map((_, el) => $(el).attr('src')).get(), expected);
    assert.equal(gallery.find('[role=tab][aria-selected=true]').length, 1);
    assert.equal(gallery.find('[role=tabpanel]:not([hidden])').length, 1);
  }
  if (/^(en\/)?download\/$/.test(local)) {
    for (const file of [release.exe, release.zip, release.checksums]) {
      assert.equal($('a[href="' + file.url + '"]').length, 1, 'Wrong asset: ' + file.name);
    }
    for (const action of ['install', 'upgrade']) {
      const group = $('[data-command="' + action + '"]');
      const command = 'winget ' + action + ' --id Leafuke.TeXHop --exact --source winget';
      assert.equal(group.find('pre').text(), command, path);
      assert.equal(group.find('button').attr('data-source'), command, path);
    }
  }
  $('[data-example]').each((_, el) => {
    const code = $(el).find('pre').text();
    assert.ok(code.includes('\\(') || code.includes('\\['), 'Missing delimiters: ' + path);
    assert.equal($(el).find('.copy-example').attr('data-source'), code);
  });
}

for (const { url, target } of references) {
  const dest = decodeURIComponent(target.pathname);
  const context = url.pathname + ' → ' + target.href;
  assert.ok(dest.startsWith(base), 'Outside the project base: ' + context);
  if (pages.has(dest)) {
    if (target.hash)
      assert.ok(pages.get(dest).has(decodeURIComponent(target.hash.slice(1))), 'Broken fragment: ' + context);
  } else {
    assert.ok(
      !dest.endsWith('/') && existsSync('dist/' + dest.slice(base.length)),
      'Missing file: ' + context,
    );
  }
}
assert.ok(pages.has(base + '404.html') && pages.has(base) && pages.has(base + 'docs/start/'));
assert.equal(counts.en, counts['zh-cn']);
const { languages } = JSON.parse(dist('pagefind/pagefind-entry.json'));
for (const [lang, count] of Object.entries(counts)) {
  assert.equal(languages[lang]?.page_count, count, 'Pagefind coverage: ' + lang);
}
console.log(
  `Verified ${pages.size} pages, ${references.length} local references, search and ${release.tag} download links.`,
);
