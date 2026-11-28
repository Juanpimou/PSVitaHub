# PS Vita Hub (`PSVITAHUB`) — v1.0.0

Cliente homebrew moderno de nueva generación para **PlayStation Vita** basado en los catálogos de **PSVitaAlive**, renderizado de forma nativa a **960×544 / 60 FPS** con aceleración por hardware (**VitaGL**).

> **⚠️ Importante al actualizar a `v1.0.0`**: Reinicia tu PS Vita una vez tras instalar el `.vpk` para que `SceShell` cargue el nuevo daemon `ur0:tai/psvitahub_daemon.suprx` con soporte nativo **ZIP64 de 64 bits (>2 GB)**.

---

## Características principales

- **Interfaz PS5 Store nativa a 60 FPS sin bloqueos (sin logo de VitaGL)**:
  - Pantalla de arranque propia a resolución nativa `960×544` (`app0:assets/splash_psvitahub.png`) desde el primer frame.
  - Navegación 100% con botones (buffer completo de 16 paquetes del mando + filtros y ordenación por cruceta) y **controlador táctil multi-dirección a 60 FPS** (`sceTouchPeek`, bloqueo de eje, arrastre 1:1, inercia cinética y *rubber-banding*).
  - Cabeceras fijas con `glScissor` anidado estricto, pestañas **Últimos**, **Colecciones**, **Ports**, **Utilidades** y **Explorar** (con tarjetas de **Plataformas** y **Géneros**) y **selector de ordenación** (*Recientes / A–Z / Mayor tamaño / Menor tamaño / Instalados*).
  - **Game Hub a pantalla completa**: galería dinámica *Ken Burns*, **detector de plugins requeridos** (`kubridge`, `fd_fix`, `rePatch`, etc.) con instalación en 1 clic, **comprobación previa de espacio libre en `ux0:`**, **desinstalación completa asíncrona** (burbuja LiveArea + parches + licencias + *Data Files*) y favoritos persistentes.
  - **Audio ambiental estéreo a 44100 Hz** (`-3 dBFS`) y detección automática de idioma (**Español / English**).
- **Descargas nativas en segundo plano + extracción 64 bits ZIP64 (>2 GB)**:
  - Daemon residente ultraligero en C puro dentro de `SceShell` (`psvitahub_daemon.suprx`) con **BearSSL 0.6 TLS 1.2** embebido, proxy `HTTP/1.1 Range` (`127.0.0.1:19850`) y extracción nativa de 64 bits (`SceIofilemgr` `unzOpen2_64`) para ports grandes (>2 GB / >4 GB) sin errores `C2`.
- **Caché persistente de portadas + Catálogos JSON personalizados (`custom_sources.json`)**:
  - Arranque instantáneo desde disco (`index.bin` sin bloqueos, hilos aislados en CPU 1/2 que ceden paso al navegar), soporte para fuentes JSON personalizadas en `ux0:data/PSVitaHub/custom_sources.json` y auto-actualización directa desde GitHub Releases (`SelfUpdater`).

---

## Controles

| Control | Acción |
|---|---|
| `D-Pad` / `Stick Izquierdo` | Navegar carruseles, cuadrícula y botones |
| `Pantalla táctil` | Arrastrar 1:1 horizontal/vertical con inercia, tocar tarjetas y botones |
| `✕` | Abrir Game Hub / Confirmar / Descargar / Desinstalar |
| `○` | Volver atrás / Cerrar modal o panel lateral |
| `△` | Búsqueda (teclado nativo `sceImeDialog`) |
| `□` | Abrir / cerrar panel lateral de Descargas |
| `L1` / `R1` | Cambiar pestaña superior / Pasar capturas en Game Hub |
| `START` | Menú de sincronización (novedades / forzar todas las portadas) |
| `SELECT` | Opciones (Música, Idioma, Sincronizar, Plugins, Actualizaciones) |

---

## Compilación desde código fuente (VitaSDK)

1. Instala las dependencias en VitaSDK:

```bash
vdpm curl openssl zstd zlib
```

2. Descarga los plugins empaquetables oficiales:

```bash
./scripts/fetch_plugins.sh
```

3. Compila el daemon y el `.vpk`:

```bash
mkdir -p build && cd build
cmake ..
cmake --build . -j4
```

Al finalizar se generarán:
- `build/src/daemon/psvitahub_daemon.suprx`
- `build/PSVitaHub.self`
- `build/PSVitaHub.vpk` (Title ID: `PSVITAHUB`)

---

## Apoya el proyecto

Si **PS Vita Hub** te resulta útil y quieres apoyar su desarrollo y mantenimiento continuo:

[![Donar con PayPal](https://img.shields.io/badge/Donar-PayPal-0070BA?style=for-the-badge&logo=paypal&logoColor=white)](https://www.paypal.me/Juanpimou)

👉 **[https://www.paypal.me/Juanpimou](https://www.paypal.me/Juanpimou)**
