"use strict";
const assert = require("node:assert/strict");
const {spawnSync} = require("node:child_process");
const {resolve} = require("node:path");

const executable = process.env.TEXHOP_CONTRACT || resolve(__dirname,"../../out/build/Release/texhop_contract.exe");

// Match tests/integration/contract.cpp. UTF-16LE keeps isolated surrogates
// intact until the native codec sees them. HTML selection endpoints are bytes.
function request(id, {text, options = {}, fault = 0}) {
  const {enableSingleDollar=true, wps=false, maxInputBytes=1<<20, maxFormulas=500,
         maxFormulaBytes=30000, maxOutputBytes=8<<20, html, begin=0, end=html?.length} = options;
  const source = Buffer.from(text,"utf16le");
  const page = Buffer.from(html ?? "");
  const offset = i => html === undefined ? 0 : Buffer.byteLength(html.slice(0,i));
  const fields = [1,id,Number(enableSingleDollar) | (wps ? 2 : 0) | (html===undefined ? 0 : 4),
                  maxInputBytes,maxFormulas,maxFormulaBytes,maxOutputBytes,offset(begin),offset(end),
                  source.length,page.length,fault];
  const header = Buffer.alloc(4*fields.length);
  fields.forEach((v,i) => header.writeUInt32LE(v,4*i));
  return Buffer.concat([header,source,page]);
}

function run(input) {
  const result = spawnSync(executable, [], {input,windowsHide:true,timeout:30000,maxBuffer:32<<20});
  if (result.error) throw result.error;
  assert.equal(result.stderr.length,0);
  return result;
}

function batch(items) {
  const result = run(Buffer.concat(items.map((item,i) => request(i+1,item))));
  assert.equal(result.status,0);
  const rows = result.stdout.toString().trimEnd().split("\n").map(line => JSON.parse(line));
  assert.equal(rows.length,items.length);
  rows.forEach((r,i) => assert.equal(r.id,i+1));
  return rows;
}

module.exports = {request,run,batch};
