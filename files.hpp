#pragma once
#include "sftp.hpp"
#ifdef __linux__
#include <sys/syscall.h>
#endif
#include <set>
#include "actions.hpp"
struct FileState{set<string> checked;bool selectedOnly=false;string path[2],endpoint[2];bool initialized=false;int pos[2]={0,0};int active=0;int order[2]={0,0};bool reverse[2]={false,false};bool hidden=false;};
string humanSize(uint64_t n){int i=0;double value=n;while(value>=1024&&i<5){value/=1024;i++;}return (i?decimal(value):to_string(n))+"BKMGTP"[i];}
struct Pane{
    vector<Entry> items;set<string> marks;
    void load(Sftp& s,FileState& state,int side,string path,string focus=""){
        auto v=listPath(s,!state.endpoint[side].empty(),path);
        if(!state.hidden)v.erase(remove_if(v.begin(),v.end(),[](auto& e){return e.name[0]=='.';}),v.end());
        sort(v.begin(),v.end(),[&](const Entry& a,const Entry& b){
            if(a.dir()!=b.dir())return a.dir();
            auto& x=state.reverse[side]?b:a;auto& y=state.reverse[side]?a:b;
            int by=state.order[side];
            if(by==1&&x.size!=y.size)return x.size>y.size;
            if(by==2&&x.modified!=y.modified)return x.modified>y.modified;
            if(by==3){auto ext=[](const Entry& e){return lower(fs::path(e.name).extension().string());};if(ext(x)!=ext(y))return ext(x)<ext(y);}
            return x.name<y.name;
        });
        int& pos=state.pos[side];if(path!=state.path[side])pos=0;
        for(size_t i=0;i<v.size();++i)if(v[i].name==focus)pos=i;
        pos=clamp(pos,0,max(0,int(v.size())-1));items=std::move(v);state.path[side]=path;marks.clear();
    }
    void draw(FileState& st,int side,const Host& h){
        int x=1+side*(W/2),w=W/2-2,rows=H-8,pos=st.pos[side];bool active=side==st.active;
        string color=active?mint:dim;
        cout<<at(1,x)<<color<<boldStyle<<fit((!st.endpoint[side].empty()?" ◈ SFTP  "+h.name:" ◈ LOCAL  本机")+"  ["+to_string(items.size())+"]",w)<<reset;
        const string labels[]={"名称","大小","时间","类型"};
        cout<<at(1,x+w-8)<<color<<labels[st.order[side]]<<(st.reverse[side]?" ↕":" ·")<<reset;
        string path=st.path[side];if(path.size()>size_t(w))path="…"+path.substr(path.size()-w+2);
        cout<<at(2,x)<<color<<fit(path,w)<<at(3,x)<<rep("─",w);
        int start=max(0,pos-rows+1);
        for(int i=0;i<rows&&start+i<int(items.size());++i){auto& e=items[start+i];bool selected=pos==start+i;
            cout<<at(i+4,x)<<(selected?(active?"\033[48;5;24m":"\033[48;5;238m"):"")<<gold<<(marks.count(e.name)?"● ":selected?"› ":"  ")<<(e.dir()?blue:S_ISLNK(e.mode)?gold:"\033[97m")<<fit(e.name,w-11)<<dim<<fit(e.dir()?" DIR":S_ISLNK(e.mode)?" LINK":" "+humanSize(e.size),9)<<reset;
        }
        if(items.empty())cout<<at(4,x)<<dim<<"  (空目录)";
        cout<<at(H-4,x)<<color<<rep("─",w)<<reset;
    }
};
int pickEndpoint(const vector<Target>& choices,const string& active,int side){
    int pos=0;
    for(int i=0;i<int(choices.size());i++)if(choices[i].socket==active)pos=i;
    for(;;){
        cout<<reset<<"\033[2J"<<at(1)<<mint<<(side?"右栏":"左栏")<<" · 选择主机"<<at(2)<<dim<<"j/k 移动   Enter 绑定   Esc 返回";
        int first=max(0,pos-max(1,H-5)+1);
        for(int i=first;i<int(choices.size())&&i-first<H-4;i++){
            auto& choice=choices[i];
            string text=i?to_string(i)+"  "+choice.host.name+"  ·  "+choice.host.target:"0  LOCAL  本机";
            cout<<at(4+i-first)<<(i==pos?"\033[48;5;24m":"")<<mint<<fit(text,W-1)<<reset;
        }
        cout<<flush;int c=key(false,true);
        if(c==WheelUp)c='k';
        if(c==WheelDown)c='j';
        if(c==Click){
            int y=pointerEvent.y,i=first+y-4;
            if(y==2)c=barKey(1,"j/k 移动   Enter 绑定   Esc 返回"," \r\033");
            else if(y>=4&&y<H&&i<int(choices.size())){
                pos=i;if(pointerEvent.twice("bind:"+to_string(i)))return pos;
            }
        }
        if(c==27||c==3||c=='q')return -1;
        if(c==13)return pos;
        if(c=='j'||c==1002)pos=min(pos+1,int(choices.size())-1);
        if(c=='k'||c==1001)pos=max(0,pos-1);
        if(c>='0'&&c<='9'&&c-'0'<int(choices.size()))pos=c-'0';
    }
}
// Cache previews only for the lifetime of this overview, not the SFTP channels.
template<class Preview>
static int overview(FileState& state,Target& dest,bool& disconnect,Preview preview){
    map<string,string> cache;
    int pos=0;
    while(!stopping&&!disconnect){
        auto hosts=connected();
        if(hosts.empty())return -1;
        auto& checked=state.checked;
        for(auto it=checked.begin();it!=checked.end();){
            if(none_of(hosts.begin(),hosts.end(),[&](auto& t){return t.socket==*it;}))it=checked.erase(it);
            else ++it;
        }
        if(checked.empty())state.selectedOnly=false;
        if(state.selectedOnly)hosts.erase(remove_if(hosts.begin(),hosts.end(),[&](auto& t){return !checked.count(t.socket);}),hosts.end());
        int n=int(hosts.size()),page=max(1,(H-4)/3);
        pos=clamp(pos,0,n-1);
        int first=pos/page*page;
        cout<<"\033[2J"<<at(1)<<mint<<fit(string("目录总览 · ")+(state.selectedOnly?"仅选中":"全部主机")+"  "+to_string(pos+1)+"/"+to_string(n)+"  已选 "+to_string(checked.size()),W)<<reset;
        cout<<at(2)<<fit("Space 勾选  v 全部/仅选中  R 刷新  q 返回",W)<<at(H)<<fit("j/k 移动  h 绑定左栏  l 绑定右栏  Enter 当前栏",W)<<flush;
        for(int i=first;i<min(n,first+page)&&H>=7&&!disconnect;++i){
            auto& host=hosts[i];int row=3+(i-first)*3;
            cout<<at(row)<<(pos==i?mint:dim)<<(checked.count(host.socket)?"[x] ":"[ ] ")<<fit((pos==i?"> ":"  ")+host.host.name,max(0,W-4))<<reset<<flush;
            if(!cache.count(host.socket)){
                try{cache[host.socket]=preview(host);}
                catch(const exception& e){cache[host.socket]=string("无法读取：")+e.what();}
            }
            cout<<at(row+1)<<fit(cache.at(host.socket),W)<<flush;
        }
        int c=key(false,true);
        if(c=='q'||c==27||c==3)return -1;
        if(c==Click){
            int y=pointerEvent.y;
            if(y==2)c=barKey(1,"Space 勾选  v 全部/仅选中  R 刷新  q 返回"," vRq");
            else if(y==H)c=barKey(1,"j/k 移动  h 绑定左栏  l 绑定右栏  Enter 当前栏"," hl\r");
            else if(y>=3&&y<3+page*3&&first+(y-3)/3<n){pos=first+(y-3)/3;c=' ';}
            else continue;
        }
        auto& id=hosts[pos].socket;
        if(c=='j'||c==1002||c==WheelDown)++pos;
        else if(c=='k'||c==1001||c==WheelUp)--pos;
        else if(c==' '){if(!checked.erase(id))checked.insert(id);}
        else if(c=='v'||c=='V'){state.selectedOnly=!state.selectedOnly;pos=0;}
        else if(c=='R')cache.clear();
        else if(c=='h'||c=='l'||c==13){dest=hosts[pos];return c==13?state.active:int(c=='l');}
    }
    return -1;
}

