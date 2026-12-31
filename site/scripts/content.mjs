export const repository = 'https://github.com/Leafuke/TeXHop';
export const base = '/TeXHop/';

// Downloads and instructions must describe the same stable tag, even while
// the main branch already has screenshots of the next Windows build.
export function hasSkipNextCopy(tag) {
  const [major, minor] = tag.slice(1).split('.').map(Number);
  return major > 0 || (major === 0 && minor >= 12);
}

export function screenshots(tag, en) {
  const suffix = en ? '-en' : '';
  const files = ['guide' + suffix, en ? 'word.en' : 'word', 'center' + suffix, 'appearance' + suffix + '-dark'];
  if (hasSkipNextCopy(tag)) files.push('confirm' + suffix);
  return files;
}

// Stable, language-independent routes. One English chapter covers two Chinese chapters.
const topics = [
  [
    'start',
    '快速上手',
    'Quick start',
    ['快速上手', '从对话复制到笔记'],
    ['Quick start', 'Try your first conversion'],
  ],
  ['modes', '转换模式与托盘', 'Conversion modes', ['托盘操作'], ['Tray menu']],
  [
    'ai',
    '从 AI 对话和网页复制',
    'AI chats and web pages',
    ['从 AI 对话复制'],
    ['Copying from AI conversations'],
  ],
  [
    'sources',
    '浏览器、Office 与聊天软件',
    'Browsers, Office and chats',
    ['从 Firefox、Office 或聊天输入框复制'],
    ['Copying from Firefox, Office, or chat input boxes'],
  ],
  ['word', 'Word 与 OneNote', 'Word and OneNote', ['智能保真与转换结果'], ['Reading the result']],
  [
    'slides',
    'PowerPoint 与 WPS 演示',
    'PowerPoint and WPS Presentation',
    ['粘贴到 PowerPoint 或 WPS 演示'],
    ['Paste into PowerPoint or WPS Presentation'],
  ],
  ['writer', 'WPS 文字', 'WPS Writer', ['粘贴到 WPS 文字'], ['Paste into WPS Writer']],
  ['settings', '设置与快捷键', 'Settings and shortcuts', ['个性化'], ['Settings']],
  [
    'appearance',
    '外观与提示',
    'Appearance and notifications',
    ['外观与提示'],
    ['Appearance and notifications'],
  ],
  [
    'troubleshooting',
    '排查粘贴问题',
    'Troubleshooting',
    ['粘贴后仍看到源码怎么办', '使用边界与隐私'],
    ['Troubleshooting and privacy'],
  ],
  [
    'diagnostics',
    '诊断与问题反馈',
    'Diagnostics and feedback',
    ['怎样反馈转换问题'],
    ['Reporting a problem'],
  ],
  ['updates', '升级和卸载', 'Updates and removal', ['升级和卸载'], ['Updates and removal']],
];

export function releaseInfo(data) {
  const { tag_name: tag, published_at: published, assets } = data;
  if (data.draft || data.prerelease || !published || !/^v\d+\.\d+\.\d+$/.test(tag))
    throw new Error('Expected a published, stable TeXHop release.');
  function asset(name) {
    const file = assets.find((a) => a.name === name);
    const url = repository + '/releases/download/' + tag + '/' + name;
    if (!file?.size || file.browser_download_url !== url || file.state !== 'uploaded')
      throw new Error('Missing or incomplete release asset: ' + name);
    return { name, url, size: file.size };
  }
  return {
    tag,
    published,
    url: repository + '/releases/tag/' + tag,
    exe: asset('TeXHop.exe'),
    zip: asset('TeXHop-' + tag + '-windows-x64.zip'),
    checksums: asset('SHA256SUMS.txt'),
  };
}

function sections(md) {
  const parts = new Map();
  let title = '',
    fenced = false;
  for (const line of md.split('\n')) {
    if (line.startsWith('```')) fenced = !fenced;
    if (!fenced && line.startsWith('## ')) {
      title = line.slice(3).trim();
      if (parts.has(title)) throw new Error('Duplicate chapter: ' + title);
      parts.set(title, []);
    } else if (title) parts.get(title).push(line);
  }
  return new Map([...parts].map(([key, lines]) => [key, lines.join('\n').trim()]));
}

