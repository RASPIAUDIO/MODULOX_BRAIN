import { waveId } from "./waves.mjs";

export const sequencerTypes = ["MIDI File", "Step Seq", "Euclidean"];
export const maxSequenceBytes = 65536;
const divisionNames=["1/32","1/16T","1/16","1/8T","1/8","1/4T","1/4","1/2","1 bar","2 bars"];
const parameter=(name,min,max,initial,unit="",choices)=>({name,min,max,initial,unit,...(choices?{choices}:{})});
const run=()=>parameter("Run",0,1,0,"",["Stop","Play"]);
const tempo=()=>parameter("Tempo",30,300,120,"BPM");
export const sequencerSpecs=[
  {type:"MIDI File",limit:1,inputs:0,controlOutput:true,midiOutputs:["Pitch","Velocity","Gate","Trigger"],parameters:[run(),tempo(),parameter("Loop",0,1,1)]},
  {type:"Euclidean",limit:1,inputs:0,controlOutput:true,midiOutputs:["Pitch","Velocity","Gate","Trigger"],parameters:[run(),tempo(),
    parameter("Steps",1,32,16),parameter("Pulses",0,32,5),parameter("Rotation",0,31,0),
    parameter("Division",0,9,2,"",divisionNames),parameter("Note",0,127,60),parameter("Velocity",1,127,100),parameter("Gate",1,100,50,"%")]},
  {type:"Step Seq",limit:1,inputs:0,inputChannels:0,outputChannels:1,sharedSource:true,parameters:[
    parameter("Page",0,2,0,"",["Grid","Chain","Transport"]),parameter("Pattern",0,3,0),parameter("Chain",0,2,0,"",["1","2","4"]),run(),tempo(),
    parameter("Division",0,9,2,"",divisionNames),parameter("Level",0,100,80,"%"),
    ...[1,2,3,4].map(i=>parameter(`${i} Level`,0,100,100,"%"))]},
];
export const patternsFor = node => node.patterns ?? Array.from({length:4},()=>[0,0,0,0]);
export const patchSamples = patch => patch.modules.flatMap(node => node.type === "Step Seq"
  ? (node.samples ?? []).flatMap((id,i)=>id ? [[id,node.sampleNames?.[i]]] : [])
  : ["Sampler","Granulizer"].includes(node.type) && node.sample ? [[node.sample,node.sampleName]] : []);
export const patchSequences = patch => patch.modules.filter(n=>n.type==="MIDI File" && n.sequence).map(n=>[n.sequence,n.sequenceName]);

export function validateSequence(data) {
  if (!(data instanceof Uint8Array) || data.length < 16 || data.length > maxSequenceBytes) throw new Error("Séquence MIDI trop volumineuse ou invalide.");
  const v=new DataView(data.buffer,data.byteOffset,data.byteLength), duration=v.getUint32(8,true),count=v.getUint32(12,true);
  if(new TextDecoder().decode(data.subarray(0,4))!=="MSEQ" || v.getUint32(4,true)!==1 || !duration || duration>960*3600 ||
    !count || count>(maxSequenceBytes-16)/8 || data.length!==16+count*8)throw new Error("Séquence MIDI invalide.");
  let previous=0,group=0,density=0;
  for(let i=0;i<count;i++) {
    const at=16+i*8,tick=v.getUint32(at,true);
    if(tick<previous||tick>=duration||data[at+4]>127||data[at+5]>127||data[at+6]>15||data[at+7])throw new Error("Événement MIDI invalide.");
    if(Math.floor(tick/4)!==group){group=Math.floor(tick/4);density=0;}
    if(++density>24)throw new Error("Fichier MIDI trop dense : 24 événements maximum par groupe de 4 ticks.");
    previous=tick;
  }
  return {duration,count};
}