void fileLoop(Sftp& base,const string& sock,FileState& st,int pty,bool& disconnect,int& action){
    Pane panes[2];string msg;vector<Entry> clip;string origin;int source=-1;
    unique_ptr<Sftp> extra[2];Host names[2];
    if(!st.initialized){st.endpoint[1]=sock;st.initialized=true;}
    auto channel=[&](int i)->Sftp&{return extra[i]?*extra[i]:base;};
    auto choices=[](){auto v=connected();v.insert(v.begin(),Target{});return v;};
    auto bindPane=[&](int i,const Target& dest,bool restore){
        unique_ptr<Sftp> candidate;
        if(!dest.socket.empty()&&dest.socket!=sock){candidate=make_unique<Sftp>(dest.host,dest.socket);candidate->init();}
        Sftp& client=candidate?*candidate:base;
        string dir=restore?st.path[i]:dest.path;
        if(dir.empty())dir=dest.socket.empty()?fs::current_path().string():client.home();
        FileState next=st;next.endpoint[i]=dest.socket;
        panes[i].load(client,next,i,dir);
        st=next;extra[i]=std::move(candidate);names[i]=dest.host;
    };
    auto list=choices();
    for(int i=0;i<2;i++){
        auto it=find_if(list.begin(),list.end(),[&](auto& t){return t.socket==st.endpoint[i];});
        if(it==list.end())throw runtime_error("已绑定的主机断开，请重新打开面板");
        bindPane(i,*it,true);
    }
    auto reload=[&](){for(int i=0;i<2;i++)panes[i].load(channel(i),st,i,st.path[i]);};
    bool paint=true;
    while(!stopping&&!disconnect){
        pollfd shell{pty,0,0};if(poll(&shell,1,0)>0&&(shell.revents&(POLLHUP|POLLERR)))return;
        const string tools="b 选主机  ^H/L 左右  ^J/K 标签  hjkl 浏览  s 排序  q 返回";
        const string ops="o 打开  e 编辑  Space 多选  t 传输  M 分发  y 复制  p 粘贴";
        const string manage="a 建目录  r 改名  d 删除  . 隐藏  / 查找  V 主机总览";
        if(paint){cout<<"\033[?25l\033[2J"<<reset;
            if(W<56||H<12)cout<<at(1)<<"Resize to 56 x 12 · q return";
            else{
                for(int r=1;r<=H-4;++r)cout<<at(r,W/2)<<dim<<"│";
                panes[0].draw(st,0,names[0]);panes[1].draw(st,1,names[1]);
                auto& pane=panes[st.active];int pos=st.pos[st.active];
                string info=!pane.items.empty()?pane.items[pos].name+"  "+dateOf(pane.items[pos].modified)+"  "+humanSize(pane.items[pos].size):"";
                cout<<at(H-3)<<gold<<fit(msg.empty()?info:msg,W-1,false)
                    <<at(H-2)<<mint<<fit(tools,W,false)<<at(H-1)<<blue<<fit(ops,W,false)
                    <<at(H)<<dim<<fit(manage+"  标记 "+to_string(pane.marks.size()),W,false)<<reset;
            }cout<<flush;paint=false;
        }
        if(disconnect)return;
        int c=key(true,true);if(!c)continue;paint=true;msg.clear();
        if(c>=Click&&W>=56&&H>=12){
            int x=pointerEvent.x,y=pointerEvent.y;
            if(y<=H-4)st.active=x>W/2;
            int side=st.active,local=x-side*(W/2);
            auto& pos=st.pos[side];auto& list=panes[side].items;
            if(c==WheelUp)c='k';
            else if(c==WheelDown)c='j';
            else if(y==1)c=local>=W/2-9?'s':'b';
            else if(y==2)c='h';
            else if(y>=4&&y<H-4){
                int index=max(0,pos-(H-8)+1)+y-4;
                if(index>=int(list.size()))continue;
                pos=index;
                if(local<=2){
                    auto& marks=panes[side].marks;
                    if(!marks.erase(list[pos].name))marks.insert(list[pos].name);
                    continue;
                }
                if(!pointerEvent.twice("file:"+to_string(side)+":"+st.path[side]+"/"+list[pos].name))continue;
                c=list[pos].dir()?'l':'o';
            }else if(y==H-2){c=barKey(1,tools,"b   sq");if(c==' ')continue;}
            else if(y==H-1)c=barKey(1,ops,"oe tMyp");
            else if(y==H)c=barKey(1,manage,"ard./V");
            else continue;
        }
        int side=st.active;auto& pane=panes[side];auto& pos=st.pos[side];auto& path=st.path[side];int n=pane.items.size();
        Sftp& s=channel(side);bool remote=!st.endpoint[side].empty();

        if(c==10||c==11||c==20){action=c;return;}
        if(c==8||c==12){st.active=c==12;continue;}
        if(c==24){disconnect=true;return;}if(c=='q'||c==27||c==6||c==3)return;
        if(W<56||H<12)continue;
        try{
            if(c=='\t'){st.active=1-side;continue;}
            if(c=='V'){
                Target dest;
                int target=overview(st,dest,disconnect,[&](const Target& host){
                    Sftp* client=host.socket==sock?&base:nullptr;
                    string path=host.path;
                    for(int i=0;i<2;++i)if(st.endpoint[i]==host.socket){client=&channel(i);path=st.path[i];}
                    unique_ptr<Sftp> temporary;
                    if(!client){
                        temporary=make_unique<Sftp>(host.host,host.socket);
                        client=temporary.get();client->init();
                    }
                    if(path.empty())path=client->home();
                    auto entries=listPath(*client,true,path);
                    string names;
                    for(auto& e:entries){
                        if(!st.hidden&&!e.name.empty()&&e.name[0]=='.')continue;
                        names+=e.name+(e.dir()?"/  ":"  ");
                        if(names.size()>size_t(W)*4)break;
                    }
                    return fit(path,W/3)+" │ "+(names.empty()?"(空)":names);
                });
                if(target<0||disconnect)continue;
                if(st.endpoint[target]!=dest.socket){
                    for(int i=0;i<2;++i)if(st.endpoint[i]==dest.socket)dest.path=st.path[i];
                    bindPane(target,dest,false);clip.clear();source=-1;
                }
                st.active=target;continue;
            }
            if(c=='b'){
                auto options=choices();int atIndex=pickEndpoint(options,st.endpoint[side],side);
                if(atIndex<0)continue;
                auto& dest=options[atIndex];if(dest.socket==st.endpoint[side])continue;
                bindPane(side,dest,false);clip.clear();source=-1;continue;
            }
            if(c=='j'||c==1002){if(pos+1<n)++pos;continue;}
            if(c=='k'||c==1001){if(pos)--pos;continue;}
            if(c=='s'||c=='S'){
                if(c=='s')st.order[side]=(st.order[side]+1)%4;else st.reverse[side]=!st.reverse[side];
                auto selected=pane.marks;pane.load(s,st,side,path,n?pane.items[pos].name:"");pane.marks=selected;continue;
            }
            if(c=='g'||c=='G'){pos=c=='g'?0:max(0,n-1);continue;}
            if(c=='R'||c=='.'){if(c=='.')st.hidden=!st.hidden;reload();continue;}
            if(c=='h'||c==127){auto p=fs::path(path);pane.load(s,st,side,p.parent_path().string(),p.filename().string());continue;}
            if(c=='/'){string query;if(prompt("查找",query))for(int i=1;i<=n;++i){int j=(i+pos)%n;if(lower(pane.items[j].name).find(lower(query))!=string::npos){pos=j;break;}}continue;}
            if(c=='a'){string name;if(prompt("新建目录",name)){makeFolder(s,remote,joinPath(path,name));pane.load(s,st,side,path,name);}continue;}
            if(c=='y'||c=='t'||c=='p'){
                if(c!='p'){
                    if(!n)continue;
                    clip.clear();source=side;origin=path;
                    if(pane.marks.empty())clip.push_back(pane.items[pos]);else for(auto& item:pane.items)if(pane.marks.count(item.name))clip.push_back(item);
                    if(c=='y'){msg="已复制选择 · Tab 到另一侧，按 p 粘贴";continue;}
                }else if(clip.empty()||side==source){msg="请先在另一侧按 y 选择文件";continue;}
                int dest=1-source;bool fromRemote=!st.endpoint[source].empty(),toRemote=!st.endpoint[dest].empty();
                if(st.endpoint[source]==st.endpoint[dest])throw runtime_error("请用 b 为两栏选择不同主机");
                Transfer transfer{channel(fromRemote?source:dest),fromRemote,disconnect};
                if(fromRemote&&toRemote)transfer.peer=&channel(dest);
                for(auto& item:clip)transfer.copy(item,origin,st.path[1-source]);
                msg="完成 · "+to_string(transfer.count)+" 项";clip.clear();reload();continue;
            }
            if(!n)continue;
            Entry e=pane.items[pos];string full=joinPath(path,e.name);
            if(c=='o'||c=='e'){
                msg=localApp(s,remote,e,path,c=='e',disconnect);pane.load(s,st,side,path,e.name);continue;
            }
            if(c=='M'){
                vector<Entry> items;if(pane.marks.empty())items.push_back(e);
                else for(auto& item:pane.items)if(pane.marks.count(item.name))items.push_back(item);
                msg=distribute(s,remote,path,items,disconnect);reload();continue;
            }
            if(c==' '){if(!pane.marks.erase(e.name))pane.marks.insert(e.name);if(pos+1<n)++pos;}
            if(c=='l'||c==13){if(e.dir())pane.load(s,st,side,full);else msg="按 t 传至对侧，或 y 复制";}
            if(c=='r'){
                string name=e.name;if(!prompt("新名称",name)||name==e.name)continue;
                string dest=joinPath(path,name);
                if(remote)s.call(18,field(full)+field(dest));
                else {
#ifdef __APPLE__
                    if(renamex_np(full.c_str(),dest.c_str(),RENAME_EXCL))throw runtime_error(strerror(errno));
#elif defined(__linux__) && defined(SYS_renameat2)
                    if(syscall(SYS_renameat2,AT_FDCWD,full.c_str(),AT_FDCWD,dest.c_str(),1))throw runtime_error(strerror(errno));
#else
                    throw runtime_error("当前系统不支持安全改名");
#endif
                }
                pane.load(s,st,side,path,name);
            }
            if(c=='d'){
                cout<<at(H-3)<<"\033[K"<<red<<fit((remote?"远程删除 ":"本地删除 ")+e.name,W-1,false)<<reset;string answer;
                if(!prompt("输入 yes 删除",answer)||answer!="yes")continue;
                if(remote)s.call(e.dir()?15:13,field(full));
                else if(e.dir()?rmdir(full.c_str()):unlink(full.c_str()))throw runtime_error(strerror(errno));
                pane.load(s,st,side,path);
            }
        }catch(const exception& e){msg="! "+string(e.what());if(!disconnect)reload();}
    }
}
void browseFiles(const Host& h,const string& sock,FileState& state,int pty,bool& disconnect,int& action){
    cout<<"\033[?25l\033[2J"<<at(1)<<mint<<"SFTP · 读取目录…"<<reset<<flush;
    try{Sftp s(h,sock);s.init();fileLoop(s,sock,state,pty,disconnect,action);}
    catch(const exception& e){state=FileState{};cout<<at(2)<<red<<fit(e.what(),W-1,false)<<at(3)<<reset<<"按任意键返回终端"<<flush;if(key()==24)disconnect=true;}
}
