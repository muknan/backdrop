'use strict';
/* Only on macOS and Linux, before anything else. On Windows the pages talk to the program through WebView2; here the same words go through WebKit.
   The program has already said what this system is and can do, in window.BD (see mac/main.mm and linux/window.cpp). */
(() => {
  const heard = [], out = webkit.messageHandlers.bd;
  window.chrome = { webview: {
    postMessage: m => out.postMessage(m), postMessageWithAdditionalObjects: m => out.postMessage(m),          // dropped files: the program saw them itself, the page only says that they were meant
    addEventListener: (t, f) => { if (t === 'message') heard.push(f); },
  } };
  window.__bd = d => { for (const f of heard) f({ data: d }); };
  document.documentElement.dataset.os = BD.os;
  /* the bar at the top moves the window; twice makes it large */
  document.addEventListener('mousedown', e => { if (e.button === 0 && e.target.closest?.('#bar-top') && !e.target.closest('button')) out.postMessage(e.detail === 2 ? '0\nmax' : '0\ndrag'); });
})();