// SMF 0/1, PPQN: merge tracks in tick order. Sustain is flattened into note
// lengths; patch MIDI Learn never receives file CC/program-change messages.
export async function readMidi(file) {
  if(file.size>4*1024*1024)throw new Error("Fichier MIDI trop volumineux (4 Mio maximum).");
  const buffer=await file.arrayBuffer(), v=new DataView(buffer),bytes=new Uint8Array(buffer);
  const text=(at,n)=>new TextDecoder().decode(bytes.subarray(at,at+n));
  const fail=()=>{throw new Error("Fichier MIDI invalide ou tronqué.");};
  if(bytes.length<14||text(0,4)!=="MThd")fail();
  const header=v.getUint32(4),format=v.getUint16(8),tracks=v.getUint16(10),ppqn=v.getUint16(12);
  if(header<6||8+header>bytes.length||!tracks||tracks>256||format>1||format===0&&tracks!==1)fail();
  if(!ppqn||(ppqn&0x8000))throw new Error("Le MIDI doit être au format 0 ou 1 avec une division PPQN (SMPTE non pris en charge).");
  let at=8+header,endTick=0,tempo=120,tempoTick=Infinity,order=0;
  const events=[];
  for(let track=0;track<tracks;track++) {
    if(at+8>bytes.length||text(at,4)!=="MTrk")fail();
    const end=at+8+v.getUint32(at+4);at+=8;if(end>bytes.length)fail();
    let tick=0,running=0,ended=false;
    const vlq=()=>{let n=0;for(let i=0;i<4;i++){if(at>=end)fail();const b=bytes[at++];n=n*128+(b&127);if(!(b&128))return n;}fail();};
    while(at<end) {
      tick+=vlq();if(!Number.isSafeInteger(tick)||tick>0xffffffff)fail();endTick=Math.max(endTick,tick);
      let status=bytes[at++];if(status<0x80){if(!running)fail();at--;status=running;}
      if(status===0xff) {
        if(at>=end)fail();const type=bytes[at++],n=vlq();if(at+n>end)fail();
        if(type===0x51&&n===3&&tick===0&&tick<tempoTick){const us=bytes[at]*65536+bytes[at+1]*256+bytes[at+2];if(!us)fail();tempo=Math.max(30,Math.min(300,Math.round(60000000/us)));tempoTick=tick;}
        if(type===0x2f){if(n!==0)fail();ended=true;at=end;break;} at+=n;continue;
      }
      if(status===0xf0||status===0xf7){running=0;const n=vlq();if(at+n>end)fail();at+=n;continue;}
      if(status>=0xf0)fail();running=status;
      const kind=status&0xf0,n=kind===0xc0||kind===0xd0?1:2;
      if(at+n>end||bytes[at]>127||n===2&&bytes[at+1]>127)fail();
      const a=bytes[at],b=n===2?bytes[at+1]:0;at+=n;
      if(kind===0x80||kind===0x90||kind===0xb0&&[64,120,123].includes(a))events.push({tick:Math.round(tick*960/ppqn),channel:status&15,kind,a,b,order:order++});
      if(events.length>100000)throw new Error("Fichier MIDI trop dense.");
    }
    if(!ended)fail();
  }
  if(at!==bytes.length)fail();
  events.sort((a,b)=>a.tick-b.tick||a.order-b.order);
  const held=Array.from({length:16},()=>new Set()),deferred=Array.from({length:16},()=>new Set()),pedal=Array(16).fill(false),out=[];
  const emit=(tick,note,velocity,channel)=>out.push({tick,note,velocity,channel});
  for(const e of events) {
    const {tick,channel:c,a:note,b:velocity}=e;
    if(e.kind===0x90&&velocity){if(held[c].has(note))emit(tick,note,0,c);held[c].add(note);deferred[c].delete(note);emit(tick,note,velocity,c);}
    else if(e.kind===0x80||e.kind===0x90){if(held[c].has(note)){if(pedal[c])deferred[c].add(note);else {held[c].delete(note);emit(tick,note,0,c);}}}
    else if(note===64){pedal[c]=velocity>=64;if(!pedal[c]){for(const n of deferred[c]){held[c].delete(n);emit(tick,n,0,c);}deferred[c].clear();}}
    else {for(const n of held[c])emit(tick,n,0,c);held[c].clear();deferred[c].clear();pedal[c]=false;}
  }
  const end=out.reduce((last,e)=>Math.max(last,e.tick+(e.velocity?1:0)),Math.max(1,Math.round(endTick*960/ppqn)));
  for(let c=0;c<16;c++)for(const note of held[c])emit(end,note,0,c);
  const duration=Math.ceil(end/960)*960;
  if(duration>960*3600)throw new Error("La séquence dépasse 3 600 temps.");
  if(!out.some(e=>e.velocity))throw new Error("Le fichier MIDI ne contient aucune note.");
  if(out.length>(maxSequenceBytes-16)/8)throw new Error("Trop de notes : la séquence convertie dépasse 64 Kio.");
  const data=new Uint8Array(16+out.length*8),dv=new DataView(data.buffer);
  data.set([77,83,69,81]);dv.setUint32(4,1,true);dv.setUint32(8,duration,true);dv.setUint32(12,out.length,true);
  out.forEach((e,i)=>{e.tick=Math.min(e.tick,duration-1);const at=16+i*8;dv.setUint32(at,e.tick,true);data.set([e.note,e.velocity,e.channel,0],at+4);});
  validateSequence(data);
  return {id:await waveId(data),name:file.name.replace(/\.midi?$/i,"").slice(0,60),data,tempo,notes:out.filter(e=>e.velocity).length};
}

async function database(mode,run) {
  const db=await new Promise((resolve,reject)=>{const q=indexedDB.open("modulox-sequences",1);q.onupgradeneeded=()=>q.result.createObjectStore("sequences",{keyPath:"id"});q.onsuccess=()=>resolve(q.result);q.onerror=()=>reject(q.error);});
  try{return await new Promise((resolve,reject)=>{const tx=db.transaction("sequences",mode),q=run(tx.objectStore("sequences"));tx.oncomplete=()=>resolve(q.result);tx.onabort=()=>reject(tx.error);});}finally{db.close();}
}
export const readSequences=()=>database("readonly",store=>store.getAll());
export const saveSequence=sequence=>database("readwrite",store=>store.put(sequence));
export const euclideanHit=(step,length,pulses,rotation=0)=>((step+length-rotation%length)%length*Math.min(pulses,length))%length<Math.min(pulses,length);

