// Keep the native PCM path sample-exact, including the channel choice for
// inverted stereo. Compressed formats use the browser's installed decoders.
const MAX_SECONDS = 1200;
const validLength = (n, rate) => {
  if (!n || n > MAX_SECONDS * rate) throw Error('Choose a nonempty recording up to 20 minutes long.');
};

function pcm(buffer) {
  if (buffer.byteLength < 44) return null;
  const view = new DataView(buffer);
  const u32 = p => view.getUint32(p,true);
  const u16 = p => view.getUint16(p,true);
  if (u32(0) !== 0x46464952 || u32(8) !== 0x45564157) return null;
  let fmt, offset, size;
  const end = u32(4) + 8;
  if (end > buffer.byteLength) throw Error('The WAV file is incomplete.');
  for (let i=12; i+8<=end;) {
    const tag = u32(i), n = u32(i+4);
    if (i+8+n > end) throw Error('The WAV file is damaged.');
    if (tag === 0x20746d66 && n >= 16 && !fmt) fmt = i+8;
    if (tag === 0x61746164 && !offset) { offset = i+8; size = n; }
    i += 8+n+(n%2);
  }
  if (!fmt || !size) throw Error('The WAV file contains no audio.');
  const channels = u16(fmt+2), rate = u32(fmt+4), width = u16(fmt+14)/8;
  if (u16(fmt)!==1 || ![1,2].includes(channels) || ![44100,48000].includes(rate)
      || ![2,3].includes(width)) return null;
  const stride = width*channels;
  if (size%stride || u16(fmt+12)!==stride) throw Error('Incomplete WAV frames.');
  validLength(size/stride, rate);
  const samples = new Float32Array(size/stride);
  const value = width===2 ? p=>view.getInt16(p,true)/32768
    : p=>(view.getInt16(p+1,true)*256+view.getUint8(p))/8388608;
  let l=0, r=0, mix=0, channel='mono';
  for (let i=0, p=offset; i<samples.length; ++i,p+=stride) {
    const a=value(p);
    if (channels===1) { samples[i]=a; continue; }
    const b=value(p+width);
    const mid=(a+b)*0.5;
    samples[i]=mid;
    l+=a*a; r+=b*b; mix+=mid*mid;
  }
  if (channels===2) {
    channel='average';
    if (mix < 0.1*Math.max(l,r)) {
      channel=l>=r?'left':'right';
      const start=offset+(l>=r?0:width);
      for (let i=0; i<samples.length; ++i) samples[i]=value(start+i*stride);
    }
  }
  return {samples, rate, channels, channel, wav:new Uint8Array(buffer)};
}

export async function decode(buffer) {
  const direct=pcm(buffer);
  if (direct) return direct;
  const rate=48000;
  let audio;
  try {
    audio=await new OfflineAudioContext(1,1,rate).decodeAudioData(buffer);
  } catch {
    throw Error('No supported audio track found. For MP3 or MP4, try another browser or convert the clip to PCM WAV.');
  }
  validLength(audio.length,rate);
  const samples=audio.getChannelData(0);
  if (audio.numberOfChannels>1) {
    const right=audio.getChannelData(1);
    let l=0,r=0,mix=0;
    for(let i=0;i<samples.length;i++) {
      l+=samples[i]**2; r+=right[i]**2; mix+=((samples[i]+right[i])/2)**2;
    }
    if(mix<0.1*Math.max(l,r)) { if(r>l) samples.set(right); }
    else for(let i=0;i<samples.length;i++) samples[i]=(samples[i]+right[i])/2;
  }
  return portable(samples,rate);
}

// Quantize once so the saved companion WAV fingerprints exactly like playback.
function portable(samples,rate) {
  for(let i=0;i<samples.length;++i)
    // PCM stores a single zero. Normalize JS -0 before hashing the float bits.
    samples[i]=Math.max(-32768,Math.min(32767,Math.round(samples[i]*32768)))/32768 || 0;
  return {samples,rate,channel:'mono',channels:1};
}

export function example() {
  const rate=48000, samples=new Float32Array(rate*8);
  const melody=[52,55,59,64,62,59,57,55, 52,55,59,62,64,67,64,59,57,55,52];
  const lengths=[4,2,2,4,2,2,4,4, 4,2,2,4,2,2,4,4,4,4,8];
  let beat=0;
  melody.forEach((midi,n)=>{
    const freq=440*2**((midi-69)/12);
    const count=lengths[n]*rate/8;
    const gain=0.55+0.12*Math.cos(n*2);
    for(let i=0;i<count;i++) {
      const t=i/rate, a=2*Math.PI*freq*t;
      const env=Math.min(1,t*250,(count-i)/900)*Math.exp(-4*t);
      const pluck=Math.sin(a)+0.44*Math.sin(2*a)*Math.exp(-4*t)+0.23*Math.sin(3*a)*Math.exp(-8*t);
      samples[beat+i]=gain*env*pluck;
    }
    beat+=count;
  });
  return portable(samples,rate);
}

export function analyze(audio,project,signal) {
  return new Promise((resolve,reject)=>{
    const worker=new Worker(new URL('./worker.js',import.meta.url));
    function finish(result,error) {
      worker.terminate();
      signal.removeEventListener('abort', cancel);
      if(error) reject(error); else resolve(result);
    }
    function cancel() { finish(null,new DOMException('Cancelled','AbortError')); }
    signal.addEventListener('abort', cancel, {once:true});
    worker.onerror=()=>finish(null,Error('Could not load the transcription worker. Reload and try again.'));
    worker.onmessage=({data})=>finish(data,data.error && Error(data.error));
    worker.postMessage({samples:audio.samples,rate:audio.rate,project});
  });
}
