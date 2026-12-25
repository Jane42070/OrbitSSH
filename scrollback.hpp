#pragma once
#include <deque>
#include <string_view>

// One code point per screen column, so wide glyphs do not shift token positions.
static vector<int> commandColors(const u32string& text){
    vector<int> colors(text.size());
    size_t start=0;
    for(size_t i=0;i+1<text.size();++i){
        if(u32string_view(U"$#%❯➜>").find(text[i])!=u32string_view::npos&&text[i+1]==' '){start=i+2;break;}
    }
    if(!start)return colors;
    bool command=true,word=false;
    int tone=0;char32_t quote=0;
    for(size_t i=start;i<text.size();++i){
        auto ch=text[i];
        if(ch=='\\'&&quote!='\''&&i+1<text.size()){
            colors[i]=quote?221: tone;colors[i+1]=colors[i];++i;continue;
        }
        if(quote){colors[i]=221;if(ch==quote)quote=0;continue;}
        if(ch==' '){word=false;continue;}
        if(ch=='#'&&!word){fill(colors.begin()+i,colors.end(),245);break;}
        if(u32string_view(U"|;&<>()").find(ch)!=u32string_view::npos){
            colors[i]=210;word=false;command=ch!='<'&&ch!='>';continue;
        }
        if(!word){tone=command?80:ch=='-'?111:ch=='$'?177:0;command=false;word=true;}
        if(ch=='\''||ch=='"'||ch=='`'){quote=ch;colors[i]=221;}
        else colors[i]=tone;
    }
    return colors;
}

struct Scrollback {
    using Cell=VTermScreenCell;
    deque<vector<Cell>> lines;
    size_t cells=0;
    int offset=0;
    void moveBy(int delta){offset=clamp(offset+delta,0,int(lines.size()));}
    void push(int width,const Cell* row){
        lines.emplace_back(row,row+width);cells+=width;
        if(offset)++offset;
        while(lines.size()>2000||cells>8*1024*1024/sizeof(Cell)){
            cells-=lines.front().size();lines.pop_front();
        }
        moveBy(0);
    }
    bool pop(int width,Cell* row){
        if(lines.empty())return false;
        auto& line=lines.back();int count=min(width,int(line.size()));
        copy_n(line.begin(),count,row);
        if(count&&row[count-1].width==2)--count;
        for(int x=count;x<width;++x){
            row[x]={};row[x].width=1;
            row[x].fg.type=VTERM_COLOR_DEFAULT_FG;row[x].bg.type=VTERM_COLOR_DEFAULT_BG;
        }
        cells-=line.size();lines.pop_back();moveBy(-1);return true;
    }
};
