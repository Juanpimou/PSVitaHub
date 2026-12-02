# Changelog — PS Vita Hub

## v1.3.2 (2026-12-01)

### Novedades (Español)
- **Corrección de errores `C2-*` al descargar desde VitaDB y VitaForge (verificado con *Gran Turismo 3 Vita*)**:
  - Resolución previa obligatoria de redirecciones `301`/`302` y comprobación de estado HTTP (`200`/`206`) con `libcurl` (`User-Agent: Mozilla/5.0`, SSL sin bloqueo) antes de crear la tarea en `ux0:bgdl/t/<id>/`.
  - Si un enlace devuelve `404`/`410`/`5xx` (como `GranTurismo3.vpk` caído en VitaForge), **PS Vita Hub** prueba automáticamente el resto de fuentes disponibles en `variants` o muestra un aviso limpio en pantalla sin inyectar nunca un enlace roto en `SceDownload` (evitando el crash `C2`).
- **Pop-up de tráileres sin bloqueos, iconos vectoriales nativos y retorno correcto con `O`**:
  - Rotación rápida por instancias Invidious/Piped con timeout estricto de **6 segundos** (`CURLOPT_TIMEOUT = 6`) filtrando exclusivamente streams **MP4 progresivos H.264/AAC** (`itag=18`/`22`, descartando streams DASH solo-vídeo que bloquean `SceAvPlayer`). Si no hay stream directo disponible, detiene el spinner y muestra **«Tráiler no disponible para reproducción directa en consola»**.
  - Leyenda inferior del modal rediseñada con **iconos vectoriales nativos en `VitaGL`**: círculo azul con `X` blanca (**Pausar / Reanudar**), gatillos redondeados `L` y `R` (**-10s / +10s**) y círculo rojo con `O` blanca (**Cerrar vídeo**).
  - Corregido el propagado del botón **`O` (`SCE_CTRL_CIRCLE`)** en `handleBackAction()` para que cerrar el pop-up devuelva siempre el foco a la tarjeta del tráiler dentro de la ficha sin salir al listado de juegos.
- **Notificaciones limpias para `Data Files` y eliminación automática de «Abrir Fotos» (`daemon v110`)**:
  - Las descargas de datos aparecen con el título **`Datos: <Nombre del Juego>`** (`Data: <Game Name>`).
  - Al finalizar la extracción del `.zip` en `ux0:data/...`, tanto la app como `psvitahub_daemon.suprx` (`v110`) eliminan de inmediato `ux0:bgdl/t/<id>/` para que desaparezca la notificación residual **«Abrir Fotos»** (`NPXS10004`) y lanzan la notificación limpia **`Datos instalados: <Nombre del Juego> listo para jugar`** vinculada a `psgm:play?titleid=<TITLE_ID>`.

---

### What's New (English)
- **Fixed `C2-*` Errors on VitaDB / VitaForge Downloads (Verified with *Gran Turismo 3 Vita*)**: Resolves `301`/`302` redirects and verifies `HTTP 200/206` via `libcurl` before injecting into `ux0:bgdl/t/`, auto-falling back to alternate `variants` on `404`/dead links instead of triggering `SceDownload` `C2` errors.
- **Improved Trailer Pop-Up Modal**: Strict 6s timeout rotating Invidious/Piped for progressive H.264/AAC MP4 only (`itag 18/22`), crisp native `VitaGL` vector button icons (blue `X`, `L`/`R` triggers, red `O`), and fixed `O` button consumption so closing the modal stays inside the Game Hub.
- **Clean `Data Files` Notifications & Automatic "Open Photos" Removal (`daemon v110`)**: Titles Data Files tasks as **`Data: <Game>`**, deletes `ux0:bgdl/t/<id>/` immediately after ZIP extraction to remove the stale Photos notification, and posts a clean completion notification linked to `psgm:play?titleid=<TITLE_ID>`.

---

## v1.3.1 (2026-12-01)

### Novedades (Español)
- **Eliminada por completo la salida al navegador web externo al pulsar un tráiler**:
  - Retiradas todas las llamadas a `sceAppMgrLaunchAppByUri` hacia YouTube / navegador desde la tarjeta de `Media` y el visor de tráileres: pulsar `✕` o tocar la tarjeta nunca saca al usuario de `PS Vita Hub`.
