const enc=new TextEncoder(), dec=new TextDecoder();
export const pitch=m=>['C','C#','D','D#','E','F','F#','G','G#','A','A#','B'][m%12]+(Math.floor(m/12)-1);

export function readProject(text) {
  const bad=()=>{throw Error('Invalid SoundTaker project. Open an unmodified .stk file and its WAV.');};
  const lines=text.trim().split(/\r?\n/);
  const version=lines.shift().match(/^SoundTakerProject ([12])$/)?.[1];
  if (!version) bad();
  let name;
  try {
    name=JSON.parse(lines.shift());
    if(version==='2') JSON.parse(lines.shift());
  } catch {bad();}
  if(typeof name!=='string'||!name) bad();
  const [hz,len,hash,...rest]=(lines.shift()||'').split(/\s+/);
  const rate=Number(hz), frames=Number(len), count=Number(lines.shift());
  if(rest.length||![44100,48000].includes(rate)||!Number.isInteger(frames)||frames<=0||
    frames>rate*1200||!/^\d{1,20}$/.test(hash)||count!==lines.length||count>100000) bad();
  let end=0;
  const notes=lines.map(line=>{
    const values=line.trim().split(/\s+/).map(Number);
    const [s,e,m,c,review,edit]=values;
    if(values.length!==6||![s,e,m].every(Number.isInteger)||s<end||s>=e||e>frames||
      m<0||m>127||!Number.isFinite(c)||![0,1].includes(review)||![0,1].includes(edit)) bad();
    end=e;
    return {s,e,m,c,review,edit};
  });
  return {name:name.split(/[\\/]/).pop(),rate,frames,hash,notes};
}

function wav({samples,rate,wav}) {
  if(wav) return wav;
  const bytes=new Uint8Array(44+samples.length*2), view=new DataView(bytes.buffer);
  bytes.set(enc.encode('RIFF    WAVEfmt '));
  bytes.set(enc.encode('data'),36);
  for(const [p,n] of [[4,bytes.length-8],[16,16],[20,65537],[24,rate],[28,rate*2],[32,1048578],[40,bytes.length-44]])
    view.setUint32(p,n,true);
  samples.forEach((s,i)=>view.setInt16(44+i*2,Math.round(s*32768),true));
  return bytes;
}

function midi(notes,rate) {
  const track=[0,255,81,3,7,161,32];
  let time=0;
  function event(t,cmd,m,velocity) {
    let delta=t-time;
    const bytes=[delta&127];
    while((delta>>>=7)>0) bytes.unshift((delta&127)|128);
    track.push(...bytes,cmd,m,velocity);
    time=t;
  }
  const ends=new Uint32Array(128), events=[];
  for(const {s,e,m} of notes) {
    const start=Math.max(ends[m],Math.round(s*1920/rate));
    ends[m]=Math.max(start+1,Math.round(e*1920/rate));
    events.push([start,144,m,80],[ends[m],128,m,0]);
  }
  events.sort((a,b)=>a[0]-b[0]||a[1]-b[1]||a[2]-b[2]);
  for(const item of events) event(...item);
  track.push(0,255,47,0);
  const out=new Uint8Array(22+track.length);
  out.set([77,84,104,100,0,0,0,6,0,0,0,1,3,192,77,84,114,107]);
  new DataView(out.buffer).setUint32(18,track.length);
  out.set(track,22);
  return out;
}

const table=Uint32Array.from({length:256},(_,v)=>{
  for(let i=0;i<8;i++) v=(v>>>1)^((v&1)?0xedb88320:0);
  return v;
});
function crc(data) {
  let value=-1;
  for(let i=0;i<data.length;i++) value=table[(value^data[i])&255]^(value>>>8);
  return (~value)>>>0;
}
const u16=n=>[n&255,(n>>>8)&255], u32=n=>[...u16(n),...u16(n>>>16)];

// Store only. Keep large WAV data in its own Blob part.
function archive(files) {
  const parts=[], directory=[];
  let offset=0;
  for(const [filename,data] of files) {
    const name=enc.encode(filename);
    const meta=[20,0,0,8,0,0,0,0,33,0,...u32(crc(data)),...u32(data.length),...u32(data.length),...u16(name.length),0,0];
    const header=new Uint8Array([80,75,3,4,...meta,...name]);
    directory.push(80,75,1,2,20,0,...meta,0,0,0,0,0,0,0,0,0,0,...u32(offset),...name);
    parts.push(header,data);
    offset+=header.length+data.length;
  }
  parts.push(new Uint8Array([...directory,80,75,5,6,0,0,0,0,...u16(files.length),...u16(files.length),
    ...u32(directory.length),...u32(offset),0,0]));
  return new Blob(parts,{type:'application/zip'});
}

