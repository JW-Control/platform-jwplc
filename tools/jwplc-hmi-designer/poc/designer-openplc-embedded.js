/*
 * Designer completo dentro de la pestaña «HMI Designer» de OpenPLC (contrato jwplc-hmi-host/1.5).
 *
 * OpenPLC carga desktop.html?host=openplc&view=editor en su pestaña (<webview>): se dibuja, se
 * enlazan variables y se escribe el HMI sin abrir otra ventana. Esta vista es la ventana completa
 * compactada para caber en la pestaña:
 *   - sin la marca ni la versión (OpenPLC ya dice qué es y qué versión es);
 *   - sin «Nuevo/Abrir/Guardar»: guarda OpenPLC (Ctrl+S, Guardar proyecto, antes de compilar);
 *     «Nuevo proyecto» y «Abrir proyecto» siguen en el menú ⋯;
 *   - sin el botón de tema: el tema lo decide OpenPLC (?theme= al cargar, setTheme al cambiar);
 *   - sin «Vista Previa» en el panel izquierdo (el lienzo ya es la vista) ni «Instalar app»;
 *   - el panel inferior (Estado · Código generado · Diagnóstico) arranca contraído.
 * Quedan «Actualizar HMI», deshacer/rehacer, «OpenPLC: <proyecto> ▾» y «Conectar JWPLC».
 */
(() => {
  'use strict';

  const host = window.JWPLCHMIHost;
  if (!host || host.mode !== 'openplc') return;
  if (new URLSearchParams(location.search).get('view') !== 'editor') return;

  document.documentElement.classList.add('jwplc-view-embedded');

  // Panel inferior contraído la primera vez (desktop-responsive respeta lo que el usuario elija después).
  try {
    const key = 'jwplc-hmi-layout.bottomCollapsed';
    if (localStorage.getItem(key) == null) localStorage.setItem(key, '1');
  } catch (_) { /* sin almacenamiento: queda el valor por defecto del modo */ }

  const style = document.createElement('style');
  style.id = 'jwplcEmbeddedViewStyle';
  style.textContent = `
    .jwplc-view-embedded .topbar .brand,
    .jwplc-view-embedded #newProjectButton,
    .jwplc-view-embedded #openProjectButton,
    .jwplc-view-embedded #saveProjectButton,
    .jwplc-view-embedded #themeToggleButton,
    .jwplc-view-embedded #installAppButton,
    .jwplc-view-embedded #responsiveOverflowMenu [data-proxy="install"],
    .jwplc-view-embedded .gate,
    .jwplc-view-embedded .responsive-gate-status,
    .jwplc-view-embedded #sidebarPreviewBlock { display: none !important; }
    /* Sin la marca, la barra de comandos empieza a la izquierda y usa todo el ancho. */
    .jwplc-view-embedded .topbar { padding-left: 10px; }
    .jwplc-view-embedded .topbar .toolbar { justify-content: flex-start; }
    /* Sin la marca hay lugar: en el modo medio deshacer/rehacer y «OpenPLC: <proyecto> ▾» no pasan a ⋯. */
    html.jwplc-view-embedded body.layout-medium .cmd-undo,
    html.jwplc-view-embedded body.layout-medium .cmd-redo,
    html.jwplc-view-embedded body.layout-medium #linkSketchButton { display: inline-flex !important; }
    .jwplc-view-embedded #responsiveOverflowMenu [data-proxy="undo"],
    .jwplc-view-embedded #responsiveOverflowMenu [data-proxy="redo"],
    .jwplc-view-embedded #responsiveOverflowMenu [data-proxy="sketch"] { display: none !important; }
    /* En la pestaña el lienzo es angosto: la columna de zoom va debajo de la barra de dibujo, no detrás. */
    .jwplc-view-embedded .right-vertical-toolbar { top: 66px; }
    /* «Objetos» ocupa el lugar de la vista previa. */
    .jwplc-view-embedded #objectsNavBlock { margin-top: 0; }
  `;
  document.head.appendChild(style);

  // El tema lo decide OpenPLC; no se guarda en el Designer (la ventana suelta conserva el suyo).
  if (!window.JWPLCBindingsView) {
    window.JWPLCBindingsView = {
      setTheme(theme) {
        const isLight = theme === 'light';
        document.documentElement.classList.toggle('theme-light', isLight);
        document.body?.classList.toggle('theme-light', isLight);
        window.dispatchEvent(new CustomEvent('jwplc:themechange', { detail: { theme: isLight ? 'light' : 'dark', isLight } }));
      }
    };
  }

  // La pestaña cambia de tamaño con los paneles de OpenPLC: el lienzo se reajusta.
  function init() {
    setTimeout(() => window.JWPLCHMIEditor?.fitCanvas?.(), 600);
  }
  if (document.readyState === 'loading') document.addEventListener('DOMContentLoaded', init, { once: true });
  else init();
})();