- **Nuevo Pop-up Modal nativo de Tráiler In-App (`740×416 px`, `SceAvPlayer` + `VitaGL`)**:
  - Ventana modal centrada con fondo oscurecido (`rgba(0, 0, 0, 0.82)`), cabecera con el título del juego, botón de cierre táctil y reproducción por hardware con audio activo al abrir el pop-up.
  - Barra de progreso temporal (`mm:ss / mm:ss`) conectada a `sceAvPlayerCurrentTime` y `sceAvPlayerGetStreamInfo`.
  - Controles completos: **`[✕] Pausar / Reanudar`**, **`[L/R] Retroceder / Avanzar 10 s`** y **`[○] Cerrar vídeo`** (que silencia el audio y devuelve el foco exacto a la tarjeta del tráiler en `Media`).
  - Si el stream MP4 aún se está resolviendo al abrir el pop-up, muestra un spinner suave (`Cargando tráiler...`) dentro del propio modal y arranca el vídeo automáticamente en cuanto llega el primer fotograma.

---

### What's New (English)
- **Removed External Browser Launch for Trailers**: Clicking or pressing `✕` on the trailer card never leaves `PS Vita Hub`.
- **Native In-App Trailer Pop-Up Modal (`740×416 px`, `SceAvPlayer` + `VitaGL`)**: Centered modal over a dimmed `rgba(0,0,0,0.82)` backdrop with active hardware audio, `mm:ss / mm:ss` progress bar, **`[✕]` Pause/Resume**, **`[L/R]` Seek ±10s**, **`[○]` Close video** (restoring focus to the Media trailer card), and a smooth in-modal loading spinner while buffering.

---

## v1.3.0 (2026-12-01)

### Novedades (Español)
- **Reproductor nativo de tráileres en vivo dentro de la ficha (`SceAvPlayer` + `VitaGL`)**:
  - Nuevo módulo `VideoTrailerPlayer` que busca el tráiler en segundo plano (Invidious / Piped), resuelve el stream directo **MP4 H.264** (`360p`/`720p`, máx. 720p) y lo decodifica por hardware con **`SCE_SYSMODULE_AVPLAYER`**.
  - Convierte cada fotograma NV12 a textura `GL_RGBA` directamente dentro de la primera tarjeta de **`Media`** (con insignia **`● EN VIVO`** y reproducción en bucle silencioso), activando el audio al enfocar la tarjeta o al pulsar `✕` para abrir el visor a pantalla completa dentro de la propia app (liberando `SceAvPlayer`, audio y textura GL limpiamente al cerrar la ficha).
- **Motor Multi-Catálogo Real (`PSVitaAlive` + `VitaDB` + `VitaForge`) con Deduplicación por Versión Más Alta**:
  - Descarga directa y sincronización incremental del snapshot oficial de **VitaForge** (`https://vitaforge.josephinoo.dev/api/v1/apps/snapshot`, ~11.560 títulos) mediante un **parser SAX en streaming** de bajísimo consumo de RAM, junto a **VitaDB** (`rinnegatamante.eu/vitadb/list_hbs_json.php` + respaldo local `ux0:data/VitaDB/apps.json`) y **PSVitaAlive**.
  - Todos los títulos únicos de **VitaDB** y **VitaForge** aparecen directamente en **Juegos**, **Ports**, **Homebrew**, **Emuladores** y **Utilidades**.
  - Normalización avanzada (`Title ID` válido + título normalizado sin sufijos `vita`/`port`/`v1.x`): cuando un juego existe en varias fuentes, guarda todas en `variants`, promociona automáticamente la **versión semántica más alta** y muestra **«Versiones disponibles (X fuentes)»** en el menú **`•••`**.
- **Limpieza de textos en «Almacenamiento y limpieza»**:
  - Eliminada cualquier mención a `PS5` en el menú `SELECT` y en la pantalla **`Almacenamiento y limpieza` / `Storage & Cleanup`**.

---

