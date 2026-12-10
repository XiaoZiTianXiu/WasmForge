// Copyright Epic Games, Inc. All Rights Reserved.
// Use of this file is governed by the Unreal Engine End User License Agreement in LICENSE.txt (https://www.unrealengine.com/eula), unless a custom license from Epic governs your use.
// Licensed under the terms of a valid Unreal Engine license agreement,
//   and the separate 'Unreal Engine End User License Agreement for Publishing'.

// binkwasm_library.js - the host services libBink*Wasm.a imports, implemented on top of Emscripten.
//
// Add it to your emcc link line:   emcc ... libBink2Wasm.a --js-library binkwasm_library.js
//
// Files are the ones in Emscripten's file system (so --preload-file / --embed-file / FS.writeFile all work), the timer is
// epoch time (one clock on the main thread and every worker), and audio is a Web Audio AudioWorklet: it plays on
// the browser's audio thread from a queue of its own and asks for more through its message port, and each request
// is answered with a pull from Bink's ring buffer through the three bink_wasm_audio_* exports.  A page that can't
// run a worklet (not https or localhost, or blob: scripts refused) gets a ScriptProcessorNode that pulls from the
// ring in its callback.  Keep this in step with binkwasm_host.h and binkwasm.js.
//
// The same file serves libBink*Wasm64.a (-sMEMORY64): the __sig of each function tells Emscripten which
// parameters are pointers, so they arrive here as Numbers in both builds.
//
// Programs linked with -pthread (and -sPROXY_TO_PTHREAD, where all of Bink runs on a worker) work too: the
// audio functions are proxied to the main thread, the only place a browser allows Web Audio, and the worklet's
// requests are answered there, out of Bink's ring in the shared memory.

