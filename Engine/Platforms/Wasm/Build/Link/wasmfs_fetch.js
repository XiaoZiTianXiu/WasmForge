/**
 * @license
 * Copyright 2022 The Emscripten Authors
 * SPDX-License-Identifier: MIT
 *
 * Modified by Epic Games, Inc.: WasmFS's fetch backend (emscripten 6.0.10 src/lib/libwasmfs_fetch.js), replaced through
 * --js-library (WasmToolChain.cs). Changes from the original:
 *
 * 1. A file read whole (not more than two chunks) was later read again chunk by chunk. getFileRange computed its chunk
 *    numbers with the backend's chunk size (1 MiB) while the stored entry used the whole file as its one chunk, so a read
 *    past 1 MiB of a 1-2 MiB file issued a ranged GET that replaced chunk 0 with its first MiB, and read() (using the stored
 *    chunk size) then copied only that MiB: the rest of the read was left unwritten (a measured run: a large game
 *    .upluginmanifest, 1.27 MB, failed to parse; DefaultGameplayTags.ini at 1.65 MB was exposed too). Now the stored
 *    entry's chunk size is used once the file is known.
 * 2. The first access is one ranged GET of the first two chunks (size from Content-Range; 416 is an empty file) instead of
 *    a HEAD and then a GET (measured: one request fewer per file at startup).
 * 3. freeFile deletes the entry (it set it to undefined, so `file in` stayed true for a later file at the same address).
 * 4. UE 5.9 change: an IoStore container (.ucas) is never fetched whole for its size. Its first access asks for one byte (the
 *    size comes from Content-Range) and each read then fetches only the chunks it covers. The engine reads containers in
 *    ranges (WasmPlatformIoDispatcher.cpp), but the two-chunk first GET of change 2 downloaded a container of up to two
 *    chunks whole when it was mounted, before anything read its data, and the first two chunks of every larger one.
 * 5. UE 5.9 change: a write to a fetch-backed file returns EROFS instead of undefined (the write hook, below), so writing below
 *    a read-only root fails softly instead of aborting the calling thread.
 * 6. UE 5.9 change: a read whose fetch fails for any reason but a 404 is tried again twice (after 0.25 and 0.5 s), and a read
 *    that still fails logs why. The engine's IoStore retries a failed read at once (WasmPlatformIoDispatcher.cpp,
 *    ReadFromFile: 10 tries), so a passing failure (a dropped connection, the service worker restarting, a fetch the browser
 *    refused under memory pressure) failed all of them within a few ms, and the game stopped with "I/O Error '(Read Error)'"
 *    and no cause in the log. An iPhone going into a match reported that error for a ShaderCode chunk; its cause is unknown.
 */