### What's New (English)
- **Embedded Native Live Trailer Player (`SceAvPlayer` + `VitaGL`)**: Resolves direct H.264 MP4 streams (`360p`/`720p`) in the background, hardware-decodes frames via `SCE_SYSMODULE_AVPLAYER` into a `VitaGL` texture directly inside Media slot 0 (**`● LIVE`** badge), with fullscreen playback & audio on `✕` and clean teardown on exit.
- **Full Multi-Catalog Engine (`PSVitaAlive` + `VitaDB` + `VitaForge`)**: Streams VitaForge's ~11,560-item live snapshot via low-RAM SAX parsing alongside VitaDB and PSVitaAlive, keeps all unique titles across categories, deduplicates with smart key normalization, auto-promotes the highest semantic version, and exposes **"Available versions (X sources)"** in the `•••` menu.
- **Storage & Cleanup Polish**: Removed all `PS5` references from the **`Storage & Cleanup`** menu and overlay.

---

## v1.2.0 (2026-12-01)

### Novedades (Español)
- **Reparación del buscador y reproductor de Tráileres de YouTube en `Media`**:
  - Nuevo resolvedor multi-canal con cabecera `Cookie: CONSENT=YES+cb.20210328-17-p0.en+FX+667` para YouTube + respaldo automático en APIs públicas de **Piped / Invidious** y log de diagnóstico en `ux0:data/PSVitaHub/trailer_debug.log`.
  - Tarjeta de **Tráiler Oficial** siempre visible y accionable en la **posición 0 de `Media`**: si encuentra `videoId`, muestra su miniatura `hqdefault.jpg` + botón **▶ Ver Tráiler**; mientras busca o sin conexión muestra el botón **▶ Buscar Tráiler en YouTube** que abre directamente la búsqueda en YouTube móvil.
- **Nuevo Gestor de Almacenamiento y Limpieza de Basura estilo PS5 (`Almacenamiento / Storage`)**:
  - Accesible directamente desde el menú **`SELECT`**, con barra horizontal multicolor segmentada estilo PS5 para `ux0:` (y resumen de `ur0:` / `uma0:`) dividida en 5 categorías: **Juegos/Ports PS Vita**, **PSP/PS1**, **ROMs/Emuladores**, **Caché PS Vita Hub** y **Basura/Temporales**.
  - Limpieza en 1 toque de archivos temporales y residuos (`ux0:data/PSVitaHub/tmp/`, `bgdl/t/` huérfanos, `.part`, `.tmp`, `.vpk` descargados, `psp2dmp` crash dumps), botón **Vaciar caché de carátulas** y lista interactiva de los elementos más pesados ordenados de mayor a menor para desinstalar al instante.
- **Integración de `VitaForge` + Deduplicación Semántica Automática + Selector de Versión/Fuente**:
  - Ingesta automática de catálogos de **VitaForge** (`ux0:data/vitaforge/catalog_cache.json` y `ux0:data/PSVitaHub/catalogs/vitaforge_catalog.json`) y atribución oficial a **josephinoo — VitaForge** en `Agradecimientos` y `README.md`.
  - Deduplicación unificada entre **PSVitaAlive**, **VitaDB**, **VitaForge** y `custom_sources.json` por `Title ID` o nombre normalizado: compara versiones semánticas (`1.4.2 > 1.2`) y muestra automáticamente como principal la **versión más nueva**.
  - Nueva opción **«Cambiar versión / fuente (X disponibles)»** dentro del menú **`•••`** de cada ficha para alternar en vivo entre todas las versiones y repositorios disponibles.
- **Icono ampliado en la tarjeta de ficha (`104×104 px`)**:
  - Carátula ampliada a `104×104 px` con esquinas redondeadas y espaciado equilibrado junto al desarrollador, versión y tamaño en la tarjeta *glassmorphism* del Hero.

---

