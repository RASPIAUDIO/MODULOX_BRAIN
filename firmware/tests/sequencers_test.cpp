#include "synth_voice.h"
#include "sequencer_panel.h"
#include "display_painter.h"
#include <cassert>
#include <cstdio>
#include <memory>
#include <vector>

static std::array<uint16_t,280*240> frame;
namespace display {
void text(int x,int y,int w,int h,std::string_view label,int scale,uint16_t ink,uint16_t bg,TextStyle style) {
    assert(x>=0&&y>=0&&w>0&&h>0&&x+w<=280&&y+h<=240);
    TextRaster raster(w,h,label,scale,ink,bg,style);
    for(int row=0;row<h;++row)raster.row(row,{frame.data()+(y+row)*280+x,unsigned(w)});
}
void heading(std::string_view label){text(0,0,280,50,label,3,0xffff,0x39c7,TextStyle::heading);}
}
static void preview(const char* name) {
    auto* file=std::fopen(name,"wb");assert(file);std::fprintf(file,"P6\n280 240\n255\n");
    for(auto color:frame){const unsigned char rgb[]{uint8_t((color>>11)*255/31),uint8_t(((color>>5)&63)*255/63),uint8_t((color&31)*255/31)};std::fwrite(rgb,1,3,file);}
    std::fclose(file);
}

