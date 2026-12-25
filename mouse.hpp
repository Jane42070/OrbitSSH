#pragma once
#include <cstdio>

static constexpr int Click=1100,WheelUp=1101,WheelDown=1102;
static const char* mouseOn="\033[?1000h\033[?1006h";
static const char* mouseOff="\033[?1006l\033[?1000l";
struct Pointer {
    int x=0,y=0,button=0;
    bool release=false;
    string last;
    Clock::time_point when{};
    bool twice(const string& item){
        auto now=Clock::now();
        bool yes=item==last&&now-when<chrono::milliseconds(420);
        last=yes?"":item;when=now;return yes;
    }
    int parse(const string& seq){
        int end=0;
        if(seq.empty()||(seq.back()!='M'&&seq.back()!='m')||
           sscanf(seq.c_str(),"\033[<%4d;%5d;%5d%n",&button,&x,&y,&end)!=3||
           end!=int(seq.size())-1||x<1||y<1||x>W||y>H)return 0;
        release=seq.back()=='m';
        if(release)return 0;
        if(button!=0)last.clear();
        return button==0?Click:button==64?WheelUp:button==65?WheelDown:0;
    }
} pointerEvent;

// Match the same two-space-separated labels used by the action bars.
static int barKey(int start,const string& bar,const string& keys){
    size_t offset=0;
    for(char key:keys){
        auto end=bar.find("  ",offset);
        auto label=bar.substr(offset,end-offset);
        int width=256-int(fit(label,256).size()-label.size());
        if(pointerEvent.x>=start&&pointerEvent.x<start+width&&start+width-1<=W)return key;
        if(end==string::npos)break;
        offset=end+2;while(offset<bar.size()&&bar[offset]==' ')++offset;
        start+=width+int(offset-end);
    }
    return 0;
}

static bool getNextByte(char& c){
    pollfd p{0,POLLIN,0};return poll(&p,1,60)>0&&read(0,&c,1)==1;
}

// Complete a fragmented SGR report without consuming following keystrokes.
static bool mouseReport(string& input,size_t& i){
    auto available=[&](size_t index){
        if(index<input.size())return true;
        char next;if(!getNextByte(next))return false;
        input+=next;return true;
    };
    if(!available(i+1)||input[i+1]!='['||!available(i+2)||input[i+2]!='<')return false;
    size_t start=i;i+=2;
    while(i-start<32&&available(i+1)){
        char c=input[++i];if(c>='@'&&c<='~')break;
    }
    return true;
}
