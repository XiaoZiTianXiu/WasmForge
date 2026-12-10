// Test only, never staged: an init script (run_page.py --init-script fault_wasmmemory.js) that makes the page's
// new WebAssembly.Memory(...) throw as a browser does when it will not reserve a memory (WebKit on an iPhone: "RangeError: Out of
// memory", UE-413253). Armed by the page's query failWasmMemory=<key>:<value>,... (any of them; a memory is refused when any rule
// matches it):
//   above:<MB>      refuse a memory whose maximum (or, without one, its initial size) is over <MB> MB: the reservation
//   initabove:<MB>  refuse a memory whose initial size is over <MB> MB: the committed part
//   first:<N>       refuse the first N memories asked for, whatever their size (a reloaded tab whose earlier page's memory is not
//                   released yet)
//   all:1           refuse every memory
//   text:<webkit|v8|string>  the refusal: WebKit's RangeError "Out of memory" (default), V8's "WebAssembly.Memory(): could not
//                   allocate memory", or SpiderMonkey's thrown string "out of memory"
// Any other key refuses to arm (FAULT wasmmemory not armed). Every memory asked for is logged, armed or not, with
// ?logWasmMemory=1 or failWasmMemory: FAULT wasmmemory ask {"n":1,"initial_mb":512,"maximum_mb":4096,"shared":true,...} then
// FAULT wasmmemory refused|made ... ; the page's Workers are counted at that moment (workers_alive) from the page's own count.
(() => {
  const query = new URLSearchParams(location.search);
  const spec = query.get('failWasmMemory');
  const logOnly = query.get('logWasmMemory') === '1';
  if (!spec && !logOnly) return;
  if (typeof WebAssembly !== 'object' || typeof WebAssembly.Memory !== 'function') return;
  const rules = {};
  let bad = '';
  for (const part of (spec || '').split(',').filter(Boolean)) {
    const [k, v] = part.split(':');
    if (!['above', 'initabove', 'first', 'all', 'text'].includes(k) || v === undefined) { bad = part; break; }
    rules[k] = k === 'text' ? v : Number(v);
    if (k !== 'text' && !Number.isFinite(rules[k])) { bad = part; break; }
  }
  if (bad) { console.log('FAULT wasmmemory not armed: ' + bad); return; }
  const Original = WebAssembly.Memory;
  const MB = 1048576, PAGE = 65536;
  let n = 0;
  const refusal = () => rules.text === 'string' ? 'out of memory'
    : new RangeError(rules.text === 'v8' ? 'WebAssembly.Memory(): could not allocate memory' : 'Out of memory');
  WebAssembly.Memory = new Proxy(Original, {
    construct(target, args, newTarget) {
      n++;
      const d = args[0] || {};
      const initialMb = Number(d.initial) * PAGE / MB;
      const maximumMb = d.maximum === undefined ? null : Number(d.maximum) * PAGE / MB;
      const workers = window.ueWorkers ? window.ueWorkers.alive : null;
      const ask = { n, initial_mb: initialMb, maximum_mb: maximumMb, shared: !!d.shared, address: d.address || 'i32', workers_alive: workers,
        t_ms: Math.round(performance.now()), from: (new Error().stack || '').split('\n').slice(2, 4).map((s) => s.trim().replace(/\?[^:)]*/, '')).join(' < ') };
      console.log('FAULT wasmmemory ask ' + JSON.stringify(ask));
      const reserve = maximumMb === null ? initialMb : maximumMb;
      const refuse = spec && (rules.all === 1 || (rules.first !== undefined && n <= rules.first)
        || (rules.above !== undefined && reserve > rules.above) || (rules.initabove !== undefined && initialMb > rules.initabove));
      if (refuse) {
        console.log('FAULT wasmmemory refused ' + JSON.stringify({ n, initial_mb: initialMb, maximum_mb: maximumMb, rules }));
        throw refusal();
      }
      const memory = Reflect.construct(target, args, newTarget);
      console.log('FAULT wasmmemory made ' + JSON.stringify({ n, initial_mb: initialMb, maximum_mb: maximumMb }));
      return memory;
    },
  });
  console.log('FAULT wasmmemory armed ' + JSON.stringify(spec ? rules : { log: 1 }));
})();
