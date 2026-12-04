import { writeFile } from "node:fs/promises";
import { waveId } from "./dist/waves.mjs";
import { readMidi } from "./dist/sequencers.mjs";
import { packPatch } from "./dist/patch-files.mjs";

const library={waves:new Map(),samples:new Map(),sequences:new Map()};
let random=0x731aabc;
const noise=()=>{random^=random<<13;random^=random>>>17;random^=random<<5;return (random>>>0)/2147483648-1;};
for(const [index,name] of ["Seq Kick","Seq Snare","Seq Hat","Seq Clap"].entries()) {
  const count=Math.round([.24,.18,.07,.20][index]*44100),pcm=new Uint8Array(count*2),v=new DataView(pcm.buffer);let phase=0,previous=0;
  for(let i=0;i<count;i++) {
    const t=i/44100,n=noise(),high=n-previous;previous=n;let value;
    if(index===0){phase+=2*Math.PI*(42+90*Math.exp(-t*30))/44100;value=Math.sin(phase)*Math.exp(-t*20)+.2*n*Math.exp(-t*160);}
    else if(index===1)value=(.7*n+.3*Math.sin(2*Math.PI*180*t))*Math.exp(-t*28);
    else if(index===2)value=high*.45*Math.exp(-t*65);
    else {const envelope=[0,.012,.024].reduce((a,delay)=>a+(t>=delay?Math.exp(-(t-delay)*55):0),0);value=n*envelope*.35;}
    value*=Math.min(1,i/32)*.65;v.setInt16(i*2,Math.max(-32767,Math.min(32767,Math.round(value*32767))),true);
  }
  const id=await waveId(pcm);library.samples.set(id,{id,name,pcm});
}
const ids=[...library.samples.keys()],names=[...library.samples.values()].map(s=>s.name);
const base={version:3,settings:{Voices:8,Volume:55,"MIDI Ch":0}};
const drums={...base,name:"Step Seq Demo",category:"drums",modules:[
  {id:"seq",type:"Step Seq",samples:ids,sampleNames:names,parameters:{Chain:2,Tempo:120,Level:80},patterns:[
    [17,68,255,0],[17,68,85,128],[21,68,255,0],[49,196,255,136]]},
  {id:"pan",type:"Pan",parameters:{Pan:0,Level:80}}],connections:[["seq","pan",0],["pan","out",0]]};
const vlq=n=>{const out=[n&127];while(n>>=7)out.unshift((n&127)|128);return out;};
const track=[0,255,81,3,7,161,32];
for(const [i,note] of [60,64,67,72,67,64,62,60].entries())track.push(...vlq(i?96:0),0x90,note,100,...vlq(384),0x80,note,0);
track.push(...vlq(96),255,47,0);
const n=track.length,mid=new Uint8Array([77,84,104,100,0,0,0,6,0,0,0,1,1,224,77,84,114,107,(n>>>24)&255,(n>>>16)&255,(n>>>8)&255,n&255,...track]);
await writeFile(new URL("./examples/Demo-Melody.mid",import.meta.url),mid);
const midi=await readMidi(new File([mid],"Demo-Melody.mid"));library.sequences.set(midi.id,midi);
const synth=(source,name)=>({...base,name,category:"arp",modules:[source,
  {id:"osc",type:"Osc",parameters:{Wave:2,Level:70}},
  {id:"env",type:"ADSR",parameters:{Attack:5,Decay:100,Sustain:70,Release:70}},
  {id:"pan",type:"Pan",parameters:{Level:80}}],connections:[["osc","env",0],["env","pan",0],["pan","out",0]],
  modulations:["Pitch","Velocity","Trigger"].map(p=>[source.id,"osc",p,p])});
const melodic=synth({id:"seq",type:"MIDI File",sequence:midi.id,sequenceName:midi.name,parameters:{Tempo:120,Loop:1}},"MIDI File Demo");
const euclid=synth({id:"seq",type:"Euclidean",parameters:{Tempo:110,Steps:16,Pulses:5,Rotation:0,Note:48,Velocity:100,Gate:35}},"Euclidean Demo");
for(const [name,patch] of [["Step-Seq-Demo",drums],["MIDI-File-Demo",melodic],["Euclidean-Demo",euclid]])
  await writeFile(new URL(`./examples/${name}.json`,import.meta.url),await packPatch(patch,library));
console.log("Built three portable sequencer examples, four original drum samples and Demo-Melody.mid");
