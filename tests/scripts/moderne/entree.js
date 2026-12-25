const u = new URL('./a.woff2', import.meta.url).pathname;
const prevoir = (f) => Promise.allSettled([]).then(() => f().catch((e) => { throw e; }));
const m = await prevoir(() => import('./suite.js'));
dire('module', u.split('/').slice(-2).join('/'), m.valeur, document.currentScript === null);