mergeInto(LibraryManager.library, {

  // ---- timer / cpu

  // performance.now() alone counts from each thread's own start (a worker's starts when the worker is made), so the
  //   audio callback on the main thread and Bink on a worker would disagree; the origin makes them one clock.
  //   The dependency is the library's ABI export (BINK_WASM_ABI_SYMBOL in binkwasm_host.h): this file linked with a
  //   libBink*Wasm.a built for a different ABI fails with an undefined symbol.
  bink_wasm_now__deps: ['bink_wasm_abi_4'],
  bink_wasm_now__sig: 'd',
  bink_wasm_now: function () {
    return performance.timeOrigin + performance.now();
  },

  bink_wasm_cpu_count__sig: 'i',
  bink_wasm_cpu_count: function () {
    return (typeof navigator !== 'undefined' && navigator.hardwareConcurrency) | 0;
  },

  // iOS and iPadOS, in any browser (they are all WebKit there).  Asked on the browser's main thread: an iPad says
  //   it is a Mac and only its touch points tell them apart, which a Worker's navigator doesn't have.
  bink_wasm_is_ios__proxy: 'sync',
  bink_wasm_is_ios__sig: 'i',
  bink_wasm_is_ios: function () {
    if (typeof navigator === 'undefined') {
      return 0;
    }
    var ua = navigator.userAgent || '';
    return (/iPhone|iPad|iPod/.test(ua) || (/Macintosh/.test(ua) && navigator.maxTouchPoints > 1)) ? 1 : 0;
  },

  // ---- files (Emscripten's file system)

#if typeof WASMFS != 'undefined' && WASMFS

  // WasmFS (-sWASMFS, which Unreal uses) keeps its files and streams in the wasm: its C entry points are called
  //   with the handle, on the thread that asks. A read lands straight in Bink's buffer - nothing is copied through
  //   a view of the memory, which a read that grows the memory would detach. The dependencies are what exports the
  //   entry points, so the program needs no -sFORCE_FILESYSTEM. Their errors are negative numbers.
  bink_wasm_file_open__deps: ['_wasmfs_open'],
  bink_wasm_file_open__sig: 'ip',
  bink_wasm_file_open: function (namePtr) {
    var fd = __wasmfs_open(namePtr, 0, 0);   // read only
    return (fd > 0) ? fd : 0;
  },

  // the size comes from fstat, whose st_size is 64-bit (the seek entry point returns the position as a C int,
  //   which can't hold a file of 2 GB or more)
  bink_wasm_file_size__deps: ['__syscall_fstat64', '$withStackSave', '$stackAlloc', '$readI53FromI64'],
  bink_wasm_file_size__sig: 'di',
  bink_wasm_file_size: function (fd) {
    return withStackSave(function () {
      var statBuf = stackAlloc({{{ C_STRUCTS.stat.__size__ }}});
      if (___syscall_fstat64(fd, statBuf) != 0) {
        return 0;
      }
      return {{{ makeGetValue('statBuf', C_STRUCTS.stat.st_size, 'i53') }}};
    });
  },

  bink_wasm_file_read__deps: ['_wasmfs_read'],
  bink_wasm_file_read__sig: 'iipi',
  bink_wasm_file_read: function (fd, dest, count) {
    var got = __wasmfs_read(fd, dest, count);
    return (got > 0) ? got : 0;
  },

  bink_wasm_file_seek__deps: ['_wasmfs_llseek'],
  bink_wasm_file_seek__sig: 'vid',
  bink_wasm_file_seek: function (fd, pos) {
    __wasmfs_llseek(fd, {{{ splitI64('pos') }}}, 0);
  },

  bink_wasm_file_close__deps: ['_wasmfs_close'],
  bink_wasm_file_close__sig: 'vi',
  bink_wasm_file_close: function (fd) {
    __wasmfs_close(fd);
  },

#else

  // The JS FS keeps its streams in JS (FS.getStream), on the browser's main thread only: in a program with
  //   threads the five file functions are run there (__proxy; it does nothing in a program without threads).
  //   Its errors are thrown, and none may unwind through the wasm code that called in.
  bink_wasm_file_open__deps: ['$FS'],
  bink_wasm_file_open__proxy: 'sync',
  bink_wasm_file_open__sig: 'ip',
  bink_wasm_file_open: function (namePtr) {
    try {
      var stream = FS.open(UTF8ToString(namePtr), 'r');
      return stream.fd;
    } catch (e) {
      return 0;
    }
  },

  // the position comes from a seek of 0 from the current one
  bink_wasm_file_size__deps: ['$FS'],
  bink_wasm_file_size__proxy: 'sync',
  bink_wasm_file_size__sig: 'di',
  bink_wasm_file_size: function (fd) {
    var stream = FS.getStream(fd);
    if (!stream) {
      return 0;
    }
    try {
      var pos = FS.llseek(stream, 0, 1);
      var size = FS.llseek(stream, 0, 2);
      FS.llseek(stream, pos, 0);
      return size;
    } catch (e) {
      return 0;
    }
  },

  bink_wasm_file_read__deps: ['$FS'],
  bink_wasm_file_read__proxy: 'sync',
  bink_wasm_file_read__sig: 'iipi',
  bink_wasm_file_read: function (fd, dest, count) {
    var stream = FS.getStream(fd);
    if (!stream) {
      return 0;
    }
    try {
      return FS.read(stream, HEAPU8, dest, count);
    } catch (e) {
      return 0;
    }
  },

  bink_wasm_file_seek__deps: ['$FS'],
  bink_wasm_file_seek__proxy: 'sync',
  bink_wasm_file_seek__sig: 'vid',
  bink_wasm_file_seek: function (fd, pos) {
    var stream = FS.getStream(fd);
    if (stream) {
      try {
        FS.llseek(stream, pos, 0);
      } catch (e) {
      }
    }
  },

  bink_wasm_file_close__deps: ['$FS'],
  bink_wasm_file_close__proxy: 'sync',
  bink_wasm_file_close__sig: 'vi',
  bink_wasm_file_close: function (fd) {
    var stream = FS.getStream(fd);
    if (stream) {
      try {
        FS.close(stream);
      } catch (e) {
      }
    }
  },

#endif

  // ---- Web Audio

  // Browsers only let a page start audio once the user has tapped, clicked or pressed a key on it (the autoplay policy).
  //   The page's gestures are watched from the moment the module is set up, so that a gesture at any time - before or
  //   after the movie opens - starts the sound: a context opened after one is resumed at once, one opened before it is
  //   resumed inside the gesture handler itself.  Which event counts differs by browser: iOS Safari does not accept
  //   pointerdown (a resume() there stays pending and the context stays suspended) but does accept touchend and click.
  //   So all four events are watched and the listeners stay until the context actually runs; the first gesture that
  //   finds it running removes them.  BinkWebAudioControl(1) from the app's own handler still works the same way for
  //   apps that want to pick the moment.
  $BinkWebAudio__postset: 'BinkWebAudio.watchGesture();',
  $BinkWebAudio: {
    context: null,
    node: null,         // the AudioWorkletNode or ScriptProcessorNode, null while the worklet's module loads
    worklet: false,     // node is an AudioWorkletNode
    channels: 0,
    queueFrames: 0,     // what Bink asked the output to keep queued
    posted: 0,          // frames posted to the worklet so far
    lastGot: 0,         // frames the latest reply brought it
    rendered: 0,        // frames the worklet had played at its last request
    frame: 0,           // the context's frame count at that request
    lead: -1,           // seconds from the context's clock to when the ScriptProcessor's current buffer plays (-1 = not known)
    settleSeconds: 0.2, // how long a new context renders before the first pull (see feed)
    gestured: false,
    wantOn: true,       // Bink's last bink_wasm_audio_control request: a gesture never undoes an off request
    events: ['pointerdown', 'touchend', 'click', 'keydown'],
    handler: null,

    watchGesture: function () {
      if (typeof document === 'undefined') {
        return;
      }
      BinkWebAudio.handler = function () {
        BinkWebAudio.gestured = true;
        var context = BinkWebAudio.context;
        if (context && context.state === 'running') {
          BinkWebAudio.unwatchGesture();
          return;
        }
        BinkWebAudio.resumeIfAllowed();
      };
      for (var i = 0; i < BinkWebAudio.events.length; ++i) {
        document.addEventListener(BinkWebAudio.events[i], BinkWebAudio.handler, true);
      }
    },

    unwatchGesture: function () {
      if (BinkWebAudio.handler && typeof document !== 'undefined') {
        for (var i = 0; i < BinkWebAudio.events.length; ++i) {
          document.removeEventListener(BinkWebAudio.events[i], BinkWebAudio.handler, true);
        }
      }
      BinkWebAudio.handler = null;
    },

    // resume(), suspend() and close() of an AudioContext return a promise, which rejects when the context closes
    //   first or is closed already.  Nobody waits on them here and nothing is to be done then.  (An old WebKit
    //   returns nothing.)
    quiet: function (promise) {
      if (promise && promise.then) {
        promise.then(null, function () {});
      }
    },

    // closes the output.  A worklet module still loading finds the context changed and starts nothing
    close: function () {
      var context = BinkWebAudio.context;
      var node = BinkWebAudio.node;
      if (context) {
        BinkWebAudio.context = null;
        BinkWebAudio.node = null;
        if (node) {
          if (BinkWebAudio.worklet) {
            node['port'].onmessage = null;
          } else {
            node.onaudioprocess = null;   // a callback already queued must not pull once this returns
          }
          node.disconnect();
        }
        BinkWebAudio.quiet(context.close());
      }
    },

    // a resume() (on true) or suspend() was started.  Sound may have been switched the other way before it
    //   finishes (the context still shows its old state until then, so that call did nothing): when it has
    //   finished, the context is brought to what was asked for last
    settle: function (promise, on) {
      var context = BinkWebAudio.context;
      BinkWebAudio.quiet(promise);
      if (promise && promise.then) {
        var settled = function () {
          if (BinkWebAudio.context === context && BinkWebAudio.wantOn !== on) {
            BinkWebAudio.applyWanted();
          }
        };
        promise.then(settled, settled);
      }
    },

    // 'interrupted' is Safari's: a context made before the page's first gesture, or one another application has
    //   taken the output from.  It needs a resume() like a suspended one
    applyWanted: function () {
      var context = BinkWebAudio.context;
      if (BinkWebAudio.wantOn) {
        if (context.state === 'suspended' || context.state === 'interrupted') {
          BinkWebAudio.settle(context.resume(), true);
        }
      } else if (context.state === 'running' || context.state === 'interrupted') {
        BinkWebAudio.settle(context.suspend(), false);
      }
    },

    resumeIfAllowed: function () {
      if (BinkWebAudio.gestured && BinkWebAudio.wantOn && BinkWebAudio.context) {
        BinkWebAudio.applyWanted();
      }
    },

    // the ring is read on the main thread; in a -pthread build the memory may have grown since this thread last
    //   looked, in which case the cached HEAPF32 view is stale
    heapF32: function () {
      if (typeof wasmMemory !== 'undefined' && HEAPF32.buffer !== wasmMemory.buffer) {
        return new Float32Array(wasmMemory.buffer);
      }
      return HEAPF32;
    },

    // A pointer that an export returned, as an offset into the memory.  A wasm32 pointer is a signed 32-bit value on
    //   this side (negative from 2 GiB up), a wasm64 one a BigInt
    address: function (ptr) {
      if (typeof ptr === 'bigint') {
        return Number(ptr);
      }
      return (ptr < 0) ? ptr + 4294967296 : ptr;
    },

    // The AudioWorkletProcessor that plays Bink's sound, as source text: it is loaded onto the audio thread from a
    //   Blob URL, so there is no second file to ship.  It keeps a ring of `target` frames per channel and plays from
    //   it in process(), which the browser calls for every render quantum (128 frames).  When `ask` frames or more
    //   are missing and no request is out it posts one, and the reply's frames go on the end of the ring.  An empty
    //   reply (Bink has nothing: priming, paused) holds the next request back for as long as `ask` frames take, so
    //   an idle output does not spin.  process() copies out of rings made at the start: garbage on the audio thread
    //   is a dropout.  flowing = frames have come since the queue last ran dry; dry = it ran dry after that and
    //   none have come since: the frames of silence played while dry are counted in gap, which goes out with the
    //   next request, less what a reply says the host has told Bink of already (counted).
    //   Keep it the same as the copy in binkwasm.js.
    workletSource: function () {
      return [
        'class BinkAudio extends AudioWorkletProcessor {',
        '  constructor(options) {',
        '    super();',
        '    const o = options.processorOptions;',
        '    this.cap = o.target;',
        '    this.ask = o.ask;',
        '    this.rings = [];',
        '    for (let c = 0; c < o.channels; ++c) {',
        '      this.rings.push(new Float32Array(this.cap));',
        '    }',
        '    this.pos = 0;',
        '    this.queued = 0;',
        '    this.rendered = 0;',
        '    this.waiting = false;',
        '    this.hold = 0;',
        '    this.flowing = false;',
        '    this.dry = false;',
        '    this.gap = 0;',
        '    this.port.onmessage = (e) => {',
        '      this.take(e.data);',
        '    };',
        '  }',
        '  take(reply) {',
        '    const frames = Math.min(reply.frames, this.cap - this.queued);',
        '    let at = this.pos + this.queued;',
        '    if (at >= this.cap) {',
        '      at -= this.cap;',
        '    }',
        '    for (let c = 0; c < this.rings.length; ++c) {',
        '      const ring = this.rings[c];',
        '      const from = c * reply.stride;',
        '      let w = at;',
        '      for (let i = 0; i < frames; ++i) {',
        '        ring[w] = reply.data[from + i];',
        '        if (++w === this.cap) {',
        '          w = 0;',
        '        }',
        '      }',
        '    }',
        '    if (reply.counted) {',
        '      this.gap -= Math.min(this.gap, reply.counted);',
        '    }',
        '    this.queued += frames;',
        '    this.waiting = false;',
        '    if (frames > 0) {',
        '      this.flowing = true;',
        '      this.dry = false;',
        '    }',
        '    this.hold = (frames > 0) ? 0 : this.ask / 128;',
        '  }',
        '  process(inputs, outputs) {',
        '    const out = outputs[0];',
        '    const want = out[0].length;',
        '    const frames = Math.min(want, this.queued);',
        '    for (let c = 0; c < out.length && c < this.rings.length; ++c) {',
        '      const ring = this.rings[c];',
        '      const dest = out[c];',
        '      let r = this.pos;',
        '      for (let i = 0; i < frames; ++i) {',
        '        dest[i] = ring[r];',
        '        if (++r === this.cap) {',
        '          r = 0;',
        '        }',
        '      }',
        '    }',
        '    this.pos = (this.pos + frames) % this.cap;',
        '    this.queued -= frames;',
        '    this.rendered += frames;',
        '    if (frames < want) {',
        '      if (this.flowing) {',
        '        this.dry = true;',
        '        this.flowing = false;',
        '      }',
        '      if (this.dry) {',
        '        this.gap += want - frames;',
        '      }',
        '    }',
        '    if (this.hold > 0) {',
        '      --this.hold;',
        '    } else if (!this.waiting && this.cap - this.queued >= this.ask) {',
        '      this.waiting = true;',
        '      this.port.postMessage({ need: this.cap - this.queued, queued: this.queued, rendered: this.rendered,',
        '                              frame: currentFrame + want, gap: this.gap });',
        '      this.gap = 0;',
        '    }',
        '    return true;',
        '  }',
        '}',
        'registerProcessor("bink-audio", BinkAudio);',
      ].join('\n');
    },

    // the worklet node: its queue holds queueFrames, rounded up to whole render quanta of 128 frames, and it asks
    //   for more whenever about an eighth of that is missing
    startWorklet: function (context) {
      var target = Math.ceil(BinkWebAudio.queueFrames / 128) * 128;
      var ask = Math.max(1, Math.round(target / 8 / 128)) * 128;
      var WorkletNode = self['AudioWorkletNode'];
      var node = new WorkletNode(context, 'bink-audio', {
        'numberOfInputs': 0,
        'numberOfOutputs': 1,
        'outputChannelCount': [BinkWebAudio.channels],
        'processorOptions': { 'channels': BinkWebAudio.channels, 'target': target, 'ask': ask }
      });
      node['port'].onmessage = function (event) {
        if (BinkWebAudio.context === context) {   // else closed while the request was on its way
          BinkWebAudio.feed(event.data);
        }
      };
      node.connect(context.destination);
      BinkWebAudio.node = node;
      BinkWebAudio.worklet = true;
    },

    // answers one request from the worklet, { need, queued, rendered, frame, gap }: need is the room in its queue
    //   and queued what is in it; rendered is how many frames it has played and frame the context's frame count
    //   at that moment (see bink_wasm_audio_latency_ms); gap is how many frames of silence it has played with its
    //   queue run dry since its last request.
    //   The reply is { frames, stride, data, counted }: data holds channel ch's frames at ch * stride; counted is
    //   the silence since the request that Bink has been told of here
    feed: function (request) {
      // An AudioContext's first moments mislead: it renders a burst, pauses while the device starts, and its output
      //   latency is still climbing from zero.  Bink sets its clock by the first pull, so there is none until the
      //   context has rendered settleSeconds: Bink is not asked, so it goes on waiting for the output to start, and
      //   the worklet plays silence
      if (request['frame'] < BinkWebAudio.settleSeconds * BinkWebAudio.context.sampleRate) {
        BinkWebAudio.node['port'].postMessage({ 'frames': 0 });
        return;
      }

      var chans = BinkWebAudio.channels;
      var need = request['need'];
      BinkWebAudio.rendered = request['rendered'];
      BinkWebAudio.frame = request['frame'];

      // the queue ran dry and that many frames of silence went out.  Its sound ended before what the reply to
      //   the last request brought, and Bink is told before this pull moves on
      if (request['gap']) {
        _bink_wasm_audio_dropped_out(request['gap'], BinkWebAudio.lastGot);
      }

      // the request waited (the page's thread was held up) and the worklet has since played all it had queued and
      //   then silence.  Bink is told of the silence so far, so this pull already begins past the sound that
      //   belonged there; the worklet takes as much off the count it reports next
      var late = 0;
      if (request['queued'] > 0) {
        late = Math.round(BinkWebAudio.context.currentTime * BinkWebAudio.context.sampleRate) - request['frame'] - request['queued'];
        if (late > 2 * 128) {
          _bink_wasm_audio_dropped_out(late, 0);
        } else {
          late = 0;
        }
      }

      var data = null;
      var got = 0;
      var avail = _bink_wasm_audio_frames_avail(0);
      while (got < need && avail > 0) {
        if (avail > need - got) {
          avail = need - got;
        }
        if (!data) {
          data = new Float32Array(need * chans);
        }
        var heap = BinkWebAudio.heapF32();
        for (var ch = 0; ch < chans; ++ch) {
          var ptr = BinkWebAudio.address(_bink_wasm_audio_buffer_ptr(ch));
          if (ptr !== 0) {   // 0 = more speakers than Bink channels: that channel stays silent
            var idx = ptr / 4;
            data.set(heap.subarray(idx, idx + avail), ch * need + got);
          }
        }
        got += avail;
        avail = _bink_wasm_audio_frames_avail(avail);
      }

      BinkWebAudio.lastGot = got;
      BinkWebAudio.posted += got;
      if (got > 0) {
        BinkWebAudio.node['port'].postMessage({ 'frames': got, 'stride': need, 'data': data, 'counted': late }, [data.buffer]);
      } else {
        BinkWebAudio.node['port'].postMessage({ 'frames': 0, 'counted': late });
      }
    },

    // the output for a page that can't run a worklet: a ScriptProcessorNode pulls from Bink's ring in its callback,
    //   on the browser's main thread.  Returns false if the browser refuses the node
    startScriptProcessor: function (context) {
      // callback size: the power of two at or above half the queue, within what the API allows (the node plays one
      //   buffer while it renders the next, so it holds two)
      var size = 256;
      while (size < BinkWebAudio.queueFrames / 2 && size < 2048) {
        size *= 2;
      }

      var node = null;
      try {
        node = context.createScriptProcessor(size, 0, BinkWebAudio.channels);
      } catch (e) {
        return false;
      }
      node.onaudioprocess = function (event) {
        var output = event.outputBuffer;
        var chans = output.numberOfChannels;
        var channelData = new Array(chans);
        for (var ch = 0; ch < chans; ++ch) {
          channelData[ch] = output.getChannelData(ch);
        }

        // a context that has only just started (see feed): Bink is not asked and this buffer is silence
        if (context.currentTime < BinkWebAudio.settleSeconds) {
          for (var s = 0; s < chans; ++s) {
            channelData[s].fill(0);
          }
          return;
        }

        // the callback says when its buffer plays: that far ahead of the context's clock is what the node holds
        //   (see bink_wasm_audio_latency_ms, which the pull asks)
        BinkWebAudio.lead = (event.playbackTime > 0) ? Math.max(0, event.playbackTime - context.currentTime) : -1;

        var heap = BinkWebAudio.heapF32();
        var start = 0;
        var left = output.length;
        var avail = _bink_wasm_audio_frames_avail(0);

        while (left > 0) {
          if (avail === 0) {
            for (var c = 0; c < chans; ++c) {
              channelData[c].fill(0, start);
            }
            _bink_wasm_audio_dropped_out(left, 0);   // the rest of this buffer is silence, from the read position
            break;
          }
          if (avail > left) {
            avail = left;
          }
          for (var k = 0; k < chans; ++k) {
            var ptr = BinkWebAudio.address(_bink_wasm_audio_buffer_ptr(k));
            if (ptr === 0) {
              channelData[k].fill(0, start, start + avail);   // more speakers than Bink channels
            } else {
              var idx = ptr / 4;
              channelData[k].set(heap.subarray(idx, idx + avail), start);
            }
          }
          left -= avail;
          start += avail;
          avail = _bink_wasm_audio_frames_avail(avail);
        }
      };

      node.connect(context.destination);
      BinkWebAudio.node = node;
      return true;
    },
  },

  // the three Bink exports the pump calls are dependencies, so that emcc keeps them without the program having to
  //   list them in EXPORTED_FUNCTIONS
  bink_wasm_audio_open__deps: ['$BinkWebAudio', 'bink_wasm_audio_frames_avail', 'bink_wasm_audio_buffer_ptr', 'bink_wasm_audio_dropped_out'],
  bink_wasm_audio_open__proxy: 'sync',
  bink_wasm_audio_open__sig: 'iiii',
  bink_wasm_audio_open: function (sampleRate, numChannels, queueFrames) {
    var Context = (typeof AudioContext !== 'undefined') ? AudioContext :
                  (typeof webkitAudioContext !== 'undefined') ? webkitAudioContext : null;
    if (!Context) {
      return 0;
    }

    // this runs inside a wasm import: an exception here (a rate the browser refuses, audio blocked by policy)
    //   must become "no sound", not unwind through the wasm code
    var context = null;
    try {
      context = new Context({ sampleRate: sampleRate, latencyHint: 'interactive' });
    } catch (e) {
      return 0;
    }

    BinkWebAudio.node = null;
    BinkWebAudio.worklet = false;
    BinkWebAudio.channels = numChannels;
    BinkWebAudio.queueFrames = queueFrames;
    BinkWebAudio.posted = 0;
    BinkWebAudio.lastGot = 0;
    BinkWebAudio.lead = -1;
    BinkWebAudio.rendered = 0;
    BinkWebAudio.frame = 0;

    // the worklet's module loads asynchronously: it starts pulling once it has, unless the output was closed in
    //   the meantime.  A page that refuses the module gets the ScriptProcessorNode
    var loading = null;
    var url = null;
    try {
      var worklet = context['audioWorklet'];
      if (worklet && self['AudioWorkletNode']) {
        url = URL.createObjectURL(new Blob([BinkWebAudio.workletSource()], { type: 'text/javascript' }));
        loading = worklet['addModule'](url);
      }
    } catch (e) {
      loading = null;
    }

    if (loading) {
      loading.then(function () {
        if (BinkWebAudio.context === context) {
          BinkWebAudio.startWorklet(context);
        }
      }).then(null, function () {
        // a page that refuses the ScriptProcessorNode too has no output: the context is closed rather than
        //   left open with nothing playing it
        if (BinkWebAudio.context === context && !BinkWebAudio.startScriptProcessor(context)) {
          BinkWebAudio.close();
        }
      }).then(function () {
        URL.revokeObjectURL(url);
      });
    } else {
      if (url) {
        URL.revokeObjectURL(url);
      }
      if (!BinkWebAudio.startScriptProcessor(context)) {
        BinkWebAudio.quiet(context.close());
        return 0;
      }
    }

    BinkWebAudio.context = context;
    BinkWebAudio.wantOn = true;
    BinkWebAudio.resumeIfAllowed();
    return 1;
  },

  bink_wasm_audio_close__deps: ['$BinkWebAudio'],
  bink_wasm_audio_close__proxy: 'sync',
  bink_wasm_audio_close__sig: 'v',
  bink_wasm_audio_close: function () {
    BinkWebAudio.close();
  },

  bink_wasm_audio_control__deps: ['$BinkWebAudio'],
  bink_wasm_audio_control__proxy: 'sync',
  bink_wasm_audio_control__sig: 'ii',
  bink_wasm_audio_control: function (onoff) {
    var context = BinkWebAudio.context;
    if (!context) {
      return 0;
    }
    BinkWebAudio.wantOn = !!onoff;
    if (context.state === 'running' || context.state === 'suspended' || context.state === 'interrupted') {
      BinkWebAudio.applyWanted();      // a resume starts the sound if the page has had a user gesture
      return 1;
    }
    return 0;
  },

  bink_wasm_audio_latency_ms__deps: ['$BinkWebAudio'],
  bink_wasm_audio_latency_ms__proxy: 'sync',
  bink_wasm_audio_latency_ms__sig: 'i',
  bink_wasm_audio_latency_ms: function () {
    var context = BinkWebAudio.context;
    var node = BinkWebAudio.node;
    if (!context || !node) {
      return 0;
    }
    // the frames the output already holds, then the browser's own output path.  The worklet holds what has been
    //   posted to it less what it has played, and it has played its last count plus what the context has rendered
    //   since.  The ScriptProcessor holds what lies between the context's clock and the time its callback's buffer
    //   plays; where a browser doesn't say, the buffer it is playing and the one rendered ahead of it
    var rate = context.sampleRate;
    var held;
    if (BinkWebAudio.worklet) {
      var since = Math.max(0, Math.round(context.currentTime * rate) - BinkWebAudio.frame);
      held = BinkWebAudio.posted - Math.min(BinkWebAudio.posted, BinkWebAudio.rendered + since);
    } else {
      held = (BinkWebAudio.lead >= 0) ? BinkWebAudio.lead * rate : 2 * node.bufferSize;
    }
    return Math.round((held / rate + (context.outputLatency || context.baseLatency || 0)) * 1000);
  },
});