### What's New (English)
- **Fixed YouTube Trailer Search & Playback in `Media`**: Multi-channel resolver using YouTube `CONSENT` cookie + Piped/Invidious fallback + `trailer_debug.log`, with the Trailer card always visible and actionable at position 0 of `Media` (`▶ Watch Trailer` with `hqdefault.jpg` or `▶ Search Trailer on YouTube` fallback).
- **New PS5-Style Storage Manager & Junk Cleaner (`SELECT` → *Storage*)**: Live segmented 5-category bar for `ux0:` (plus `ur0:`/`uma0:` summary), 1-tap **Clean Junk & Temps** and **Clear Cover Cache**, plus a largest-to-smallest quick uninstaller list.
- **`VitaForge` Integration + Semantic Version Deduplication + Source/Version Switcher**: Ingests VitaForge catalogs, deduplicates across **PSVitaAlive**, **VitaDB**, **VitaForge**, and custom sources by `Title ID`/normalized title, auto-promotes the newest semantic version, and adds **"Switch Version / Source (X available)"** in the Game Hub `•••` menu (with full credit to **josephinoo — VitaForge**).
- **Enlarged `104×104 px` Game Hub Cover Icon**: Crisp rounded `104×104 px` artwork inside the Hero glassmorphism metadata card.

---

## v1.1.1 (2026-12-01)

### Novedades (Español)
- **Rediseño completo de la ficha de juego (Game Hub) en 5 secciones verticales estilo PS5 Store**:
  - Cabecera fija superior con icono cuadrado del juego, título, botón de volver y acceso a Descargas, con scroll vertical suave mediante cruceta, stick izquierdo o arrastre táctil.
  - **1. Hero Superior**: píldoras de plataforma y categoría, título grande, nota media + 5 estrellas vectoriales + total de votos, botones redondeados (**Descargar / Jugar ahora**, **Favoritos**, **•••**) y tarjeta translúcida oscura (*glassmorphism*) a la derecha con autor, fecha, tamaño, origen del catálogo (`Fuente:`) y plugins requeridos.
  - **2. Media**: carrusel horizontal `16:9` con el **Tráiler Oficial de YouTube** (icono `▶` vectorial) seguido de todas las capturas ampliables a pantalla completa.
  - **3. Novedades y Notas**: tarjetas estilo PS5 con notas de versión, rutas de instalación / Data Files y estado de plugins requeridos con instalación en 1 clic.
  - **4. Valoraciones y Comentarios**: tarjeta dividida estilo PS5 con nota grande, sentimiento (*Muy positivo*), 5 estrellas vectoriales, **5 barras horizontales de desglose (`5★` a `1★`)** conectadas a Cloudflare D1, filtro rápido por idioma (`Todos / ES / EN / FR`), botón **«Valorar y comentar»** y comentarios con avatar circular.
  - **5. Información del juego**: dos columnas inferiores con descripción completa desplazable y ficha técnica detallada.
- **Estrellas e icono Play vectoriales nativos en VitaGL**:
  - Nueva primitiva `drawStarRating()` con estrellas geométricas de 5 puntas y clipping horizontal exacto para medias estrellas (`4.25`), eliminando por completo los glifos `?` de la fuente TTF.
- **Opción «Agradecimientos / Credits & Acknowledgments» en el menú `SELECT`**:
  - Acceso directo desde `SELECT` a un modal estilo PS5 con los créditos y licencias de **VegettoSan (PSVitaAlive)**, **Rinnegatamante (VitaDB)**, **Team ONElua (AutoPlugin II)**, **Libretro Team (RetroArch)** y la comunidad **PS Vita / VitaSDK / VitaGL**.

---

### What's New (English)
- **Complete 5-Section PS5 Store Game Hub Redesign**: Sticky top header (`icon + title`) with smooth vertical scrolling across **Hero** (with glassmorphism metadata card), **Media** (`16:9` YouTube Trailer + fullscreen screenshots), **Official News & Notes**, **Ratings & Reviews** (PS5 split card with live `5★–1★` histogram bars from Cloudflare D1, language filter `All/ES/EN/FR`, and avatar comments), and **Game Info** (two-column description + full metadata).
- **Native VitaGL Vector Stars & Play Icon**: Geometric 5-point `drawStarRating()` with exact horizontal scissor clipping for fractional ratings (e.g. `4.25`) and vector Play triangle, eliminating all `?` missing-glyph boxes.
- **"Credits & Acknowledgments" in `SELECT` Menu**: Dedicated PS5-styled modal crediting **VegettoSan (PSVitaAlive)**, **Rinnegatamante (VitaDB)**, **Team ONElua (AutoPlugin II)**, **Libretro Team**, and the **PS Vita / VitaSDK / VitaGL** community.

