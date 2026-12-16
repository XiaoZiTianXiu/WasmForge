# WasmBrowserMedia — Browser HTML5 `<video>` Decoder Backend

`WasmBrowserMedia` is a clean-room UE 5.9 Media Framework player plugin (`PlayerName = WasmBrowserMedia`) that decodes MP4, WebM, OGV, MOV, HLS (`.m3u8`), and DASH (`.mpd`) video streams directly through the browser's hardware-accelerated `<video>` element and delivers frames into UE's standard `UMediaPlayer` and `UMediaTexture` assets.

## Capabilities & Usage
1. Enable the **Wasm Browser Media Player** plugin (enabled by default in WasmForge).
2. Create a `StreamMediaSource` (HTTP/HTTPS URL) or `FileMediaSource` (loose packaged movie relative to the staged site root) and bind it to a `UMediaPlayer` + `UMediaTexture` material.
3. For `.m3u8` (HLS) on Chromium/Firefox or `.mpd` (DASH) on any browser, optionally load `hls.js` (`window.Hls`) or `shaka-player` (`window.shaka`) in your page template; Safari uses native HLS automatically.

## Browser Policies
- **Autoplay & Audio**: Playback starts muted to comply with browser autoplay policies. Calling `SetNativeVolume(> 0)` unlocks browser audio automatically after the first user pointer or keyboard gesture.
- **CORS**: Remote HTTP(S) media origins must send `Access-Control-Allow-Origin` headers so decoded frames can be uploaded to WebGPU textures without canvas tainting.
- **Tab Visibility**: Playback pauses automatically when the browser tab becomes hidden and resumes when visible again.
