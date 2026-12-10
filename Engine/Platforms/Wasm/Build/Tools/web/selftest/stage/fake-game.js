// The run harness self-test: what the page and an engine build print in a real run, at 50x speed, from the ?args command line.
// Markers follow Engine/Extras/AgentTools/run/markers.py (UE_RUN ...); ?legacy=1 prints the older spellings
// instead, so the aliases are tested too. Switches read: -UERunExitAfterReady=<s> (else the run waits for the harness to stop
// it), -UERunFrameLog=/<Project>/Saved/Web/<file>, -UERunMarkerLog=..., -SelfTestFail=<what> (webgpu, abort, done1, stub),
// -SelfTestTier=<forward|deferred|desktop> (the web RHI's tier line).
(async () => {
  const query = new URLSearchParams(location.search);
  const legacy = query.get('legacy') === '1';
  const args = (query.get('args') || '').split(' ').filter(Boolean);
  const arg = (name) => { const a = args.find((x) => x.toLowerCase().startsWith('-' + name.toLowerCase() + '=')); return a ? a.split('=').slice(1).join('=') : null; };
  const speed = 50;
  let gameMs = performance.now();
  const markers = [];
  const frames = ['frame,t_ms,phase,FrameTime,GameThread,RenderThread,RHIThread,GPU'];
  const emit = (text) => { const line = `${text} t=${Math.round(gameMs)}`; console.log('LogRun: Display: ' + line); markers.push(line); };
  const sleep = (ms) => new Promise((r) => setTimeout(r, ms));
  const tick = async (seconds, phase) => {
    for (let left = seconds * 1000; left > 0;) { const ft = Math.random() < 0.01 ? 120 : 16.7; gameMs += ft; left -= ft;
      frames.push(`${frames.length},${gameMs.toFixed(1)},${phase},${ft},${ft * 0.6},${ft * 0.5},${ft * 0.3},${ft * 0.7}`); }
    await sleep(seconds * 1000 / speed);
  };
  const boot = (phase, ms) => emit(legacy ? `UE_BOOT ${phase} ${ms}` : `UE_RUN BOOT ${phase} ${ms}`);
  console.log('LOADTIME page ' + Math.round(performance.now()));
  boot('page', Math.round(gameMs));
  for (const [phase, cost] of [['wasm_compiled', 900], ['runtime_ready', 300], ['engine_preinit', 500], ['engine_init', 1500], ['map_loaded', 2500], ['first_frame', 200]]) {
    gameMs += cost; boot(phase, Math.round(gameMs)); await sleep(cost / speed);
  }
  const config = { build_config: 'Development', platform: 'Wasm', rhi: 'WebGPU (self-test)', map: '/Game/Web/Web_Empty', switches: {}, cvars: {} };
  console.log('LogRun: Display: UE_RUN CONFIG ' + JSON.stringify(config));
  const tier = arg('SelfTestTier');
  const platforms = { forward: 'SP_WEBGPU_ES3_1', deferred: 'SP_WEBGPU_ES3_1_DEFERRED', desktop: 'SP_WEBGPU_SM5' };
  if (tier) console.log(`LogWebGPU: Display: WebGPU tier: ${tier} (shader platform ${platforms[tier] || 'SP_UNKNOWN'}; asked project default; self-test)`);
  await tick(1, 'loading');
  emit(legacy ? `HARNESS READY ${Math.round(gameMs)}` : `UE_RUN READY ${Math.round(gameMs)}`);
  const fail = arg('SelfTestFail');
  if (fail === 'webgpu') console.log('WEBGPU ERROR self-test validation error');
  if (fail === 'stub') emit('UE_RUN STUB FSelfTest::Stubbed');
  if (fail === 'abort') { console.log('HARNESS ABORT self-test abort'); return; }
  const after = arg('UERunExitAfterReady');
  if (!after) { for (;;) { await tick(5, 'play'); } }  // the harness stops the run (stop_after_ready)
  await tick(Number(after), 'play');
  const root = await navigator.storage.getDirectory();
  const project = (arg('UERunFrameLog') || '/UE59WebTest/Saved/Web/framelog.csv').split('/Saved/')[0];
  const opfsName = (ue) => (ue || '').replace(project + '/Saved/', '').toLowerCase();
  for (const [ue, text] of [[arg('UERunFrameLog'), frames.join('\n') + '\n'], [arg('UERunMarkerLog'), markers.join('\n') + '\n']]) {
    if (!ue) continue;
    const parts = opfsName(ue).split('/').filter(Boolean); const name = parts.pop();
    let dir = root; for (const part of parts) dir = await dir.getDirectoryHandle(part, { create: true });
    const w = await (await dir.getFileHandle(name, { create: true })).createWritable(); await w.write(text); await w.close();
  }
  const code = fail === 'done1' ? 1 : 0;
  console.log(legacy ? `HARNESS EXIT ${code}` : `LogRun: Display: UE_RUN DONE ${code}`);
})();