---

## v1.1.0 (2026-12-01)

> **⚠️ IMPORTANTE / IMPORTANT — REINICIO RECOMENDADO / REBOOT RECOMMENDED**
>
> **ES:** Al actualizar a **PS Vita Hub v1.1.0**, la app detectará automáticamente si el daemon `ur0:tai/psvitahub_daemon.suprx` (`v109`) fue actualizado y te ofrecerá el botón **«Reiniciar PS Vita ahora»** (el aviso desaparece automáticamente tras reiniciar una vez).
>
> **EN:** When updating to **PS Vita Hub v1.1.0**, the app automatically detects updated `ur0:tai/psvitahub_daemon.suprx` (`v109`) or taiHEN modules and offers a 1-tap **"Reboot PS Vita now"** prompt (automatically cleared after 1 reboot).

---

### Novedades (Español)
- **Atribución oficial y Multi-Repositorio (`PSVitaAlive` + `VitaDB` + `custom_sources.json`)**:
  - Integración nativa de la API pública de **VitaDB** (`vitadb_hbs.json`) fusionando homebrews, ports y emuladores sin duplicados.
  - Cada ficha muestra su origen real (`Fuente: PSVitaAlive / VitaDB / AutoPlugin II / Libretro / ...`) y créditos completos en `README.md` siguiendo `CATALOG_LICENSE.md`.
- **Nueva pestaña `Emuladores` + Subsección de `ROMs` Homebrew / Dominio Público**:
  - Agrupa y destaca emuladores nativos (**RetroArch**, **Adrenaline**, **DaedalusX64**, **Flycast**, **mGBA**, **Snes9xVITA**, **PicoDrive**, **ScummVM**, etc.).
  - Subsección de ROMs legales organizadas por sistema (`GBA`, `SNES`, `NES`, `N64`, `Mega Drive`, `PS1`, `PSP`) con guardado automático en `ux0:data/ROMs/<SISTEMA>/` o `ux0:pspemu/`.
- **Lanzador Directo desde cada ficha (`Jugar ahora`)**:
  - Botón principal verde destacado **«Jugar ahora»** en títulos instalados (PS Vita, Ports, Homebrew, Emuladores, PSP y PS1), lanzando directamente la app o **Adrenaline** (`PSPEMUCFW`).
- **Gestor completo de Plugins taiHEN + Copias de Seguridad (`Backups`)**:
  - Catálogo ampliado inspirado en **AutoPlugin II**, pestaña **taiHEN** para activar/desactivar (`#`) o eliminar plugins de `config.txt`, y pestaña **Backups** para crear/restaurar copias `ux0:data/PSVitaHub/backups/config_YYYYMMDD_HHMMSS.txt` con 1 toque.
- **Tráiler Oficial de YouTube integrado en cada ficha**:
  - Búsqueda y caché asíncrona (`ux0:data/PSVitaHub/trailers_cache.json`) con miniatura `hqdefault.jpg` y acceso directo **▶ Tráiler Oficial** (`△`).
- **Sistema Global de Estrellas (1–5) y Comentarios Multi-Idioma (Cloudflare Workers + D1)**:
  - Valoraciones y comentarios comunitarios con nota media en cada ficha, teclado nativo `sceImeDialog` UTF-8 (máx. 280 chars), apodo configurable, filtro por idioma y `device_hash` anónimo (`SHA-256` de `sceKernelGetOpenPsId`).
- **Notificaciones nativas `SceLsdb`, Iconos `128×128` en `bgdl` y Acelerador 4× para `archive.org`**:
  - Carátula real `128×128` en `ux0:bgdl/t/<id>/icon0.png`, notificaciones nativas que lanzan el juego directamente al tocarlas, supresión de tarjetas `[Foto]`, BearSSL `-O3` con `ChaCha20-Poly1305` prioritario, ventana TCP `256 KB` y 4 conexiones `Range` paralelas estilo `internetarchive` para `archive.org`.

