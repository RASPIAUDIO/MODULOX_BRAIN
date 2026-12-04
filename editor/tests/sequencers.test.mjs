import assert from "node:assert/strict";
import { readMidi, validateSequence, euclideanHit, patchSamples } from "../dist/sequencers.mjs";
import { offlineCatalog, validatePatch, sharedAudioNodes } from "../dist/patch.mjs";
import { packPatch, unpackPatch } from "../dist/patch-files.mjs";
import { uploadPatch, fetchSequence } from "../dist/protocol.mjs";
import { estimateResources } from "../dist/resources.mjs";
import { waveId } from "../dist/waves.mjs";

const be=(n,size)=>Array.from({length:size},(_,i)=>(n>>>((size-1-i)*8))&255);
const vlq=n=>{const out=[n&127];while(n>>=7)out.unshift((n&127)|128);return out;};
const smf=(tracks,division=480,format=tracks.length===1?0:1)=>new Uint8Array([
  ...new TextEncoder().encode("MThd"),0,0,0,6,...be(format,2),...be(tracks.length,2),...be(division,2),
  ...tracks.flatMap(t=>[...new TextEncoder().encode("MTrk"),...be(t.length,4),...t]),
]);
const file=bytes=>new File([bytes],"Melody.mid");
const end=[0,255,47,0];
const track=[0,255,81,3,7,161,32,0,0x90,60,100,...vlq(480),60,0,...end];
const sequence=await readMidi(file(smf([track])));
assert.equal(sequence.tempo,120);assert.equal(sequence.notes,1);
assert.deepEqual(validateSequence(sequence.data),{count:2,duration:960});
const view=new DataView(sequence.data.buffer);assert.equal(view.getUint32(24,true),959);
// Sustain releases the note at pedal-up, not at key-up. Merge a second track.
const sustained=[0,0xb0,64,127,0,0x90,60,100,...vlq(120),0x80,60,0,...vlq(120),0xb0,64,0,...end];
const second=[0,0x91,64,110,...vlq(240),0x81,64,0,...end];
const merged=await readMidi(file(smf([sustained,second])));assert.equal(merged.notes,2);
const mv=new DataView(merged.data.buffer);assert.equal(mv.getUint32(32,true),480);
for(const bad of [new Uint8Array(),smf([track],0x8001),smf([track],480,2),smf([track]).subarray(0,22),smf([[0,60,100,...end]]),smf([[0x81,0x81,0x81,0x81,0,...end]])])await assert.rejects(readMidi(file(bad)));
const dense=[...Array.from({length:25},(_,n)=>[0,0x90,n,100]).flat(),...end];await assert.rejects(readMidi(file(smf([dense]))),/dense/);
for(let len=1;len<=32;len++)for(let pulses=0;pulses<=32;pulses++)for(let rotate=0;rotate<32;rotate++)assert.equal(Array.from({length:len},(_,i)=>euclideanHit(i,len,pulses,rotate)).filter(Boolean).length,Math.min(len,pulses));

const patch={version:3,name:"MIDI File test",settings:{Voices:8},modules:[{id:"seq",type:"MIDI File",sequence:sequence.id,sequenceName:sequence.name},
  {id:"osc",type:"Osc"},{id:"env",type:"ADSR"},{id:"pan",type:"Pan"}],connections:[["osc","env",0],["env","pan",0],["pan","out",0]],modulations:[
    ["seq","osc","Pitch","Pitch"],["seq","osc","Velocity","Velocity"],["seq","osc","Trigger","Trigger"]]};