addToLibrary({
  $wasmFS$JSMemoryRanges: {},

  _wasmfs_create_fetch_backend_js__deps: [
    '$wasmFS$backends',
    '$wasmFS$JSMemoryRanges',
    '_wasmfs_fetch_get_file_url',
    '_wasmfs_fetch_get_chunk_size',
  ],
  _wasmfs_create_fetch_backend_js: async function(backend) {
    function fileUrlOf(file) {
      var fileUrl = UTF8ToString(__wasmfs_fetch_get_file_url(file));
      if (fileUrl.indexOf('://') !== -1) {
        return fileUrl;
      }
      try {
        return new URL(fileUrl, self.location.origin).toString();
      } catch (_e) {
        throw {status: 404};
      }
    }

    // The first access of each file, shared by every call that arrives while it is in flight: a second GET would store a
    // second info object over the first, orphaning the chunks that the first call goes on to fetch into it.
    // Resolves to true when the file is complete (nothing more to read for this call)
    var firstAccesses = {};
    async function firstAccess(file, url) {
      // First access: one ranged GET of the first two chunks; of an IoStore container only its first byte, for its size
      // (change 4)
      var chunkSize = __wasmfs_fetch_get_chunk_size(file);
      var sizeOnly = /\.ucas(?:$|[?#])/i.test(url);
      var first = await fetch(url, {headers: {'Range': `bytes=0-${sizeOnly ? 0 : chunkSize * 2 - 1}`}});
      if (first.status == 416) {
        wasmFS$JSMemoryRanges[file] = {size: 0, chunks: [new Uint8Array(0)], chunkSize: 1};
        return true;
      }
      if (!first.ok) {
        throw first;
      }
      var data = new Uint8Array(await first.arrayBuffer());
      var range = first.status == 206 ? /^bytes 0-\d+\/(\d+)$/.exec(first.headers.get('Content-Range') || '') : null;
      if (first.status == 206 && !range) {
        console.error(`WasmFS fetch: ${url} asked bytes 0-${chunkSize * 2 - 1}, got ${first.headers.get('Content-Range')}`);
        throw {status: 0};
      }
      var total = range ? parseInt(range[1], 10) : data.byteLength;
      if (total <= data.byteLength) {
        // The whole file: one chunk
        wasmFS$JSMemoryRanges[file] = {size: data.byteLength, chunks: [data], chunkSize: Math.max(1, data.byteLength)};
        return true;
      }
      if (sizeOnly) {
        // The size only: the caller fetches the chunks it covers, if any
        wasmFS$JSMemoryRanges[file] = {size: total, chunks: [], chunkSize};
        return;
      }
      // A short 206 (fewer bytes than asked and than the file has) keeps only the whole chunks it
      // carries; a partial chunk marked present would be read as the file's bytes (silent corruption)
      var expected = Math.min(chunkSize * 2, total);
      if (data.byteLength < expected && data.byteLength < chunkSize) {
        console.error(`WasmFS fetch: ${url} asked bytes 0-${expected - 1}, got ${data.byteLength} bytes`);
        throw {status: 0};
      }
      var chunks = [data.slice(0, chunkSize)];
      if (data.byteLength >= expected) {
        chunks.push(data.slice(chunkSize, expected));
      }
      wasmFS$JSMemoryRanges[file] = {size: total, chunks, chunkSize};
    }

    // Makes sure the chunks covering [offset, offset+len) are in JS memory
    async function getFileRange(file, offset, len) {
      var url = fileUrlOf(file);
      offset ??= 0;
      var info = wasmFS$JSMemoryRanges[file];
      if (!info) {
        var pending = firstAccesses[file] ??= firstAccess(file, url).finally(() => { delete firstAccesses[file]; });
        if (await pending) {
          return;
        }
        info = wasmFS$JSMemoryRanges[file];
      }
      var size = info.size;
      var chunkSize = info.chunkSize;
      len ??= chunkSize;
      len = Math.min(len, size - offset);
      if (len <= 0) {
        return;
      }
      // Math.floor, not | 0: offsets of 2 GiB and more overflow a 32-bit integer
      var firstChunk = Math.floor(offset / chunkSize);
      var lastChunk = Math.floor((offset + len - 1) / chunkSize);
      var allPresent = true;
      for (var i = firstChunk; i <= lastChunk; i++) {
        if (!info.chunks[i]) {
          allPresent = false;
          break;
        }
      }
      if (allPresent) {
        return;
      }
      // One request for every chunk the read needs, up to the last byte of the last chunk
      var start = firstChunk * chunkSize;
      var end = Math.min((lastChunk + 1) * chunkSize, size);
      var response = await fetch(url, {headers: {'Range': `bytes=${start}-${end - 1}`}});
      if (!response.ok) {
        throw response;
      }
      var bytes = new Uint8Array(await response.arrayBuffer());
      // A measured run read a corrupt .ucas: only a 206 whose Content-Range starts at `start` and covers the range is
      // sliced as asked; a 200 of the whole file (a host that ignores Range) is cut to the range; anything else is an error
      var got = response.status == 206 ? /^bytes (\d+)-(\d+)\//.exec(response.headers.get('Content-Range') || '') : null;
      if (got) {
        if (parseInt(got[1], 10) != start || bytes.byteLength < end - start) {
          console.error(`WasmFS fetch: ${url} asked bytes ${start}-${end - 1}, got ${response.headers.get('Content-Range')} (${bytes.byteLength} bytes)`);
          throw {status: 0};
        }
      } else if (response.status == 200 && bytes.byteLength == size) {
        bytes = bytes.subarray(start, end);
      } else {
        console.error(`WasmFS fetch: ${url} asked bytes ${start}-${end - 1}, got status ${response.status} with ${bytes.byteLength} bytes`);
        throw {status: 0};
      }
      for (i = firstChunk; i <= lastChunk; i++) {
        info.chunks[i] = bytes.slice(i * chunkSize - start, (i + 1) * chunkSize - start);
      }
    }

    wasmFS$backends[backend] = {
      allocFile: async (file) => { /* nop */ },
      freeFile: async (file) => {
        delete wasmFS$JSMemoryRanges[file];
      },

      // UE 5.9 change (5): the backend is read-only. A write fails with EROFS, so the caller's write fails like any other failed
      // write; the original returned undefined, which WasmFS cannot convert to its result and which ended the calling thread.
      write: async (file, buffer, length, offset) => {
        return -{{{ cDefs.EROFS }}};
      },

      read: async (file, buffer, length, offset) => {
        if (offset < 0 || length <= 0) {
          return 0;
        }
        // Change 6: a failure other than a 404 is tried again twice before the read fails
        for (var attempt = 0; ; attempt++) {
          try {
            await getFileRange(file, offset || 0, length);
            break;
          } catch (failedResponse) {
            if (failedResponse.status === 404) {
              return -{{{ cDefs.ENOENT }}};
            }
            var why = failedResponse && failedResponse.status !== undefined ? `status ${failedResponse.status}` : String(failedResponse);
            if (attempt >= 2) {
              console.warn(`WasmFS fetch: read of ${UTF8ToString(__wasmfs_fetch_get_file_url(file))} at ${offset}+${length} failed (${why}) after ${attempt + 1} tries`);
              return -{{{ cDefs.EBADF }}};
            }
            await new Promise((resolve) => setTimeout(resolve, 250 * (attempt + 1)));
          }
        }
        var info = wasmFS$JSMemoryRanges[file];
        length = Math.min(length, info.size - offset);
        if (length <= 0) {
          return 0;
        }
        var chunkSize = info.chunkSize;
        var firstChunk = Math.floor(offset / chunkSize);
        var lastChunk = Math.floor((offset + length - 1) / chunkSize);
        var readLength = 0;
        for (var i = firstChunk; i <= lastChunk; i++) {
          var chunk = info.chunks[i];
          var chunkStart = i * chunkSize;
          var start = Math.max(chunkStart, offset);
          var end = Math.min(chunkStart + chunkSize, offset + length);
          HEAPU8.set(chunk.subarray(start - chunkStart, end - chunkStart), buffer + (start - offset));
          readLength = end - offset;
        }
        return readLength;
      },
      getSize: async (file) => {
        try {
          await getFileRange(file, 0, 0);
        } catch (failedResponse) {
          return 0;
        }
        return wasmFS$JSMemoryRanges[file].size;
      },
    };
  },
});
