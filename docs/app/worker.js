// One worker per recording. No files, network services or process environment
// are exposed to the WASI build. Terminating the worker cancels a long analysis.
self.onmessage = async ({data: {samples, rate, project}}) => {
  try {
    let wasm;
    const wasi_snapshot_preview1 = {
      environ_get: () => 0,
      environ_sizes_get(a, b) {
        const view = new DataView(wasm.memory.buffer);
        view.setUint32(a, 0, true);
        view.setUint32(b, 0, true);
        return 0;
      },
      fd_close: () => 8, fd_seek: () => 8, fd_write: () => 8,
      proc_exit: () => { throw Error('The analysis stopped. Try a shorter recording.'); },
      random_get(p, n) {
        for (let i = 0; i < n; i += 65536)
          crypto.getRandomValues(new Uint8Array(wasm.memory.buffer, p+i, Math.min(n-i, 65536)));
        return 0;
      }
    };
    const response = await fetch('./engine.wasm');
    if (!response.ok) throw Error('Cannot open the pitch engine. Reconnect and reload the app.');
    const {instance} = await WebAssembly.instantiate(await response.arrayBuffer(), {wasi_snapshot_preview1});
    wasm = instance.exports;
    wasm._initialize();
    const p = wasm.prepare(samples.length);
    if (!p) throw Error('Choose a recording up to 20 minutes long.');
    new Float32Array(wasm.memory.buffer, p, samples.length).set(samples);
    const fingerprint = BigInt.asUintN(64, wasm.fingerprint()).toString();
    if (project) {
      if (project.hash !== fingerprint || project.frames !== samples.length || project.rate !== rate)
        throw Error('This WAV does not match the saved project. Open the project again with its original WAV.');
      self.postMessage({notes: project.notes, fingerprint});
      return;
    }
    const count = wasm.analyze(rate);
    const out = new Float64Array(wasm.memory.buffer, wasm.results(), count*5);
    const notes = [];
    for (let i = 0; i < out.length; i += 5)
      notes.push({s:out[i], e:out[i+1], m:out[i+2], c:out[i+3], review:out[i+4], edit:0});
    self.postMessage({notes, fingerprint});
  } catch (e) {
    self.postMessage({error: e instanceof WebAssembly.CompileError
      ? 'This browser cannot load the pitch engine. Try a current browser with WebAssembly SIMD.'
      : e.message || 'Analysis failed. Try a shorter WAV file.'});
  }
};