---

### What's New (English)
- **Official Attribution & Multi-Repository Support (`PSVitaAlive` + `VitaDB` + `custom_sources.json`)**: Native VitaDB API merge without duplicates, `Catalog source:` metadata on every Game Hub page, and full credits in `README.md`.
- **New `Emulators` Tab + Legal Homebrew / Public Domain `ROMs`**: Highlights major PS Vita emulators and organizes legal homebrew ROMs by system (`GBA`, `SNES`, `NES`, `N64`, `Mega Drive`, `PS1`, `PSP`) auto-routed to `ux0:data/ROMs/<SYSTEM>/` or `ux0:pspemu/`.
- **Direct Game Launcher (`Play Now`)**: Highlighted green **Play Now** button on installed titles launching native apps directly or **Adrenaline** (`PSPEMUCFW`) for PSP/PS1 ISOs.
- **Full taiHEN Plugin Manager & `config.txt` Backups**: Expanded AutoPlugin II-inspired catalog, live `config.txt` enable/disable (`#`)/remove view, and 1-tap timestamped `config.txt` backup & restore.
- **Official YouTube Trailer Card**: Asynchronous trailer lookup & disk cache (`trailers_cache.json`) with thumbnail card and direct YouTube playback (`△`).
- **Global 1–5 Star Ratings & Multi-Language Comments (Cloudflare Workers + D1)**: Community star ratings & reviews with anonymous `SHA-256` console hash, custom nickname, language filter, and native UTF-8 `sceImeDialog` input.
- **Native `SceLsdb` Game Notifications, `128×128` BGDL Icons & 4× `archive.org` Accelerator**: Real game covers in LiveArea BGDL, tap-to-play native notifications, `[Photo]` notice suppression, BearSSL `-O3` + `ChaCha20-Poly1305`, `256 KB` TCP buffers, and 4× parallel `Range` streaming for `archive.org`.

---

## v1.0.0 (2026-11-28)

> **⚠️ IMPORTANTE / IMPORTANT — REINICIO OBLIGATORIO / REBOOT REQUIRED**
>
> **ES:** Después de instalar o actualizar a **PS Vita Hub v1.0.0**, **es obligatorio reiniciar tu PS Vita una vez** para que `SceShell` cargue el nuevo daemon `ur0:tai/psvitahub_daemon.suprx` de 64 bits (soporte ZIP64 >2 GB, supresión total de errores `C2` en LiveArea y respaldo de desinstalación).
>
> **EN:** After installing or updating to **PS Vita Hub v1.0.0**, **you MUST reboot your PS Vita once** so `SceShell` loads the updated 64-bit `ur0:tai/psvitahub_daemon.suprx` daemon (ZIP64 >2 GB extraction, LiveArea `C2` error suppression, and SceShell uninstall fallback).

---

### Novedades (Español)
- **Detector automático de requisitos de plugins por port**:
  - Analiza automáticamente los metadatos de cada port buscando plugins necesarios (`kubridge.skprx`, `fd_fix.skprx`, `repatch.skprx`, `capunlocker.skprx`, `itls.skprx`/`itls.suprx`, `sharpscale.skprx`, `ioplus.skprx`) y comprueba en tiempo real tu `config.txt` activo (`ur0:tai/` o `ux0:tai/`).
  - En el **Game Hub** muestra píldoras en verde (`✓`) si ya está activo o en ámbar si falta, con botón directo **«Instalar plugin requerido»** (descarga en `ur0:tai/` y copia de seguridad `.bak` automática).
- **Comprobación inteligente de espacio libre en `ux0:` antes de descargar**:
  - Verifica el espacio libre real con `sceIoDevctl` (`×1.15` para `.pkg`/`.vpk` simples y `tamaño_vpk + tamaño_zip × 2.2` para ports con `Data Files`), mostrando un modal claro estilo PS5 si falta espacio antes de iniciar la cola.
