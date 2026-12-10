# Deploying an Wasm stage to a static host

A packaged Wasm stage is a static site: no server code runs. Any host that can send a few response headers, answer byte
ranges and serve HTTPS can run it. This page is the plan for a plain static host (nginx, Apache, IIS or a bucket with a CDN),
then what the tools do for you. The tools only plan: **nothing in the engine uploads**. Publishing is your step, with your
credentials, after you read the plan.

## 1. What the host must do

| Need | Why | How to check |
|---|---|---|
| **HTTPS** (or `http://localhost`) | WebGPU, service workers and `SharedArrayBuffer` need a secure context | open the page; `window.isSecureContext` |
| `Cross-Origin-Opener-Policy: same-origin` and `Cross-Origin-Embedder-Policy: require-corp` on `index.html` (and `sw.js`) | the game runs on wasm threads, which need `SharedArrayBuffer`, which needs a cross-origin isolated page | `crossOriginIsolated` is `true` in the console; `webdoctor.py` |
| `Cross-Origin-Resource-Policy: cross-origin` on every file (the templates and serve.py send it); files on another origin than the page (a CDN) also need `Access-Control-Allow-Origin: *` (or the page's origin), and the containers `Access-Control-Expose-Headers: Content-Range` | a cross-origin isolated page on another origin can show the game in an iframe only when the game's files allow it (`cross-origin`, not `same-origin`). The game's own page needs nothing more for files on its own origin, under COEP too; it fetches the game's files with CORS, so a file on another origin needs `Access-Control-Allow-Origin`, which CORP does not replace, and the engine reads each container range's `Content-Range`, which CORS hides unless it is exposed | `curl -sS -H "Origin: <page origin>" -D - -o /dev/null <file url>` (a CORS GET that prints the headers); `webdoctor.py` checks the `.wasm`'s origin and CORS |
| `Content-Type`: `application/wasm` for `.wasm`, `text/javascript` for `.js`, `application/json` for `.json`, `application/octet-stream` for `.ucas`, `.utoc`, `.pak` | streaming wasm compile needs the wasm type; the browser refuses scripts with a wrong type under `nosniff` (the page then stops with "<Game> can't start on this site" and names the files) | `curl -sS -D - -o /dev/null <url>` (a GET that prints the headers) |
| **Byte ranges answered 206** with the raw bytes (`Content-Range`, no `Content-Encoding`) | the engine reads containers in ranges (IoStore); a compressed range breaks its reads | `curl -sS -r 0-99 -D - -o /dev/null <url>/<Project>/Content/Paks/<container>.ucas` (206, `Content-Range: bytes 0-99/<size>`) |
| **No on-the-fly compression** of the containers, the wasm or the scripts | the host would compress ranges, and recompress big files on every request | the response to a Range request has no `Content-Encoding` |
| `Cache-Control: no-cache` on every URL | the service worker versions every file by its sha1 (`wasm-cache.json`), so URLs are stable and must revalidate; `immutable` would pin old files | `curl -sS -D - -o /dev/null <url>` |
| Optional: the `.br` siblings for whole-file GETs | UAT writes `<file>.br` (Brotli) beside the big files; serving it with `Content-Encoding: br` and `Vary: Accept-Encoding` to a GET without `Range` that accepts `br` cuts the download about threefold | `curl -sS -H "Accept-Encoding: br" -D - -o /dev/null <url>/<Project>/Binaries/Wasm/<Game>.wasm` shows `content-encoding: br` |
| Files up to the largest in the stage (often 100-300 MB for the wasm or a container) | some hosts cap a file (Cloudflare Pages: 25 MiB) | the deploy plan checks each host's limits |

The engine's copies of these rules, ready to use:

| Host | File (in `Engine/Platforms/Wasm/Build/Tools/deploy/templates/` unless noted) |
|---|---|
| nginx | `nginx.conf` (server block; `brotli_static` with ngx_brotli for the `.br` files) |
| Apache | `.htaccess` (mod_headers, mod_mime, mod_rewrite for the `.br` files) |
| IIS | `web.config` |
| Netlify | `netlify.toml` |
| Cloudflare Pages, S3 + CloudFront response headers policy | `_headers` (also staged at the stage root) |
| Cloudflare R2 behind a Worker | `Build/Tools/deploy/worker.js` (whole-file GETs get the `.br` object, Range reads the raw object) |

**A host that cannot send headers** (GitHub Pages, some portals): set **Inject isolation headers** in Project Settings >
Platforms > Wasm (`bInjectIsolationHeaders`, meta `ue-sw-isolation`). The service worker then adds COOP, COEP and CORP to the
game's own responses and the page reloads once. Ranges and MIME types still have to be right.

### Cross-origin isolation by host

Without isolation the page stops at "Checking the browser" with "The page is not cross-origin isolated..." (`wasm-compat.js`).
Only Cloudflare Pages-style hosts read `_headers`; elsewhere the same two headers come from the host's own setting:

| Host | How the page gets isolated |
|---|---|
| Local test: `Build/Tools/web/serve.py`, UAT `-run`, the packaged `Play_<Project>` launcher | sends COOP, COEP and CORP itself |
| nginx, Apache, IIS, Netlify | the templates above (`nginx.conf`, `.htaccess`, `web.config`, `netlify.toml`) |
| Cloudflare Pages, S3 + CloudFront | `_headers` (staged at the stage root; CloudFront: a response headers policy with the same rules) |
| itch.io (HTML project) | **Edit game > Embed options > SharedArrayBuffer support**, save, reload. `_headers` and the service worker fallback do not help there: the game runs in an iframe on the itch.io page, and itch.io isolates both only with this option. Check that the option stayed on after saving (the new-project form has dropped it). |
| Other portals that embed the game in an iframe | the portal's cross-origin isolation or SharedArrayBuffer option, if it has one; without one the game cannot run there |
| A host with no header control that serves the page at the top level (GitHub Pages, a plain bucket) | **Inject isolation headers** (`bInjectIsolationHeaders`, meta `ue-sw-isolation` 1): the service worker adds the headers, and the page reloads once |
| Your own page embedding the game in an iframe | isolate the embedding page too (COOP and COEP), and give the iframe `allow="cross-origin-isolated"`; the game's host must send `Cross-Origin-Resource-Policy: cross-origin` (the templates and serve.py do), or the browser blocks the frame with no message |

A frame is cross-origin isolated only when the page around it is, so nothing the game's own files do (headers, `_headers`,
the service worker fallback) isolates a game shown inside a portal's iframe. The message says when the page is in a frame,
and names the parent's origin where the browser gives it. Check with `crossOriginIsolated` in the console of the game's own
frame (in Chrome's DevTools console, pick the frame in the context menu), or `webdoctor.py` for a top-level page.

## 2. The service worker and updates

- `sw.js` caches every file listed in `wasm-cache.json` by its sha1 (Cache Storage, one cache per page scope). A new deploy
  writes a new `wasm-cache.json`; the next page load fetches only the files whose sha1 changed.
- A tab that is still open on the old build keeps reading its own files: the worker prunes only files no live page lists.
  So **keep the previous deploy's files online** until such tabs are gone (the plan's `--keep`, default one earlier prefix).