static void set(ModuleParameters c,const char* name,int value){for(auto& p:c.parameters)if(std::string_view(p.name)==name){p.set(value);return;}assert(false);}
static std::vector<uint8_t> sequence()
{
    std::vector<uint8_t> b(32);b[0]='M';b[1]='S';b[2]='E';b[3]='Q';b[4]=1;b[8]=0x80;b[9]=7;b[12]=2;
    b[20]=60;b[21]=100;b[24]=0xc0;b[25]=3;b[28]=60;return b;
}
int main()
{
    auto b=sequence();assert(valid_sequence(b));
    for(unsigned at:{0u,4u,12u,23u,31u}){auto bad=b;bad[at]=255;assert(!valid_sequence(bad));}
    auto bad=b;bad.resize(31);assert(!valid_sequence(bad));
    bad=b;bad[12]=0;bad[15]=0x20;assert(!valid_sequence(bad)); // overflow guard
    MidiFileSequencer file;file.set_data(b);file.reset();set(file.controls(),"Run",1);
    unsigned ons=0,offs=0,clears=0,clock_frame=0;std::vector<unsigned> starts;
    for(unsigned block=0;block<44100*10/32;++block){clock_frame=block*32;file.advance(32,[&](unsigned c,unsigned n,unsigned v){assert(c==0&&n==60&&v==100);ons++;starts.push_back(clock_frame);},[&](unsigned c,unsigned n){assert(c==0&&n==60);offs++;},[&]{clears++;});}
    assert(ons==10&&offs==10&&clears>=10);
    for(unsigned i=0;i<starts.size();++i)assert(starts[i]>=i*44100&&starts[i]<i*44100+32); // no loop drift
    set(file.controls(),"Run",0);file.advance(32,[](auto...){assert(false);},[](auto...){assert(false);},[&]{clears++;});
    file.reset();set(file.controls(),"Loop",0);set(file.controls(),"Run",1);
    for(unsigned i=0;i<1500;i++)file.advance(32,[](auto...){},[](auto...){},[]{});
    assert(file.controls().parameters[0].get()==0);

    for(unsigned length=1;length<=32;++length)for(unsigned pulses=0;pulses<=32;++pulses)for(unsigned rotate=0;rotate<32;++rotate){
        unsigned count=0;for(unsigned step=0;step<length;++step)count+=EuclideanSequencer::hit(step,length,pulses,rotate);
        assert(count==std::min(length,pulses));
    }
    EuclideanSequencer eu;eu.reset();set(eu.controls(),"Run",1);unsigned hits=0,releases=0;bool held=false;
    for(unsigned i=0;i<44100*2/32;++i)eu.advance(32,[&](unsigned note,unsigned velocity){assert(!held&&note==60&&velocity==100);held=true;hits++;},[&](unsigned note){assert(held&&note==60);held=false;releases++;},[&]{held=false;});
    assert(hits==5&&releases==5);
    set(eu.controls(),"Run",0);eu.advance(32,[](auto...){assert(false);},[](auto...){},[&]{held=false;});assert(!held);

    StepPanel selection;selection.horizontal(-1);assert(selection.col==7);selection.rotate_grid(-1);assert(selection.row==3);
    StepSequencer drums;StepSequencer::Patterns patterns{};patterns.fill(1);drums.set_patterns(patterns);
    std::array<std::array<int16_t,128>,4> samples{};
    const int values[]{1000,2000,4000,8000};
    for(unsigned r=0;r<4;r++){samples[r].fill(values[r]);drums.set_sample(r,samples[r]);}
    drums.reset();set(drums.controls(),"Run",1);float out[32];drums.process(out,32);
    for(float value:out)assert(std::abs(value-3000)<.001f); // Four independent simultaneous voices at 80%.
    drums.toggle(3,7);assert(drums.patterns()[3]==129);
    set(drums.controls(),"Run",0);drums.process(out,32);for(float value:out)assert(value==0);
    drums.reset();set(drums.controls(),"Chain",2);set(drums.controls(),"Run",1);
    unsigned seen=0;
    for(unsigned i=0;i<6000;++i){drums.process(out,32);seen|=1u<<(drums.position.load()>>3);for(float value:out)assert(std::isfinite(value));}
    assert(seen==15);
    set(drums.controls(),"Page",0);set(drums.controls(),"Pattern",0);draw_step_panel(selection,drums);
    for(unsigned r=0;r<4;++r)for(unsigned step=0;step<8;++step)assert(frame[(78+r*28)*280+44+step*30]==((drums.patterns()[r]&(1u<<step))?0x3fff:0x2945));
    preview("build/sequence-grid.ppm");
    set(drums.controls(),"Page",1);draw_step_panel(selection,drums);preview("build/sequence-chain.ppm");
    set(drums.controls(),"Page",2);draw_step_panel(selection,drums);preview("build/sequence-transport.ppm");
    draw_euclidean_panel(eu,3);preview("build/sequence-euclidean.ppm");

    // Real engine: MIDI file triggers a synth without external MIDI.
    PatchSettings settings;settings.parameters[polyphony].set(8);
    auto synth=std::make_unique<SynthVoice>(settings);synth->prepare();synth->set_sequence(b);
    AudioPlan plan;for(auto& in:plan.inputs)in.fill(no_module);plan.sources.fill(no_module);
    plan.modules=module_bit(midi_file)|module_bit(oscillator)|module_bit(envelope);plan.oscillators=1;plan.has_envelope=true;
    plan.order[0]=oscillator;plan.order[1]=envelope;plan.count=2;plan.inputs[envelope][0]=oscillator;plan.output=envelope;
    plan.midi_inputs[oscillator]=(1<<midi_pitch)|(1<<midi_velocity)|(1<<midi_trigger);
    synth->select_plan(plan);set(synth->midi_file_controls(),"Run",1);int16_t pcm[64];double energy=0;
    for(unsigned i=0;i<1000;++i){synth->render(pcm);for(auto value:pcm)energy+=double(value)*value;}
    assert(energy>10000);set(synth->midi_file_controls(),"Run",0);
    for(unsigned i=0;i<100;++i){synth->render(pcm);for(auto value:pcm)assert(value==0);}
    plan={};for(auto& in:plan.inputs)in.fill(no_module);plan.sources.fill(no_module);
    plan.modules=module_bit(step_seq);plan.order[0]=step_seq;plan.count=1;plan.output=step_seq;assert(configure_audio_plan(plan)&&plan.shared[step_seq]);
    synth->set_sample(step_sample_offset,samples[0]);patterns={};patterns[0]=1;synth->steps().set_patterns(patterns);
    synth->select_plan(plan);set(synth->step_seq_controls(),"Run",1);energy=0;
    for(unsigned i=0;i<10;++i){synth->render(pcm);for(auto value:pcm)energy+=double(value)*value;}
    assert(energy>1000);
    std::puts("PASS: bounded MIDI validation, loop timing/no drift, stop/one-shot, all Euclidean counts/rotations/gates, 4 independent sample lines, 4-pattern chain, panel navigation, real synth/drum graphs without MIDI");
}
