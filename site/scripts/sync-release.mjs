import { execFileSync } from 'node:child_process';
import { mkdirSync, readFileSync, writeFileSync } from 'node:fs';
import { dirname, join } from 'node:path';
import { collectPages, releaseInfo } from './content.mjs';

const cache = '.release/latest.json';
const git = (...args) => execFileSync('git', ['-C', '..', ...args]);
const save = (path, content) => {
  mkdirSync(dirname(path), { recursive: true });
  writeFileSync(path, content);
};

async function latest() {
  // No silent fallback to a checked-out development branch or a stale download.
  if (process.argv.includes('--cached') && !process.env.CI) return JSON.parse(readFileSync(cache, 'utf8'));
  const headers = { Accept: 'application/vnd.github+json' };
  if (process.env.GITHUB_TOKEN) headers.Authorization = 'Bearer ' + process.env.GITHUB_TOKEN;
  async function get(path) {
    const url = 'https://api.github.com/repos/Leafuke/TeXHop/' + path;
    const res = await fetch(url, { headers, signal: AbortSignal.timeout(20000) });
    if (!res.ok) throw new Error(url + ' returned ' + res.status);
    return res.json();
  }
  const release = releaseInfo(await get('releases/latest'));
  return { ...release, commit: (await get('commits/' + release.tag)).sha };
}

const release = await latest();
if (
  !/^[\da-f]{40}$/.test(release.commit) ||
  git('rev-parse', '--verify', 'refs/tags/' + release.tag + '^{commit}')
    .toString()
    .trim() !== release.commit
)
  throw new Error('Missing or mismatched release tag. Check git fetch --tags before retrying.');
const blob = (path) => git('show', release.commit + ':' + path);
const read = (path) => blob(path).toString('utf8').replaceAll('\r\n', '\n');
const pages = new Map(['zh', 'en'].flatMap((lang) => [...collectPages({ read, tag: release.tag, lang })]));
const images = [
  'word.png',
  'word.en.png',
  'guide.png',
  'guide-en.png',
  'center.png',
  'center-en.png',
].map((name) => [name, blob('docs/images/' + name)]);
const docs = 'src/content/docs';
for (const [file, text] of pages) save(join(docs, file), text);
for (const [name, bytes] of images) save('public/screens/' + name, bytes);
// Only label a build unsigned if its own installation guide says so.
const unsigned = read('docs/user/README.md').includes('本版未签名');
const manifest = JSON.stringify({ ...release, unsigned }, null, 2) + '\n';
save(cache, manifest);
save('src/generated/release.json', manifest);
console.log('TeXHop ' + release.tag + ' @ ' + release.commit.slice(0, 9) + ' · ' + pages.size + ' pages');
