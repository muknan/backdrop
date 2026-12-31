'use strict';
/* Before anything is drawn: the colours it had last time, so the window never flashes in the wrong ones. */
try {
  const t = localStorage.theme ?? 'windows', dark = t === 'windows' ? matchMedia('(prefers-color-scheme: dark)').matches : t === 'dark', a = localStorage[dark ? 'onDark' : 'onLight'];
  document.documentElement.dataset.theme = dark ? 'dark' : 'light'; if (/^#[0-9a-f]{6}$/.test(a)) document.documentElement.style.setProperty('--accent', a);
} catch { /* no storage: the colours arrive a moment later */ }