export function collectPages({ read, tag, lang }) {
  const en = lang === 'en';
  const root = base + (en ? 'en/' : '');
  const file = (name) => read(name + (en ? '.en.md' : '.md'));
  const pages = new Map();
  const guide = sections(file('docs/user/README'));
  const intro = sections(file('README'));
  function page(slug, title, content) {
    const body = content
      .trim()
      .replaceAll(
        '](THIRD_PARTY_NOTICES.md)',
        '](' + repository + '/blob/' + tag + '/docs/user/THIRD_PARTY_NOTICES.md)',
      )
      .replace(
        /\]\(https:\/\/github\.com\/Leafuke\/TeXHop\/blob\/main\/PRIVACY(?:\.en)?\.md\)/g,
        '](' + root + 'privacy/)',
      )
      .replaceAll(repository + '/blob/main/', repository + '/blob/' + tag + '/');
    if (!body) throw new Error('Empty page: ' + slug);
    const desc = en
      ? title + ' · TeXHop for Windows. Paste editable equations into Word, OneNote, PowerPoint and WPS.'
      : title + ' · 随式贴 Windows 版。将正文和公式一起粘贴到 Word、OneNote、PowerPoint 或 WPS。';
    const meta = ['---', 'title: ' + JSON.stringify(title), 'description: ' + JSON.stringify(desc)];
    if (!/^## /m.test(body)) meta.push('tableOfContents: false');
    meta.push('---', '');
    pages.set((en ? 'en/' : '') + slug + '.md', meta.join('\n') + body + '\n');
  }

  for (const [key, zh, english, zhNames, enNames] of topics) {
    const names = en ? enNames : zhNames;
    const parts = names.map((name) => {
      const body = guide.get(name);
      if (!body) throw new Error('Update the topic mapping for ' + tag + ': ' + name);
      guide.delete(name);
      const heading = key === 'start' && name === names[0] ? (en ? 'Try once' : '首次试用') : name;
      return names.length > 1 ? '## ' + heading + '\n\n' + body : body;
    });
    if (key === 'word') {
      parts[0] = parts[0].replace(
        /^\*\*(?:在 OneNote 中对齐等号。|Aligning equals signs in OneNote\.)\*\* /m,
        en ? '## Aligning equals signs in OneNote\n\n' : '## 在 OneNote 中对齐等号\n\n',
      );
      parts.unshift(
        en
          ? 'Paste into the body of a Word document or a OneNote page with `Ctrl+V`. Click a fraction and edit its denominator. For multiple lines, try the [aligned example](' +
              root +
              'examples/#aligned).'
          : '在 Word 文档或 OneNote 笔记的正文中按 `Ctrl+V`。点进分母修改一个字母，确认公式可以编辑。多行推导可以试试[等号对齐示例](' +
              root +
              'examples/#aligned)。',
      );
    }
    if (key === 'diagnostics')
      parts.push('[' + (en ? 'Report an issue' : '反馈问题') + '](' + repository + '/issues/new/choose)');
    if (key === 'updates' && !parts.some((part) => /winget/i.test(part))) {
      const update = root + 'download/#upgrade';
      parts.unshift(en
        ? `**Installed with WinGet?** Exit TeXHop from the tray menu, then use the [WinGet upgrade command](${update}). To uninstall, first disable sign-in startup, exit TeXHop and run \`winget uninstall --id Leafuke.TeXHop --exact --source winget\`. The file replacement and deletion steps below apply to manual downloads.`
        : `**通过 WinGet 安装的用户**请先从托盘退出随式贴，再运行 [WinGet 升级命令](${update})。卸载前先取消登录启动，退出随式贴，再运行 \`winget uninstall --id Leafuke.TeXHop --exact --source winget\`。下方替换和删除文件的步骤仅适用于手动下载的版本。`);
    }
    page('docs/' + key, en ? english : zh, parts.join('\n\n'));
  }
  if (guide.size) throw new Error('Unmapped guide chapters: ' + [...guide.keys()].join(', '));

  const names = en
    ? ['Verified copy sources', 'Verified paste targets']
    : ['经过验证的复制来源', '经过验证的粘贴目标'];
  const tables = names.map((name) => {
    const body = intro.get(name);
    if (!body?.includes('|')) throw new Error('Missing compatibility section: ' + name);
    return (
      '## ' +
      name +
      '\n\n' +
      body.replace(
        /\]\(docs\/user\/README(?:\.en)?\.md#([^)]+)\)/g,
        (_, anchor) => '](' + root + 'docs/' + (anchor.includes('powerpoint') ? 'slides' : 'writer') + '/)',
      )
    );
  });
  page('docs/compatibility', en ? 'Compatibility' : '兼容性', tables.join('\n\n'));
  const notes = file('docs/user/CHANGELOG');
  const start = notes.indexOf('## ' + tag.slice(1) + ' ');
  if (start < 0) throw new Error('Missing changelog for ' + tag);
  page('changelog', en ? 'Release notes' : '更新日志', notes.slice(start));
  const privacy = file('PRIVACY').replace(/^# .+\n/, '');
  if (!privacy.includes(tag)) throw new Error('Privacy statement does not match ' + tag);
  // Keep the exact scope accessible in the tagged original, without a repeated release label.
  const original = repository + '/blob/' + tag + (en ? '/PRIVACY.en.md' : '/PRIVACY.md');
  const scope = en ? 'Applies to TeXHop for Windows' : '适用于 Windows 桌面版 TeXHop';
  const webText = privacy.replace(
    en ? 'Applies to TeXHop ' + tag + ' for Windows' : '适用于 Windows 桌面版 TeXHop ' + tag,
    scope + ' · [' + (en ? 'Original statement' : '查看声明原文') + '](' + original + ')',
  );
  page('privacy', en ? 'Privacy statement' : '隐私声明', webText);
  return pages;
}
