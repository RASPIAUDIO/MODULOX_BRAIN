#pragma once
#include "sequencers.h"
#include "display.h"
#include <cmath>
#include <cstdio>

struct StepPanel {
    unsigned row=0,col=0,field=0;
    void horizontal(int d) { col=(col+8+d)%8; }
    void rotate_grid(int d) { row=(row+4+d)%4; }
};

inline void draw_step_panel(const StepPanel& selected,StepSequencer& seq)
{
    auto c=seq.controls(); const auto p=seq.patterns();
    const unsigned page=c.parameters[StepSequencer::page].get();
    const unsigned pattern=c.parameters[StepSequencer::pattern].get();
    const unsigned pos=seq.position.load(std::memory_order_relaxed);
    const bool running=c.parameters[StepSequencer::run].get();
    char title[40];std::snprintf(title,sizeof(title),"Step Seq | %c",'A'+pattern);display::heading(title);
    constexpr uint16_t ink=0xffff,bg=0,off=0x2945,on=0x3fff,play=0xfda0;
    display::text(0,52,280,138,"",1,ink,bg);
    if(page==0) {
        for(unsigned r=0;r<4;++r) {
            char label[4];std::snprintf(label,sizeof(label),"S%u",r+1);
            display::text(0,70+r*28,30,23,label,1,ink,bg);
            for(unsigned s=0;s<8;++s) {
                const int x=32+s*30,y=68+r*28;
                const bool at=selected.row==r&&selected.col==s;
                const auto color=(p[pattern*4+r]&(1u<<s))?on:off;
                display::text(x,y,27,23,"",1,ink,at?ink:running&&(pos>>3)==pattern&&(pos&7)==s?play:bg);
                display::text(x+2,y+2,23,19,"",1,bg,color);
            }
        }
        display::text(0,178,280,12,"Enc: line | L/R: step | Center: toggle",1,ink,bg);
    } else if(page==1) {
        const unsigned count=1u<<c.parameters[StepSequencer::chain].get();
        char text[48];std::snprintf(text,sizeof(text),"Edit pattern: %c",'A'+pattern);
        display::text(0,65,280,40,text,2,selected.field%2==0?on:ink,bg);
        std::snprintf(text,sizeof(text),"Chain: %s",count==1?"1 pattern":count==2?"A > B":"A > B > C > D");
        display::text(0,110,280,40,text,2,selected.field%2==1?on:ink,bg);
        display::text(0,160,280,30,"L/R: field | Encoder: value",1,ink,bg);
    } else {
        char text[48];std::snprintf(text,sizeof(text),"%s   %d BPM",running?"PLAY":"STOP",c.parameters[StepSequencer::tempo].get());
        display::text(0,65,280,50,text,3,on,bg);
        std::snprintf(text,sizeof(text),"%s | %c:%u",division_names[c.parameters[StepSequencer::division].get()],'A'+(pos>>3),(pos&7)+1);
        display::text(0,118,280,35,text,2,ink,bg);
        const char* labels[]{"Run","Tempo","Division","Level","1 Level","2 Level","3 Level","4 Level"};
        display::text(0,158,280,28,labels[selected.field%8],2,on,bg);
    }
    const char* labels[]{"Pattern","Chain","Play"};
    for(unsigned i=0;i<3;++i)display::button(i*93,190,i==2?94:93,50,labels[i],2,i==page?bg:ink,i==page?on:off);
}

inline void draw_euclidean_panel(EuclideanSequencer& seq,unsigned parameter)
{
    auto c=seq.controls();auto& selected=c.parameters[parameter];
    constexpr uint16_t bg=0,ink=0xffff,on=0x3fff,off=0x2945;
    display::heading("Euclidean");
    char text[48];
    if(!selected.choices.empty())std::snprintf(text,sizeof(text),"%s: %s",selected.name,selected.choices[selected.get()]);
    else std::snprintf(text,sizeof(text),"%s: %d %s",selected.name,selected.get(),selected.unit);
    display::text(0,52,280,38,text,2,on,bg);
    display::text(0,90,280,100,"",1,ink,bg);
    const unsigned length=c.parameters[2].get(),pulses=c.parameters[3].get(),rotation=c.parameters[4].get(),position=seq.position.load();
    for(unsigned i=0;i<length;++i) {
        const double angle=i*6.283185307179586/length-1.5707963267948966;
        const int x=140+int(std::cos(angle)*40),y=138+int(std::sin(angle)*40);
        const bool playing=c.parameters[0].get()&&position==i;
        display::text(x-4,y-4,9,9,"",1,ink,playing?ink:EuclideanSequencer::hit(i,length,pulses,rotation)?on:off);
    }
    std::snprintf(text,sizeof(text),"%u/%u",std::min(pulses,length),length);display::text(112,128,56,22,text,1,ink,bg);
    display::button(0,190,140,50,selected.name,2,bg,on);
    display::button(140,190,140,50,"L/R: next",1,ink,off);
}
