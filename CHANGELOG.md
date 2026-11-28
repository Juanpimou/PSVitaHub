# Changelog — PS Vita Hub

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
