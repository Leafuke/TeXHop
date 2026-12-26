import { defineConfig } from 'astro/config';
import starlight from '@astrojs/starlight';
import { base } from './scripts/content.mjs';

const group = (label, en, ids) => ({
  label,
  translations: { en },
  items: ids.map((id) => 'docs/' + id),
});

export default defineConfig({
  site: 'https://leafuke.github.io',
  base,
  trailingSlash: 'always',
  integrations: [
    starlight({
      title: { 'zh-CN': '随式贴 TeXHop', en: 'TeXHop' },
      favicon: '/pi.svg',
      defaultLocale: 'root',
      locales: {
        root: { label: '简体中文', lang: 'zh-CN' },
        en: { label: 'English', lang: 'en' },
      },
      credits: false,
      routeMiddleware: './src/route-data.ts',
      components: {
        Header: './src/components/Header.astro',
        PageTitle: './src/components/PageTitle.astro',
        MarkdownContent: './src/components/Content.astro',
        MobileMenuFooter: './src/components/MobileLinks.astro',
      },
      customCss: ['./src/styles/global.css'],
      sidebar: [
        group('开始使用', 'Get started', ['start', 'modes', 'compatibility']),
        group('复制来源', 'Copy from', ['ai', 'sources']),
        group('粘贴到办公软件', 'Paste into', ['word', 'slides', 'writer']),
        group('个性化', 'Preferences', ['settings', 'appearance']),
        group('帮助与支持', 'Help', ['troubleshooting', 'diagnostics', 'updates']),
        'changelog',
        'privacy',
      ],
    }),
  ],
});
