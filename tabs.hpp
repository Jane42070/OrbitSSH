#pragma once
struct Tab {
    Host host;Auth auth;
    string dir,sock,record,pending;
    int rows=shellRows(true),cols=W,login=-1,pty=-1,fd=-1;
    pid_t master=-1,child=-1,monitor=-1;
    bool local=false,panel=true,compact=false,online=false,dead=false,dirty=true,statsDirty=true,files=false;
    FileState paths;
    Screen screen{rows};Stats stats;
    winsize size()const{return {(unsigned short)rows,(unsigned short)cols,0,0};}
    static void setup(int f){fcntl(f,F_SETFD,FD_CLOEXEC);fcntl(f,F_SETFL,O_NONBLOCK);}
    explicit Tab(Host h,bool isLocal=false):host(h),local(isLocal){
        if(local){
            panel=false;rows=shellRows(false);vterm_set_size(screen.vt,rows,cols);
            auto dim=size();child=forkpty(&pty,nullptr,&editorTTY,&dim);
            if(child<0)throw runtime_error("创建本地终端失败");
            if(!child){
                for(int sig:{SIGPIPE,SIGINT,SIGHUP,SIGTERM})signal(sig,SIG_DFL);
                umask(shellMask);setenv("TERM","xterm-256color",1);
                const char* shell=getenv("SHELL");
                if(!shell||shell[0]!='/'||access(shell,X_OK))shell="/bin/sh";
                execl(shell,shell,"-i",(char*)nullptr);_exit(127);
            }
            setup(pty);online=true;return;
        }
        char tmp[]="/tmp/orbit.XXXXXX";
        if(!mkdtemp(tmp))throw runtime_error("无法创建控制目录");
        dir=tmp;sock=dir+"/ctl";auto dim=size();
        auth.setup(host,dir);
        master=forkpty(&login,nullptr,&editorTTY,&dim);
        if(!master){auth.enable();sshExec(host,sock,Channel::Master);}
        if(master<0){auth.stop();rmdir(dir.c_str());throw runtime_error("创建终端失败");}
        setup(login);pty=login;
    }
    ~Tab(){
        auth.stop();
        if(fd>=0)close(fd);
        if(online){close(pty);reap(child);}
        if(local)return;
        close(login);reap(monitor);reap(master);unlink(sock.c_str());rmdir(dir.c_str());
    }
    void resize(int width,int height){
        if(cols==width&&rows==height)return;
        cols=width;rows=height;auto dim=size();ioctl(pty,TIOCSWINSZ,&dim);
        vterm_set_size(screen.vt,rows,cols);screen.cache.clear();dirty=true;
    }
    void pump(){
        if(dead)return;
        if(!online&&access(sock.c_str(),F_OK)==0){
            auto dim=size();int next=-1;child=forkpty(&next,nullptr,&editorTTY,&dim);
            if(!child)sshExec(host,sock,Channel::Shell);
            if(child<0){dead=true;return;}
            pty=next;setup(pty);online=true;host.last=time(nullptr);pending.clear();statsDirty=true;
            fd=startMonitor(host,sock,monitor);if(fd>=0)setup(fd);
            dirty=true;
        }
        char buf[16384];
        if(online&&!local){auto n=read(login,buf,sizeof buf);if(!n||(n<0&&errno!=EAGAIN&&errno!=EINTR)){dead=true;return;}}
        for(int round=0;round<8;round++){
            auto n=read(pty,buf,sizeof buf);
            if(n<=0){if(!n||(errno!=EAGAIN&&errno!=EINTR))dead=true;break;}
            vterm_input_write(screen.vt,buf,n);vterm_screen_flush_damage(screen.screen);dirty=true;
            auto len=vterm_output_read(screen.vt,buf,sizeof buf);if(pending.size()<65536)pending.append(buf,len);
        }
        if(!pending.empty()){auto n=write(pty,pending.data(),pending.size());if(n>0)pending.erase(0,n);}
        if(fd<0)return;
        auto n=read(fd,buf,sizeof buf);
        if(n==0||(n<0&&errno!=EAGAIN&&errno!=EINTR)){close(fd);fd=-1;statsDirty=true;}
        for(int j=0;j<n;++j){if(buf[j]=='\n'){if(stats.ingest(record))statsDirty=true;record.clear();}else if(record.size()<512)record+=buf[j];}
    }
};
static vector<unique_ptr<Tab>> tabs;
static int current=0;
void serviceTabs(){for(auto& tab:tabs)tab->pump();}
vector<Target> connected(){
    vector<Target> out;
    for(auto& t:tabs)if(!t->local&&t->online&&!t->dead){
        string dir;
        for(int i=0;i<2;i++)if(t->paths.endpoint[i]==t->sock)dir=t->paths.path[i];
        out.push_back({t->host,t->sock,dir});
    }
    return out;
}
int shownTabs(){return min(int(tabs.size()),max(1,(W-34)/17));}
string tabTools(const Screen& s){
    if(s.history.offset)return " ↑ 回看 "+to_string(s.history.offset)+" 行  Esc 到底";
    return " "+shortcuts.label("new_tab")+" 新建  "+
        (tabs[current]->local?shortcuts.label("local")+" 本地":shortcuts.label("files")+" 文件")+
        "  "+shortcuts.label("highlight")+" 高亮"+(s.highlight?"开":"关");
}
void drawTabs(){
    if(H<12||W<54)return;
    auto& screen=tabs[current]->screen;
    int shown=shownTabs();int start=max(0,current-shown+1);
    cout<<at(H)<<reset<<"\033[K";
    for(int i=start;i<start+shown;++i)cout<<(i==current?"\033[48;5;24m": "")<<(i==current?mint:dim)<<fit(" "+to_string(i+1)+" "+tabs[i]->host.name,17)<<reset;
    cout<<(screen.history.offset?gold:mint)<<tabTools(screen)<<reset;
}
// One-based terminal coordinates; top is the first PTY row, below the title.
struct View {int index,left,top,width,height;};
static vector<View> arrange(bool split,int layout){
    auto& t=*tabs[current];
    int count=int(tabs.size()),available=shellRows(false);
    int nx=layout==1?1:W/24,ny=layout==0?1:available/6;
    if(!split||count<2||nx*ny<2)return {{current,1,1,W,shellRows(t.panel,t.compact)}};
    int capacity=nx*ny,start=current/capacity*capacity,n=min(count-start,capacity);
    int cols=1;
    if(layout==0)cols=n;
    if(layout==2){
        while(cols*cols<n||cols*ny<n)++cols;
        cols=min(cols,nx);
    }
    int rows=(n+cols-1)/cols;
    vector<View> result;
    for(int i=0;i<n;++i){
        int r=i/cols,c=i%cols,k=min(cols,n-r*cols);
        int x=c*W/k,y=r*available/rows;
        if(r>0)++y; // Reserve a separator row before the next title.
        result.push_back({start+i,x+1,y+2,(c+1)*W/k-x-(c+1<k),(r+1)*available/rows-y-1});
    }
    return result;
}

