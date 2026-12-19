const prefix='soundtaker-'+self.registration.scope+'-';
const version=prefix+'3';
const assets=['./','./index.html','./manifest.webmanifest',
  ...['theme.css','main.js','audio.js','files.js','worker.js','engine.wasm',
      'icon.svg','icon-192.png','icon-512.png','NOTICE.txt'].map(name=>'./app/'+name)];
const paths=new Set(assets.map(path=>new URL(path,self.registration.scope).href));
self.addEventListener('install',e=>e.waitUntil(caches.open(version).then(cache=>
  cache.addAll([...paths].map(path=>new Request(path,{cache:'reload'}))))));
self.addEventListener('activate',e=>e.waitUntil((async()=>{
  for(const key of await caches.keys()) if(key.startsWith(prefix)&&key!==version) await caches.delete(key);
  await self.clients.claim();
})()));
self.addEventListener('fetch',e=>{
  if(e.request.method==='GET'&&paths.has(e.request.url))
    e.respondWith(caches.open(version).then(async cache=>await cache.match(e.request)||fetch(e.request)));
});
