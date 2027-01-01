// Run the standalone checker on every candidate Windows build, before the
// first release using the native website check exists. No tag or network needed.
const assert = require('node:assert/strict');
const { readFileSync, writeFileSync, mkdirSync, mkdtempSync } = require('node:fs');
const { join, resolve } = require('node:path');
const { spawnSync } = require('node:child_process');
const version = readFileSync('CMakeLists.txt','utf8').match(/project\(TeXHop VERSION (\d+\.\d+\.\d+)/)[1];
const commit = 'a'.repeat(40);
mkdirSync('out/verify',{ recursive:true });
const dir = mkdtempSync('out/verify/examples-');
const executable = resolve(process.argv[2]);
const header = 'texhop-examples-v1 ' + commit + ' v' + version + ' 2\n';
const row = (lang, text) => lang + ' fraction 1 0 ' + Buffer.from(text).toString('hex') + '\n';
const zh = row('zh','示例 $a$');
const en = row('en','Sample $a$');
for (const [name, body, sha, status] of [
  ['valid', zh + en, commit, 0],
  ['truncated', zh, commit, 2],
  ['different-commit', zh + en, 'b'.repeat(40), 2],
  ['bad-source', zh + row('en','No equations'), commit, 1],
  ['wrong-display', zh + row('en','\\[a\\]'), commit, 1],
]) {
  const path = join(dir, name + '.txt');
  writeFileSync(path, header + body);
  const result = spawnSync(executable, [path,sha], { encoding:'utf8', windowsHide:true, timeout:10000 });
  if (result.error) throw result.error;
  assert.equal(result.status,status,name + ': ' + result.stderr);
}
console.log('Checked native example manifest, incomplete inputs, commit, source and display counts.');