- **Kill switch:** serve `wasm-cache.json` as `{"sw": "off"}` and on every visitor's next load the page and its worker delete
  the folder's data cache and the worker steps aside (`PAGE SW_OFF` in the console says what the page deleted).
  On a host that relies on **Inject isolation headers**, the game does not start while the kill switch is on: there the worker
  is what isolates the page, so visitors get the compatibility message (the page still deletes its folder's data cache) until
  `wasm-cache.json` lists the files again.
  `serve.py` still serves such a stage (the game's `.js` and `.wasm` by the names `index.html` gives), so it can be tried locally.
- The worker's scope is the stage folder: two games on one host live in two folders and keep separate caches.

## 3. Deploy by prefix: atomic switch, rollback

Upload each build to a new folder (a **prefix**, for example the engine and game commits or a date), never over the live one.
Then switch the site to it in one step: a symlink (`/srv/game/current -> /srv/game/<prefix>`), the CDN's origin path, or the
Worker's `DEPLOY` variable. Visitors get either the whole old build or the whole new one. **Rollback** is the same switch back
to the previous prefix. Delete prefixes older than the ones you keep.

## 4. The plan, from UAT or by hand

```bat
:: package and plan in one command (UAT's Deploy step runs deploy.py; nothing is uploaded)
RunUAT.bat BuildCookRun -project=<P>.uproject -platform=Wasm -clientconfig=Shipping -build -cook -stage -pak -iostore ^
  -package -archive -archivedirectory=<out> -deploy -WasmHost=static -WasmDeployPrefix=<id> [-WasmDeployPrevious=<live id>]
:: the same plan for any packaged folder (a stage command without -package leaves it without its lists)
python Engine\Platforms\Wasm\Build\Tools\deploy\deploy.py --stage <out>\Wasm --host static --prefix <id> --previous <live id> --out <plan folder>
```

`-WasmHost=` takes `static`, `pages`, `r2worker`, `s3cf`, `netlify` or `zip`; `-WasmDeployOut=` changes the plan folder
(default `<Project>/Saved/Wasm/Deploy/<prefix>`). The plan (`deploy-plan.txt`, `deploy-plan.json` and the host's snippet):

1. **Release scan** (`release_scan.py`) of every public file: build-machine paths, user names, host names, keys and tokens,
   absolute source paths, debug files. Any finding blocks the plan (UAT fails). Package with `-clientconfig=Shipping` for a
   public build: Development builds carry source paths and are blocked on purpose.
2. **Objects:** every public file under `<prefix>/` with its content type and cache rule, the `.br` objects where the host
   serves them; what never goes up (symbols, UAT manifests, `.tps` records) is in `<out>\Wasm-Debug`
   ([Shipping.md](Shipping.md)).
3. **Host limits:** bytes per file and file count.
4. **Switch, rollback, cleanup** steps for this host.
5. **The host configuration snippet**, copied next to the plan.

## 5. Check before and after

```bat
:: before: the stage itself (manifests, sha1s, .br siblings, no debug files, the release scan)
python Engine\Platforms\Wasm\Build\Tools\deploy\check_stage.py <out>\Wasm
:: after: the live host, read-only GET (headers, types, 206 ranges without Content-Encoding, .br, isolation);
:: give it the URL players open, page arguments included (it judges what the host serves there, not <prefix>/index.html)
python Engine\Platforms\Wasm\Build\Tools\deploy\webdoctor.py https://game.example.com/<prefix>/
:: and a real boot in Chrome against the URL
python Engine\Platforms\Wasm\Build\Tools\web\webrun.py run --url https://game.example.com/<prefix>/index.html --fixture boot --out <dir>
```

## 6. Host notes

- **nginx / Apache / IIS:** the `static` profile; no file limit. Turn off gzip/deflate for the game's files.
- **Precompressed `.gz` files** (`gzip_static`, a CDN's stored objects): compress each file as one gzip member (`gzip -k`).
  A file of several members (`bgzip`, `pigz --independent`, `cat a.gz b.gz`) is valid gzip, but Chromium and Firefox decode
  only its first member and drop the rest, so the page gets a cut file; `webdoctor.py` reports the bytes after the first member.
- **Query strings and URL rules:** with its data cache the page asks every listed file at `<url>?v=<sha1>`, and without it
  (`?sw=0`, `{"sw": "off"}`) at the bare URL; the engine's fallback file backend asks `<root>//<path below the root>`. A CDN
  or firewall rule that refuses unknown query strings, or a path rule that does not match those shapes, breaks the game;
  `webdoctor.py` asks the same URLs.
- **Cloudflare Pages:** 25 MiB per file and 20,000 files; Range requests get 200 with the whole body, so the page relies on its
  service worker; Pages compresses at the edge (no `.br` objects). Large stages fit better on R2 behind `worker.js`.
- **S3 + CloudFront:** a response headers policy carries the `_headers` rules; CloudFront compresses only 1 KB-10 MB files;
  the origin path selects the prefix.
- **Portals that take a zip** (`zip`): the portal must send COOP/COEP (itch.io: its SharedArrayBuffer support option, see
  [Cross-origin isolation by host](#cross-origin-isolation-by-host)); the isolation fallback above helps only on a page the
  portal does not show inside its own iframe.
- **Embedding in another site:** the embedding page must be cross-origin isolated too, the iframe needs
  `allow="cross-origin-isolated"`, and the game's files need `Cross-Origin-Resource-Policy: cross-origin` (the templates send it).
