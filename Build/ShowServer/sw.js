// Cache the static shell only. The API, reports and keys never enter Cache Storage.
const version='planner-field-6.10.0';
const shell=['/','/portal.js','/stations63.js','/companion63.js','/sheets62.js','/portal.css','/jsQR.js','/channels.css','/channels.js','/channel-audio.js','/hardware64.js','/hardware64.css','/live-ui.js','/live-ui.css','/beltpack.html','/beltpack.js'];
self.addEventListener('install',event=>event.waitUntil(caches.open(version).then(cache=>cache.addAll(shell))));
self.addEventListener('activate',event=>event.waitUntil(caches.keys().then(keys=>Promise.all(keys
  .filter(k=>k.startsWith('planner-field-')&&k!==version).map(k=>caches.delete(k))))));
self.addEventListener('fetch',event=>{
  const url=new URL(event.request.url);
  if(event.request.method==='GET'&&url.origin===self.location.origin&&shell.includes(url.pathname)&&!url.search)
    event.respondWith(fetch(event.request).catch(()=>caches.match(event.request)));
});