export function renderSequencer(details,node,{samples,sequences,editable,changed}) {
  const el=(tag,text,className)=>{const e=document.createElement(tag);if(text)e.textContent=text;if(className)e.className=className;return e;};
  if(node.type==="MIDI File") {
    details.append(el("p",node.sequenceName??"Charger un fichier .mid (formats 0 et 1)."));
    const input=el("input");input.type="file";input.accept=".mid,.midi";input.disabled=!editable;
    input.setAttribute("aria-label","Fichier MIDI");
    const message=el("p");
    input.onchange=async()=>{try{const sequence=await readMidi(input.files[0]);await saveSequence(sequence);sequences.set(sequence.id,sequence);node.sequence=sequence.id;node.sequenceName=sequence.name;node.parameters??={};node.parameters.Tempo=sequence.tempo;changed();}catch(e){message.textContent=e.message;}};
    details.append(input,message,el("p","Tempo fixe choisi dans le module ; les pistes sont fusionnées, la pédale de sustain est appliquée aux durées des notes. Les CC et changements de programme ne modifient pas le patch. Relier Pitch, Velocity et Trigger au synthé."));
  } else if(node.type==="Step Seq") {
    const tabs=el("div",null,"sequencer-tabs"),pattern=node.parameters?.Pattern??0,cells=[];
    for(let p=0;p<4;p++){const button=el("button",String.fromCharCode(65+p));button.type="button";button.setAttribute("aria-pressed",String(p===pattern));button.disabled=!editable;button.onclick=()=>{node.parameters??={};node.parameters.Pattern=p;changed();};tabs.append(button);}
    const grid=el("div",null,"step-grid");grid.setAttribute("role","group");grid.setAttribute("aria-label","Pattern 8 pas et 4 lignes");
    for(let r=0;r<4;r++) {
      const select=el("select");select.setAttribute("aria-label",`Sampler ${r+1}`);select.disabled=!editable;
      select.add(new Option(`Sampler ${r+1} : choisir…`,""));
      for(const sample of samples.values())select.add(new Option(sample.name,sample.id));
      if(node.samples?.[r]&&!samples.has(node.samples[r]))select.add(new Option(node.sampleNames?.[r]??node.samples[r],node.samples[r]));
      select.value=node.samples?.[r]??"";
      select.onchange=()=>{node.samples??=Array(4).fill(null);node.sampleNames??=Array(4).fill("");node.samples[r]=select.value||null;node.sampleNames[r]=samples.get(select.value)?.name??"";changed();};
      grid.append(select);
      for(let s=0;s<8;s++){const b=el("button",String(s+1),"step-cell");b.type="button";b.setAttribute("aria-label",`Sampler ${r+1}, pas ${s+1}`);b.setAttribute("aria-pressed",String(Boolean(patternsFor(node)[pattern][r]&(1<<s))));b.disabled=!editable;b.onclick=()=>{node.patterns??=patternsFor(node);node.patterns[node.parameters?.Pattern??0][r]^=1<<s;changed();};grid.append(b);cells.push(b);}
    }
    details.append(tabs,grid,el("p","Chain : 1 = pattern sélectionné ; 2 = A→B ; 4 = A→B→C→D. Run lance ou arrête. Sur le Modulox, appuyer sur l’encodeur change d’écran : grille, chaîne, transport. Importer les WAV dans Samples avant de les choisir ici."));
    return ()=>{
      const p=node.parameters?.Pattern??0;
      [...tabs.children].forEach((button,i)=>button.setAttribute("aria-pressed",String(i===p)));
      cells.forEach((button,i)=>button.setAttribute("aria-pressed",String(Boolean(patternsFor(node)[p][Math.floor(i/8)]&(1<<(i%8))))));
    };
  } else if(node.type==="Euclidean") {
    const ring=el("div",null,"euclidean-ring");ring.setAttribute("role","img");
    function draw(){
    const length=node.parameters?.Steps??16,pulses=node.parameters?.Pulses??5,rotation=node.parameters?.Rotation??0;
    ring.replaceChildren();ring.setAttribute("aria-label",`${Math.min(pulses,length)} frappes sur ${length} pas`);
    for(let i=0;i<length;i++){const dot=el("span",String(i+1));dot.className=euclideanHit(i,length,pulses,rotation)?"hit":"";const a=i*2*Math.PI/length-Math.PI/2;dot.style.left=`${50+43*Math.cos(a)}%`;dot.style.top=`${50+43*Math.sin(a)}%`;ring.append(dot);}
    }
    draw();
    details.append(ring,el("p","Steps : longueur ; Pulses : frappes réparties régulièrement ; Rotation : décalage ; Division : durée d’un pas. Note, Velocity et Gate règlent les notes. Relier Pitch, Velocity et Trigger au synthé. Run démarre ou arrête."));
    return draw;
  }
}
