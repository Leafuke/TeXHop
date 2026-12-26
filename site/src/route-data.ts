import { defineRouteMiddleware } from '@astrojs/starlight/route-data';

export const onRequest = defineRouteMiddleware(({ locals }) => {
  const route = locals.starlightRoute;
  if (route.entry.id !== '404') return;
  // GitHub Pages serves one shared 404.html at the URL the visitor requested.
  route.head = route.head.filter(
    (item) => !(item.tag === 'link' && (item.attrs?.rel === 'canonical' || item.attrs?.rel === 'alternate')),
  );
  route.head.push({ tag: 'meta', attrs: { name: 'robots', content: 'noindex' } });
});
