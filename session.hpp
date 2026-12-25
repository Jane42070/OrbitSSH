#pragma once
#include "probe.hpp"
#include "askpass.hpp"
#include <vterm.h>
#include "scrollback.hpp"
#ifdef __APPLE__
#include <util.h>
#else
#include <pty.h>
#endif

struct Screen{
    VTerm* vt;VTermScreen* screen;VTermScreenCallbacks callbacks{};
    Scrollback history;bool alternate=false,highlight=true,remoteMouse=false;
    bool visible=true;vector<string> cache;
    Screen(int rows){
        vt=vterm_new(rows,W);vterm_set_utf8(vt,1);screen=vterm_obtain_screen(vt);
        callbacks.sb_pushline=[](int width,const VTermScreenCell* row,void* ctx){
            static_cast<Screen*>(ctx)->history.push(width,row);return 1;
        };
        callbacks.sb_popline=[](int width,VTermScreenCell* row,void* ctx){
            return int(static_cast<Screen*>(ctx)->history.pop(width,row));
        };
        callbacks.sb_clear=[](void* ctx){static_cast<Screen*>(ctx)->history=Scrollback{};return 1;};
        callbacks.settermprop=[](VTermProp prop,VTermValue* val,void* ctx){
            if(prop==VTERM_PROP_MOUSE)static_cast<Screen*>(ctx)->remoteMouse=val->number!=VTERM_PROP_MOUSE_NONE;
            if(prop==VTERM_PROP_ALTSCREEN){
                auto& s=*static_cast<Screen*>(ctx);s.alternate=val->boolean;s.history.offset=0;
            }
            if(prop==VTERM_PROP_CURSORVISIBLE)static_cast<Screen*>(ctx)->visible=val->boolean;
            return 1;
        };
        vterm_screen_set_callbacks(screen,&callbacks,this);vterm_screen_enable_altscreen(screen,1);vterm_screen_reset(screen,1);
    }
    ~Screen(){vterm_free(vt);}
    string color(VTermColor c,bool fg){
        if(c.type&VTERM_COLOR_DEFAULT_MASK)return "";
        string prefix=fg?";38;":";48;";
        if(VTERM_COLOR_IS_INDEXED(&c))return prefix+"5;"+to_string(c.indexed.idx);
        return prefix+"2;"+to_string(c.rgb.red)+";"+to_string(c.rgb.green)+";"+to_string(c.rgb.blue);
    }
    void paint(int rows,int width,int left,int top){
        cache.resize(rows);
        VTermPos cursor{};vterm_state_get_cursorpos(vterm_obtain_state(vt),&cursor);
        vector<VTermScreenCell> live(width);
        for(int r=0;r<rows;r++){
            int source=r-history.offset;
            auto* row=&live;
            if(source<0)row=&history.lines[int(history.lines.size())+source];
            else for(int x=0;x<width;++x)vterm_screen_get_cell(screen,{source,x},&live[x]);
            vector<int> colors;
            if(highlight&&!alternate&&source==cursor.row){
                u32string text;
                for(auto& cell:live)text+=cell.chars[0]?char32_t(cell.chars[0]):U' ';
                colors=commandColors(text);
            }
            string line,previous;
            for(int x=0;x<min(width,int(row->size()));++x){
                auto& cell=(*row)[x];if(cell.chars[0]==UINT32_MAX)continue;
                if(x+cell.width>width)break;
                auto a=cell.attrs;string style="\033[0";
                if(a.bold)style+=";1";
                if(a.italic)style+=";3";
                if(a.underline)style+=";4";
                if(a.reverse)style+=";7";
                if(a.strike)style+=";9";
                if(!colors.empty()&&colors[x]&&(cell.fg.type&VTERM_COLOR_DEFAULT_FG)&&!a.reverse)
                    style+=";38;5;"+to_string(colors[x]);
                else style+=color(cell.fg,true);
                style+=color(cell.bg,false)+"m";
                if(style!=previous){line+=style;previous=style;}
                if(!cell.chars[0]||a.conceal)line+=rep(" ",max(1,int(cell.width)));
                else for(auto cp:cell.chars){if(!cp)break;
                    if(cp<32||(cp>=127&&cp<=159)||cp>0x10ffff)continue;
                    char buf[MB_LEN_MAX];mbstate_t state{};size_t n=wcrtomb(buf,wchar_t(cp),&state);if(n!=size_t(-1))line.append(buf,n);
                }
            }
            if(cache[r]!=line){cout<<at(top+r,left)<<reset<<"\033["<<width<<"X"<<line<<reset;cache[r]=line;}
        }
    }
    void cursor(int left,int top){VTermPos p{};vterm_state_get_cursorpos(vterm_obtain_state(vt),&p);cout<<at(top+p.row,left+p.col)<<(visible&&!history.offset?"\033[?25h":"\033[?25l")<<flush;}
};

