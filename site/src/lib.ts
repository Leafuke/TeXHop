export { default as release } from './generated/release.json';
export { repository } from '../scripts/content.mjs';
export const base = import.meta.env.BASE_URL;
export const rootFor = (en: boolean) => base + (en ? 'en/' : '');
export const nav = (en: boolean) => [
  { path: '', label: en ? 'Home' : '首页' },
  { path: 'docs/start/', label: en ? 'Docs' : '使用文档' },
  { path: 'examples/', label: en ? 'Examples' : '公式示例' },
  { path: 'download/', label: en ? 'Download' : '下载' },
  { path: 'changelog/', label: en ? 'Releases' : '更新日志' },
];
export const sample = (en: boolean) =>
  (en
    ? String.raw`The magnetic field at a distance d from a wire carrying current \(I\) is`
    : String.raw`电流为 \(I\)，距导线 d 处的磁场为`) +
  '\n' +
  String.raw`\[ B=\frac{\mu_0 I}{2\pi d} \]`;