static void drawDividers(const vector<View>& views){
    cout<<blue;
    for(auto v:views){
        if(v.left>1){
            for(int y=v.top-1;y<v.top+v.height;++y)
                cout<<at(y,v.left-1)<<"│";
        }
        if(v.left!=1||v.top==2)continue;
        int row=v.top-2;
        // Adjacent grid rows may have different column counts.
        vector<int> joints(W+1);
        for(auto other:views){
            if(other.left==1)continue;
            if(other.top+other.height==row)joints[other.left-1]|=1;
            if(other.top==v.top)joints[other.left-1]|=2;
        }
        const char* glyph[]={"─","┴","┬","┼"};
        cout<<at(row);
        for(int x=1;x<=W;++x)cout<<glyph[joints[x]];
    }
    cout<<reset;
}

void workspace(vector<Host>& hosts,const string& home,const string& file,Terminal& tty){
    editorTTY=tty.saved;signal(SIGPIPE,SIG_IGN);pumpTabs=serviceTabs;
    string message="按 i 导入，a 添加，Enter 连接";bool add=true,refresh=true;
    if(!shortcuts.warning.empty())message=shortcuts.warning;
    auto openLocal=[](){
        tabs.emplace_back(make_unique<Tab>(Host{"本地 LOCAL","","",""},true));
        current=int(tabs.size())-1;
    };
    bool split=false;int layout=0;
    const string labels[]={"左右","上下","网格"};
    time_t lastSecond=0;
    int lastOffset=-1;bool lastHighlight=false;
    while(!stopping){
        if(add||tabs.empty()){
            int idx=selectHost(hosts,home,file,tabs.empty()?message:"新建标签 · q 返回原会话");
            if(idx==OpenLocal)openLocal();
            else if(idx<0&&tabs.empty())break;
            if(idx>=0){tabs.emplace_back(make_unique<Tab>(hosts[idx]));current=int(tabs.size())-1;}
            add=false;refresh=true;
        }
        serviceTabs();
        for(int i=int(tabs.size())-1;i>=0;--i){
            auto& t=*tabs[i];
            if(!t.local&&t.online)for(auto& h:hosts)if(h.target==t.host.target&&h.port==t.host.port&&h.address==t.host.address&&h.last<t.host.last){h.last=t.host.last;save(file,hosts);}
            if(!t.dead)continue;
            message="已断开 · "+t.host.name;tabs.erase(tabs.begin()+i);refresh=true;
            if(i<current)--current;
        }
        if(tabs.empty()){split=false;current=0;continue;}
        current=min(current,int(tabs.size())-1);auto& t=*tabs[current];int action=0;
        if(!t.online&&t.auth.interact(t.master,t.host,t.dead)){refresh=true;continue;}
        if(t.online&&t.auth.listener>=0){t.auth.offer();refresh=true;if(t.dead)continue;}
        if(t.files&&t.online){
            action=0;browseFiles(t.host,t.sock,t.paths,t.pty,t.dead,action);
            t.files=action==10||action==11;refresh=true;
        }else{
            if(resizeUI())refresh=true;
            auto views=arrange(split,layout);
            bool divided=views.front().top>1;
            View focus=views.front();
            if(refresh)cout<<"\033[?25l\033[2J";
            if(refresh&&divided)drawDividers(views);
            bool painted=refresh;
            for(auto v:views){
                auto& pane=*tabs[v.index];
                if(v.index==current)focus=v;
                pane.resize(v.width,v.height);
                if(refresh){pane.screen.cache.clear();pane.dirty=true;}
                if(divided&&(refresh||pane.statsDirty)){
                    bool active=v.index==current;
                    string title=(active?"> ":"  ")+to_string(v.index+1)+" "+labels[layout]+" "+pane.host.name;
                    if(!pane.online)title+=" 连接中";
                    else if(pane.panel&&pane.stats.cpu>=0)title+=" CPU "+to_string(int(pane.stats.cpu))+"%";
                    cout<<"\033[?25l"<<at(v.top-1,v.left)<<(active?"\033[48;5;24m":"")<<(active?mint:dim)<<fit(title,v.width)<<reset;
                    pane.statsDirty=false;painted=true;
                }
                if(pane.dirty){
                    cout<<"\033[?25l";
                    pane.screen.paint(v.height,v.width,v.left,v.top);
                    pane.dirty=false;painted=true;
                }
            }
            int height=divided?0:shellRows(false)-t.rows;
            time_t currentSecond=time(nullptr);
            bool paintStats=height&&(refresh||t.statsDirty||currentSecond!=lastSecond);
            bool paintTabs=refresh||lastOffset!=t.screen.history.offset||lastHighlight!=t.screen.highlight;
            if(painted||paintStats||paintTabs){
                cout<<"\033[?25l";
                if(paintStats){
                    t.stats.draw(t.rows,height,t.host.name,!t.online?"正在连接…":t.fd<0?"监控不可用":"采样中…");
                    lastSecond=currentSecond;t.statsDirty=false;
                }
                if(paintTabs){
                    drawTabs();lastOffset=t.screen.history.offset;lastHighlight=t.screen.highlight;
                }
                t.screen.cursor(focus.left,focus.top);refresh=false;
            }
            pollfd p[]={{0,short(t.pending.size()<65536?POLLIN:0),0},{t.pty,POLLIN,0}};
            if(poll(p,2,35)<=0||!p[0].revents)continue;
            char buf[8192];auto n=read(0,buf,sizeof buf);if(n<=0)break;
            string input(buf,n);
            for(size_t i=0;i<input.size();++i){int c=(unsigned char)input[i];
                size_t begin=i;
                if(c==27&&mouseReport(input,i)){
                    auto& m=pointerEvent;
                    int event=m.parse(input.substr(begin,i-begin+1));
                    if(!event)continue;
                    if(m.y==H&&H>=12&&W>=54&&event==Click){
                        int shown=shownTabs(),index=(m.x-1)/17;
                        if(index<shown){current=max(0,current-shown+1)+index;refresh=true;break;}
                        if(t.screen.history.offset){t.screen.history.offset=0;t.dirty=true;}
                        else if(t.online){
                            int tool=barKey(1+shown*17,tabTools(t.screen),"tfg");
                            if(tool=='t'){action=20;break;}
                            if(tool=='f'){if(t.local)action=14;else t.files=true;break;}
                            if(tool=='g'){t.screen.highlight=!t.screen.highlight;t.dirty=true;}
                        }
                        continue;
                    }
                    if(divided&&event==Click){
                        for(auto v:views)if(m.x>=v.left&&m.x<v.left+v.width&&m.y>=v.top-1&&m.y<v.top+v.height)current=v.index;
                        if(current!=focus.index){refresh=true;break;}
                    }
                    int mx=m.x-focus.left,my=m.y-focus.top;
                    if(!t.online||mx<0||my<0||mx>=t.cols||my>=t.rows)continue;
                    auto& screen=t.screen;
                    if(screen.remoteMouse&&!screen.history.offset){
                        vterm_mouse_move(screen.vt,my,mx,VTERM_MOD_NONE);
                        int button=event==Click?1:event==WheelUp?4:5;
                        vterm_mouse_button(screen.vt,button,true,VTERM_MOD_NONE);
                        if(button==1)vterm_mouse_button(screen.vt,button,false,VTERM_MOD_NONE);
                        char reply[256];auto len=vterm_output_read(screen.vt,reply,sizeof reply);
                        t.pending.append(reply,len);
                    }else if(!screen.alternate&&event!=Click){
                        screen.history.moveBy(event==WheelUp?3:-3);t.dirty=true;
                    }
                    continue;
                }
                int raw=c;c=shortcuts.action(raw);
                if(c==2||c==15){
                    if(c==2)split=!split;
                    else {layout=(layout+1)%3;split=true;}
                    refresh=true;continue;
                }
                if(c==14&&n==1){action=14;break;}
                if(c==24||(!t.online&&raw==3)){t.dead=true;break;}
                if(c==16&&!t.local&&n==1&&t.online&&!t.screen.alternate){
                    t.compact=!t.compact;t.panel=true;refresh=true;continue;
                }
                if(c==29&&!t.local){t.panel=!t.panel;refresh=true;continue;}
                if(c==6&&!t.local&&t.online){t.files=true;break;}
                if(c==7&&n==1&&t.online){t.screen.highlight=!t.screen.highlight;t.dirty=true;continue;}
                auto& history=t.screen.history;
                if((c==10||c==11)&&n==1&&t.online&&!t.screen.alternate){
                    history.moveBy((c==11?1:-1)*max(1,t.rows/2));t.dirty=true;continue;
                }
                if(c==20||((c==8||c==12)&&tabs.size()>1&&n==1)){action=c;break;}
                if(history.offset){history.offset=0;t.dirty=true;if(raw==27&&input.size()==1)continue;}
                t.pending+=input[i];
            }
        }
        if(action==14){openLocal();refresh=true;}
        else if(action==20)add=true;
        else if(action){int count=tabs.size();current=(current+((action==8||action==11)?-1:1)+count)%count;
            if(t.files){
                while(tabs[current]->local||!tabs[current]->online)
                    current=(current+(action==11?-1:1)+count)%count;
                tabs[current]->files=true;
            }
            refresh=true;
        }
    }
    pumpTabs=nullptr;tabs.clear();
}
