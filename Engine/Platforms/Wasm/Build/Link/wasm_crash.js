// Copyright Epic Games, Inc. All Rights Reserved.
// Use of this file is governed by the Unreal Engine End User License Agreement in LICENSE.txt (https://www.unrealengine.com/eula), unless a custom license from Epic governs your use.
// The crash report's hook in every pthread Worker (Engine/Platforms/Wasm/Docs/CrashReporting.md). A wasm trap or an abort that
// ends a pthread (the game thread is one: PROXY_TO_PTHREAD) reaches the page only as the Worker's error event, which carries
// the message but not the stack, and Emscripten prints the stack only with ASSERTIONS (not in Shipping). This library's postset
// runs wherever the glue runs, so in each Worker it listens for the exception that ends the thread and hands its stack to the
// page through printErr, which Emscripten forwards to the main thread: one 'UE_CRASH_STACK <json>' line (message, stack).
// The page (Build/Template/wasm-loader.js, wasm-play.js) builds the report's call stack from it and, with error reports on,
// stops on the line of a wasm trap or an abort.
// WasmToolChain.cs links it (--js-library, DEFAULT_LIBRARY_FUNCS_TO_INCLUDE=$ueCrashStackHook).

addToLibrary({
  $ueCrashStackHook__postset: 'ueCrashStackHook();',
  $ueCrashStackHook: () => {
    // V8 keeps 10 frames of a stack by default, which the crash path's own frames and the JavaScript frames above the wasm
    // ones use up (a check() kept 4 engine frames): 64 here, in every thread, for the engine's emscripten_get_callstack and for
    // the exceptions below (V8 only; other engines ignore it)
    if (typeof Error.stackTraceLimit == 'number' && Error.stackTraceLimit < 64) Error.stackTraceLimit = 64;
    if (!ENVIRONMENT_IS_PTHREAD || typeof self == 'undefined' || !self.addEventListener) return;
    self.addEventListener('error', (event) => {
      try {
        var error = event.error;
        var stack = error && error.stack ? String(error.stack) : '';
        // (a long message comes first in the stack: its head, then the frames, so the frames are not cut off)
        if (stack.length > 32768) {
          // (the first frame line after the message: "    at ..." or "name@url:line:column", not a frame-shaped line or an @
          // in the message)
          var skip = Math.min(stack.length, String((error && error.message) || '').length);
          var found = stack.slice(skip).search(/\n\s*at |\n[^\n\s]*@[^\n\s]*:\d+(?::\d+)?(?:\n|$)/);
          var frames = found < 0 ? -1 : found + skip;
          stack = frames > 4096 ? stack.slice(0, 4096) + stack.slice(frames, frames + 28672) : stack.slice(0, 32768);
        }
        // trap: a WebAssembly.RuntimeError (a wasm trap, or Emscripten's abort), or an uncaught WebAssembly.Exception
        // when -WasmExceptions is enabled; decode C++ exception type/what() when getExceptionMessage is exported.
        var trap = !!(error && typeof WebAssembly == 'object' && WebAssembly.RuntimeError && error instanceof WebAssembly.RuntimeError);
        var message = String(event.message || error || '');
        if (error && typeof WebAssembly == 'object' && typeof WebAssembly.Exception == 'function' && error instanceof WebAssembly.Exception) {
          trap = true;
          var getExMsg = typeof getExceptionMessage == 'function'
            ? getExceptionMessage
            : (typeof Module == 'object' && typeof Module.getExceptionMessage == 'function' ? Module.getExceptionMessage : null);
          if (getExMsg) {
            try {
              var decoded = getExMsg(error);
              if (Array.isArray(decoded)) {
                message = 'Uncaught C++ exception [' + String(decoded[0] || 'unknown') + ']: ' + String(decoded[1] || '');
              }
            } catch (decodeErr) {
              message = 'Uncaught non-C++ WebAssembly.Exception (e.g. __c_longjmp): ' + message;
            }
          }
        }
        err('UE_CRASH_STACK ' + JSON.stringify({ message: message.slice(0, 16384), stack: stack, trap: trap }));
      } catch (e) {
        // the report goes without this stack
      }
    });
  },
});