assert.equal(validatePatch(patch,offlineCatalog),"");
const libraries={waves:new Map(),samples:new Map(),sequences:new Map([[sequence.id,sequence]])};
const packed=await packPatch(patch,libraries),unpacked=await unpackPatch(packed);
assert.deepEqual(unpacked.sequences[0].data,sequence.data);assert.deepEqual(unpacked.patch,patch);
const corrupt=JSON.parse(packed);corrupt.sequences[0].data=corrupt.sequences[0].data.replace(/^./,"A");await assert.rejects(unpackPatch(JSON.stringify(corrupt)));
assert.equal(estimateResources(patch,offlineCatalog,{sequences:libraries.sequences}).rows[0].bytes,sequence.data.length);
const sample={name:"Drum",pcm:new Uint8Array([1,0,2,0,3,0,4,0])};sample.id=await waveId(sample.pcm);
const drum={version:3,name:"Drums",modules:[{id:"d",type:"Step Seq",samples:[sample.id,sample.id,null,null],patterns:[[1,16,0,0],[17,4,0,0],[85,16,0,0],[255,64,0,0]]},{id:"pan",type:"Pan"}],connections:[["d","pan",0],["pan","out",0]]};
assert.equal(validatePatch(drum,offlineCatalog),"");assert.ok(sharedAudioNodes(drum,offlineCatalog).has("d"));
assert.equal(estimateResources(drum,offlineCatalog,{samples:new Map([[sample.id,sample]])}).sampleBytes,sample.pcm.length);
libraries.samples.set(sample.id,sample);assert.equal((await unpackPatch(await packPatch(drum,libraries))).samples.length,1);
const invalid=structuredClone(drum);invalid.modules[0].patterns[0][2]=1;assert.notEqual(validatePatch(invalid,offlineCatalog),"");
const duplicate=structuredClone(drum);duplicate.modules.push({...duplicate.modules[0],id:"extra"});assert.notEqual(validatePatch(duplicate,offlineCatalog),"");
assert.equal(patchSamples(drum).length,2);

// Real USB framing: MIDI data is committed before the patch; downloads verify
// SHA and binary structure, and all streams are released on transfer failure.
function portMock({rejectChunk=false}={}) {
  let input,expecting=0,kind,stored=null;const chunks=[],commands=[];const enc=new TextEncoder(),dec=new TextDecoder();
  const reply=s=>input.enqueue(enc.encode(s));
  const port={readable:new ReadableStream({start(c){input=c;}}),writable:new WritableStream({write(bytes){
    if(expecting){assert.equal(bytes.length,expecting);expecting=0;if(rejectChunk&&kind==="sequence"){reply("ERR sequence-storage\n");return;}if(kind==="sequence")chunks.push(bytes.slice());reply(kind==="patch"?"OK 0\n":"OK 0\n");return;}
    const command=dec.decode(bytes).trim();commands.push(command);
    if(command.startsWith("QHAS "))reply(stored?"OK 1\n":"OK 0\n");
    else if(command.startsWith("QBEGIN ")){assert.equal(Number(command.split(" ")[2]),sequence.data.length);reply("OK 0\n");}
    else if(command.startsWith("QCHUNK ")){expecting=Number(command.split(" ")[1]);kind="sequence";reply("READY\n");}
    else if(command==="QCOMMIT"){stored=Buffer.concat(chunks);assert.deepEqual(stored,Buffer.from(sequence.data));reply("OK 0\n");}
    else if(command.startsWith("PUT ")){assert.ok(stored);expecting=Number(command.split(" ")[2]);kind="patch";reply("READY\n");}
    else if(command.startsWith("QGET ")){const bytes=stored.subarray(Number(command.split(" ")[2]),Number(command.split(" ")[2])+4096);reply(`OK ${bytes.length}\n`);if(bytes.length)input.enqueue(bytes);}
    else throw new Error(command);
  }})};return {port,commands};
}
const mock=portMock();await uploadPatch(mock.port,"test",patch,4096,64,libraries.waves,null,libraries.samples,null,false,libraries.sequences);
assert.ok(mock.commands.indexOf("QCOMMIT")<mock.commands.findIndex(x=>x.startsWith("PUT ")));
assert.deepEqual((await fetchSequence(mock.port,sequence.id)).data,sequence.data);
assert.equal(mock.port.readable.locked,false);assert.equal(mock.port.writable.locked,false);
const rejected=portMock({rejectChunk:true});await assert.rejects(uploadPatch(rejected.port,"test",patch,4096,64,libraries.waves,null,libraries.samples,null,false,libraries.sequences));
assert.ok(!rejected.commands.some(c=>c.startsWith("PUT ")));assert.equal(rejected.port.writable.locked,false);
console.log("PASS: SMF 0/1, running status, track merge/sustain, tempo/end/loop length, malformed/dense rejection, Euclidean patterns, drum routing/RAM/dedup, portable assets and real MIDI USB transfer ordering/integrity/failure");
