// Based on coi-serviceworker, Copyright (c) 2021 Guido Zuidhof, MIT licence (text in licenses.txt).
// Mug Synth for the web (copied from Chop's page): cross-origin isolation for a host that can't send the headers itself. Mug's sound thread needs
// SharedArrayBuffer, which a browser gives only to a page served with COOP / COEP. Loaded twice: in the page it
// registers itself as the page's service worker (one reload the first time); as the service worker it adds the two
// headers to every response from this site.
if (typeof window === 'undefined') {
  self.addEventListener('install', () => self.skipWaiting());
  self.addEventListener('activate', e => e.waitUntil(self.clients.claim()));
  self.addEventListener('fetch', e => {
    const r = e.request;
    if (r.cache === 'only-if-cached' && r.mode !== 'same-origin') return;
    e.respondWith(fetch(r).then(res => {
      if (res.status === 0) return res;
      const h = new Headers(res.headers);
      h.set('Cross-Origin-Opener-Policy', 'same-origin');
      h.set('Cross-Origin-Embedder-Policy', 'require-corp');
      h.set('Cross-Origin-Resource-Policy', 'same-origin');
      return new Response(res.body, { status: res.status, statusText: res.statusText, headers: h });
    }));
  });
} else if (!window.crossOriginIsolated && navigator.serviceWorker && window.isSecureContext) {
  navigator.serviceWorker.register(document.currentScript.src).then(reg => {
    if (reg.active && !navigator.serviceWorker.controller) location.reload();
    navigator.serviceWorker.addEventListener('controllerchange', () => location.reload());
  });
}
