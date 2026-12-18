// Minimal service worker, required for PWA installability on Android.
//
// It keeps an offline copy of the app's own static files and nothing else.
// The cache is shared by everyone who uses this browser, so signed-in data
// must never land in it. A request is cached only when it is a plain GET to
// this origin: not another origin (Supabase), no Authorization header, no
// API-style path, no query string (invite and sign-in links carry tokens
// there). Everything else is left alone and goes straight to the network.
//
// Bump CACHE_VERSION on each deploy to purge stale caches.

const CACHE_VERSION = 9;
const CACHE_NAME = 'petpals-v' + CACHE_VERSION;
const API_PATH = /\/(rest|auth|functions|realtime|storage|graphql)\//;

function isOwnStaticFile(request) {
  if (request.method !== 'GET') return false;
  if (request.headers.has('Authorization')) return false;
  const url = new URL(request.url);
  if (url.origin !== self.location.origin) return false;
  if (url.search) return false;
  return !API_PATH.test(url.pathname);
}

self.addEventListener('install', () => {
  // Activate immediately, don't wait for the old worker to release
  self.skipWaiting();
});

self.addEventListener('activate', (event) => {
  // Delete every cache but the current one. Caches from version 8 and older
  // may hold API responses, so they must go.
  event.waitUntil(
    caches.keys().then((keys) =>
      Promise.all(
        keys.filter((k) => k !== CACHE_NAME).map((k) => caches.delete(k))
      )
    ).then(() => self.clients.claim())
  );
});

self.addEventListener('fetch', (event) => {
  // Not one of our static files: no respondWith, the browser fetches it
  // from the network as if this worker were not here.
  if (!isOwnStaticFile(event.request)) return;

  // Network-first: always try fresh content, fall back to the cache only if offline
  event.respondWith(
    fetch(event.request)
      .then((response) => {
        if (response.status === 200 && response.type === 'basic') {
          const clone = response.clone();
          caches.open(CACHE_NAME).then((cache) => cache.put(event.request, clone));
        }
        return response;
      })
      .catch(() => caches.match(event.request))
  );
});