- **Selector de ordenación y navegación 100% con botones en todos los listados**:
  - Píldora interactiva **«Ordenar: Recientes / A–Z / Mayor tamaño / Menor tamaño / Instalados»** en **Ports**, **Utilidades**, **Explorar** y **Búsqueda**, manejable tanto por toque táctil como completamente con cruceta (`↑`/`↓`/`←`/`→` + `✕`).
  - `L` y `R` reservados estrictamente para cambiar entre pestañas superiores en todas las vistas.
- **Soporte para catálogos JSON personalizados (`custom_sources.json`)**:
  - Genera automáticamente la plantilla `ux0:data/PSVitaHub/custom_sources.json` al iniciar, descarga/cachéa cada fuente externa, fusiona sus juegos y portadas en la caché persistente y muestra el número de fuentes activas en el menú `•••` (`SELECT`).
- **Extracción nativa 64 bits ZIP64 para Data Files > 2 GB y corrección de error `C2`**:
  - Nuevo backend nativo de 64 bits (`SceIofilemgr` `SceOff` + `unzOpen2_64`) tanto en `psvitahub_daemon.suprx` como en `PSVitaHub.self` que elimina el límite de 2 GiB en ports grandes (*Resident Evil Code: Veronica X*, *Super Mario Galaxy*, *GTA: San Andreas*, *NFS Underground 2*, etc.).
  - Hook `ExportFilePatched` endurecido para suprimir cualquier aviso de error `C2` en la bandeja nativa de notificaciones de LiveArea.
- **Fluidez 60 FPS sin bloqueos ni pulsaciones perdidas**:
  - Escritura de `index.bin` completamente sin bloqueo de mutex, aislamiento de hilos secundarios en CPU 1 y CPU 2 con pausa automática durante la navegación, traslado del escaneo de `ux0:`/`bgdl` fuera del hilo principal y lectura completa del buffer de 16 paquetes del mando.
- **Desinstalación completa fiable**:
  - Corrección de `ScePafInit` / `ScePromoterUtil`, respaldo automático de borrado de burbuja desde `SceShell` (`psvitahub_daemon.suprx`), borrado recursivo seguro sin agotar descriptores y limpieza completa de carpetas `ux0:data/<port>/` (incluyendo prefijo de Title ID como `ux0:data/recvx/`).

---

### What's New (English)
- **Automatic Port Plugin Dependency Detector**: Detects required plugins (`kubridge.skprx`, `fd_fix.skprx`, `repatch.skprx`, `capunlocker.skprx`, `itls`, `sharpscale.skprx`, `ioplus.skprx`), audits your active `config.txt` in real time, shows green/amber pills in Game Hub, and offers a 1-click **"Install required plugin"** button with `.bak` backup.
- **Pre-Download `ux0:` Free Space Check**: Validates free storage (`×1.15` for simple `.pkg`/`.vpk`, `vpk + zip × 2.2` for Data Files ports) and displays a PS5 insufficient-space modal before queueing.
- **Catalog Sorting & Full Button Navigation**: Interactive **Sort** selector (*Latest / A–Z / Largest / Smallest / Installed*) and filter chips across **Ports**, **Utilities**, **Browse**, and **Search**, 100% navigable via D-Pad/buttons and Touch (`L`/`R` strictly switch tabs).
- **Custom JSON Catalog Sources (`custom_sources.json`)**: Auto-creates `ux0:data/PSVitaHub/custom_sources.json`, caches and merges custom JSON feeds and cover art, and displays active custom source count in the `•••` (`SELECT`) menu.
- **64-bit ZIP64 Extraction (>2 GB Data Files) & LiveArea `C2` Fix**: Native 64-bit `SceIofilemgr` `unzOpen2_64` eliminates the 2 GiB `ftell` overflow in both the app and `SceShell` daemon, and suppresses `C2` LiveArea export popups.
- **Locked 60 FPS Responsiveness**: Lock-free `index.bin` writes, CPU 1/2 background worker isolation with automatic pause while navigating, zero main-thread SD2Vita polling, and full 16-packet controller ring-buffer capture.
- **Reliable Complete Uninstaller**: Fixed `ScePafInit` + `SceShell` daemon `ScePromoterUtil` fallback, FD-safe recursive removal, and full Port Data Files cleanup (`ux0:data/<folder>/`).