// Read only the two needed entries, entirely in memory. Never extract paths.
export function unpack(buffer) {
  const v=new DataView(buffer), u=p=>v.getUint32(p,true), h=p=>v.getUint16(p,true);
  let p=0, project, audio;
  for(let i=0;i<10 && p+30<=buffer.byteLength && u(p)===0x04034b50;i++) {
    const n=u(p+18), nameEnd=p+30+h(p+26), start=nameEnd+h(p+28);
    if((h(p+6)&~2048)||h(p+8)||start+n>buffer.byteLength||u(p+22)!==n) break;
    const name=dec.decode(new Uint8Array(buffer,p+30,h(p+26)));
    const data=new Uint8Array(buffer,start,n);
    if(crc(data)!==u(p+14)) throw Error('Damaged project ZIP. Try the original file.');
    if(name.endsWith('.stk')&&n<=16000000) project=readProject(dec.decode(data));
    if(name.endsWith('.wav')) audio=data.slice().buffer;
    p=start+n;
  }
  if(!project||!audio) throw Error('Choose a SoundTaker ZIP or extract your .stk and WAV and open them together.');
  return {project,audio};
}

// Keep the LMMS grid and octave-shifted tracks identical to write_lmms.
function lmms(notes,rate) {
  const shift=m=>m<12?12:m>119?-12:0;
  const tick=t=>Math.round(t*96/rate);
  const xml=[`<?xml version="1.0"?>
<!DOCTYPE lmms-project>
<lmms-project type="song" creator="LMMS" version="1.0" creatorversion="1.2.2">
<head masterpitch="0" mastervol="100" bpm="120" timesig_numerator="4" timesig_denominator="4"/>
<song><trackcontainer type="song" width="800" height="350" visible="1">
`];
  for(const octave of [0,12,-12]) {
    const track=notes.filter(n=>shift(n.m)===octave);
    if(!track.length&&(notes.length||octave)) continue;
    xml.push(`<track type="0" name="SoundTaker" muted="0"><instrumenttrack pan="0" pitch="0" basenote="`,57+octave,`" vol="100" fxch="0"><instrument name="tripleoscillator"><tripleoscillator vol0="50" vol1="0" vol2="0" coarse0="0" wavetype0="0"/></instrument></instrumenttrack>
<pattern type="1" steps="16" name="SoundTaker" muted="0" pos="0">
`);
    const ends=new Array(128).fill(0);
    for(const {m,s,e} of track) {
      const start=Math.max(ends[m],tick(s));
      ends[m]=Math.max(start+1,tick(e));
      xml.push(`<note pan="0" key="${m-12+octave}" vol="100" len="${ends[m]-start}" pos="${start}"/>\n`);
    }
    xml.push(`</pattern></track>
`);
  }
  xml.push(`</trackcontainer></song></lmms-project>
`);
  return xml.join('');
}

export function download(doc,format) {
  const {name,notes,fingerprint,rate,samples,channels,channel}=doc;
  let stem=Array.from(name.replace(/\.[^.]+$/,'').replace(/[<>:"/\\|?*\x00-\x1f]/g,'_')).slice(0,55).join('').trim()||'recording';
  if(/^(con|prn|aux|nul|com\d|lpt\d)(\.|$)/i.test(stem)) stem='_'+stem;
  const sec=t=>(t/rate).toFixed(6);
  const review=n=>n.review?'unstable_pitch':'';
  function file(ext) {
    let data;
    switch(ext) {
      case 'wav': data=wav(doc); break;
      case 'mmp': data=lmms(notes,rate); break;
      case 'mid': data=midi(notes,rate); break;
      case 'stk': data=['SoundTakerProject 1',JSON.stringify(stem+'.wav'),
        [rate,samples.length,fingerprint].join(' '),notes.length,
        ...notes.map(n=>[n.s,n.e,n.m,n.c,n.review,n.edit].join(' '))].join('\n')+'\n'; break;
      case 'json': data=JSON.stringify({schema_version:1,engine_version:'0.1.0',
        source:{filename:name,sample_rate:rate,sample_count:samples.length,channels,selected_channel:channel},
        analysis:{detector:'mpm',sample_rate:48000,frame_samples:2048,hop_samples:240,tuning_hz:440,
          min_hz:75,max_hz:1400,min_note_ms:60,sensitivity:0.5},label_offset_seconds:0,
        notes:notes.map(n=>({start_sample:n.s,end_sample:n.e,midi:n.m,deviation_cents:n.c,
          origin:n.edit?'edited':'detector',review:review(n)||null}))},null,2); break;
      case 'csv': data='start_sample,end_sample,sample_rate,start_s,end_s,midi,note,cents,review\n'+
        notes.map(n=>[n.s,n.e,rate,sec(n.s),sec(n.e),n.m,pitch(n.m),n.c.toFixed(6),review(n)].join(',')+'\n').join(''); break;
      default: data=(ext==='txt'?'Start (s)\tEnd (s)\tNote\n':'')+
        notes.map(n=>sec(n.s)+'\t'+sec(n.e)+'\t'+pitch(n.m)+'\n').join('');
    }
    return [stem+'.'+ext,typeof data==='string'?enc.encode(data):data];
  }
  const formats=['stk','wav'];
  if(format==='all') formats.push('mid','mmp','csv','json','txt','labels.txt');
  const [filename,blob]=['all','project'].includes(format)
    ?[stem+'-'+format+'.zip',archive(formats.map(file))]:file(format);
  const link=document.createElement('a');
  link.download=filename;
  link.href=URL.createObjectURL(blob instanceof Blob?blob:new Blob([blob]));
  link.click();
  setTimeout(()=>URL.revokeObjectURL(link.href),60000);
  return filename;
}
