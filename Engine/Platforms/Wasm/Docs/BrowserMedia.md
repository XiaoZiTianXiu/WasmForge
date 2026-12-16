# WasmBrowserMedia — Browser HTML5 `<video>` Decoder Backend

`WasmBrowserMedia` is a clean-room UE 5.9 Media Framework player plugin (`PlayerName = WasmBrowserMedia`) that decodes MP4, WebM, OGV, MOV, HLS (`.m3u8`), and DASH (`.mpd`) video streams directly through the browser's hardware-accelerated `<video>` element and delivers frames into UE's standard `UMediaPlayer` and `UMediaTexture` assets.

## Capabilities & Usage
1. Enable the **Wasm Browser Media Player** plugin (enabled by default in WasmForge).
2. Create a `StreamMediaSource` (HTTP/HTTPS URL) or `FileMediaSource` (either a loose packaged movie relative to the staged site root, or a file present inside Emscripten's virtual `FS` which is automatically exposed via a managed `Blob` URL) and bind it to a `UMediaPlayer` + `UMediaTexture` material.
3. For `.m3u8` (HLS) on Chromium/Firefox or `.mpd` (DASH) on any browser, optionally load `hls.js` (`window.Hls`) or `shaka-player` (`window.shaka`) in your page template; Safari uses native HLS automatically.
4. All `EM_JS` frame and state buffers use `Number(ptr)` Memory64-safe addressing so playback works reliably on heaps above 2 GiB / 4 GiB.

## Codecs & Server Headers (H.264 / H.265)
- **H.264 (`avc1`)**: Universally supported across desktop/mobile browsers in MP4 (`video/mp4`) and HLS/DASH. Recommended baseline for broadest compatibility.
- **H.265 / HEVC (`hvc1` / `hev1`)**: Relies on the browser + OS GPU hardware decoder (Chrome/Edge 107+ with OS HEVC extension/driver, Safari). For MP4/fMP4 containers, prefer the **`hvc1`** sample entry tag (`-tag:v hvc1` in FFmpeg) over `hev1` for Chromium/Safari compatibility. When playback fails, `WasmBrowserMedia` prints a `[WasmBrowserMedia]` console diagnostic showing `video.error` and `canPlayType` results for `avc1`, `hvc1`, and `hev1`.
- **Byte Ranges**: Media servers should advertise `Accept-Ranges: bytes` and support HTTP `206 Partial Content` for seeking and streaming MP4s.

## Browser Policies
- **Autoplay & Audio**: Playback starts muted to comply with browser autoplay policies, and `SetRate` / tab-resume automatically retry muted if the browser rejects unmuted playback with `NotAllowedError`. Calling `SetNativeVolume(> 0)` unlocks browser audio automatically after the first user pointer or keyboard gesture.
- **CORS & COOP/COEP**: Because Wasm pthreads require Cross-Origin Isolation (`COOP`/`COEP`), remote HTTP(S) media origins must send both `Access-Control-Allow-Origin` and `Cross-Origin-Resource-Policy: cross-origin` headers so decoded frames can be uploaded to WebGPU textures without canvas tainting.
- **Tab Visibility**: Playback pauses automatically when the browser tab becomes hidden and resumes when visible again.