enum class Channel { Master, Shell, Metrics, Files };
[[noreturn]] void sshExec(const Host& h,const string& sock,Channel mode){
    vector<string> args={"ssh","-S",sock};
    if(mode==Channel::Master)args.insert(args.end(),{"-N","-oControlMaster=yes","-oControlPersist=no","-oForkAfterAuthentication=no","-oRemoteCommand=none"});
    else {
        args.insert(args.end(),{"-oBatchMode=yes","-oControlMaster=no","-oProxyCommand=false","-oClearAllForwardings=yes","-oForkAfterAuthentication=no"});
        if(mode==Channel::Shell)args.push_back("-tt");
        else args.insert(args.end(),{"-T","-oRemoteCommand=none"});
        if(mode==Channel::Files)args.push_back("-s");
    }
    addOptions(args,h);
    args.push_back("--");args.push_back(h.target);
    if(mode==Channel::Metrics)args.push_back("sh -s");
    if(mode==Channel::Files)args.push_back("sftp");
    vector<char*> argv;for(auto& s:args)argv.push_back(s.data());argv.push_back(nullptr);
    signal(SIGPIPE,SIG_DFL);setenv("TERM","xterm-256color",1);
#ifdef ORBIT_TEST_VAULT
    execvp("ssh",argv.data());
#else
    execv("/usr/bin/ssh",argv.data());
#endif
    perror("ssh");_exit(127);
}
void reap(pid_t pid){
    if(pid<=0||waitpid(pid,nullptr,WNOHANG)==pid)return;
    kill(pid,SIGHUP);
    for(int n=0;n<20;++n){if(waitpid(pid,nullptr,WNOHANG)==pid)return;usleep(10000);}
    kill(pid,SIGKILL);waitpid(pid,nullptr,0);
}
int startMonitor(const Host& h,const string& sock,pid_t& child){
    int input[2],output[2];if(pipe(input))return -1;
    if(pipe(output)){close(input[0]);close(input[1]);return -1;}
    child=fork();if(!child){
        setsid();dup2(input[0],0);dup2(output[1],1);int dev=open("/dev/null",O_WRONLY);if(dev>=0){dup2(dev,2);close(dev);}
        for(int fd:{input[0],input[1],output[0],output[1]})close(fd);
        sshExec(h,sock,Channel::Metrics);
    }
    close(input[0]);close(output[1]);
    if(child>0){size_t sent=0;while(sent<sizeof(probe)-1){ssize_t n=write(input[1],probe+sent,sizeof(probe)-1-sent);if(n<1)break;sent+=n;}}
    close(input[1]);if(child<0){close(output[0]);return -1;}return output[0];
}
#include "files.hpp"
int shellRows(bool panel,bool compact=false){
    int available=H-(H>=12&&W>=54?1:0);
    if(!panel||available<10||W<54)return available;
    return available-(compact?1:available>=17?5:4);
}
#include "tabs.hpp"
