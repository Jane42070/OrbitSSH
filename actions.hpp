#pragma once
#include "sftp.hpp"
struct Target{Host host;string socket,path;};
vector<Target> connected();
struct Scratch{
    string dir;bool keep=false;
    Scratch(){char tmp[]="/tmp/orbit-file.XXXXXX";if(!mkdtemp(tmp))throw runtime_error(strerror(errno));dir=tmp;}
    ~Scratch(){if(!keep){error_code err;fs::remove_all(dir,err);}}
};
void launch(const string& path,bool edit){
    vector<string> args;
    if(edit){
        const char* editor=getenv("VISUAL");if(!editor||!*editor)editor=getenv("EDITOR");
        istringstream tokens(editor&&*editor?editor:"vi");string word;while(tokens>>word)args.push_back(word);
        if(args.empty())throw runtime_error("编辑器配置为空");
    }else{
#ifdef __APPLE__
        args={"open"};
#else
        args={"xdg-open"};
#endif
    }
    args.push_back(path);vector<char*> argv;for(auto& a:args)argv.push_back(a.data());argv.push_back(nullptr);
    termios raw{};tcgetattr(0,&raw);cout<<mouseOff<<reset<<"\033[?25h\033[?7h\033[?1049l"<<flush;tcsetattr(0,TCSANOW,&editorTTY);
    auto prev=signal(SIGINT,SIG_IGN);pid_t child=fork();
    if(!child){signal(SIGINT,SIG_DFL);signal(SIGPIPE,SIG_DFL);execvp(argv[0],argv.data());_exit(127);}
    int status=0;pid_t result=-1;
    if(child>0)while((result=waitpid(child,&status,WNOHANG))==0){if(pumpTabs)pumpTabs();usleep(30000);}
    signal(SIGINT,prev);tcsetattr(0,TCSANOW,&raw);cout<<"\033[?1049h\033[?25l\033[?7l\033[2J"<<mouseOn<<flush;resizeUI();
    if(result<0||!WIFEXITED(status)||WEXITSTATUS(status)!=0)throw runtime_error("应用启动或退出失败，请检查 EDITOR / VISUAL");
}
bool sameContent(const string& a,const string& b){
    ifstream x(a,ios::binary),y(b,ios::binary);char u[32768],v[32768];
    if(!x||!y)throw runtime_error("无法读取编辑副本");
    do{x.read(u,sizeof u);y.read(v,sizeof v);
        if(x.bad()||y.bad())throw runtime_error("读取副本失败");
        if(x.gcount()!=y.gcount()||memcmp(u,v,x.gcount()))return false;
    }while(x.gcount());return true;
}
string localApp(Sftp& s,bool remote,const Entry& e,const string& path,bool edit,bool& quit){
    if(!e.regular())throw runtime_error("请选择普通文件");
    if(!remote){launch(joinPath(path,e.name),edit);return "已返回";}
    if(!edit){string answer;cout<<at(H-1)<<red<<"\033[K"<<fit("请仅打开可信远程文件："+e.name,W-1,false);if(!prompt("输入 yes 打开",answer)||answer!="yes")return "已取消";}
    Scratch work;Transfer down{s,true,quit};down.copy(e,path,work.dir);
    string local=joinPath(work.dir,e.name),original=joinPath(path,e.name);
    if(!edit){launch(local,false);cout<<at(2)<<gold<<fit("本地副本："+local,W,false)<<at(4)<<reset<<"关闭查看应用后，按任意键清理副本"<<flush;key();return "已清理本地副本";}
    Scratch baseline;string before=baseline.dir+"/original";fs::copy_file(local,before);
    try{
        launch(local,true);
        struct stat st{};if(lstat(local.c_str(),&st)||!S_ISREG(st.st_mode))throw runtime_error("本地副本异常");
        if(sameContent(local,before))return "内容未更改";
        string answer;cout<<at(2)<<gold<<fit("写回远端："+original,W,false)<<at(4)<<reset<<"yes 写回 · 其它键保留本地副本";
        if(!prompt("确认写回",answer)||answer!="yes"){work.keep=true;return "副本："+local;}
        auto current=s.list(path);auto it=find_if(current.begin(),current.end(),[&](auto& x){return x.name==e.name;});
        if(it==current.end()||!it->regular()||it->modified!=e.modified||it->size!=e.size||it->mode!=e.mode)throw runtime_error("远程文件已变化");
        Scratch verify;down.copy(*it,path,verify.dir);if(!sameContent(before,joinPath(verify.dir,e.name)))throw runtime_error("远程内容冲突");
        string tmp=".orbit-"+fs::path(work.dir).filename().string();string staged=joinPath(path,tmp);
        Scratch upload;fs::copy_file(local,joinPath(upload.dir,tmp));
        Transfer up{s,false,quit};up.copy({tmp,uint64_t(st.st_size),unsigned(st.st_mode)},upload.dir,path);
        try{
            s.call(9,field(staged)+u32(4)+u32(e.mode&0777));
            s.call(200,field("posix-rename@openssh.com")+field(staged)+field(original));
        }catch(...){try{s.call(13,field(staged));}catch(...){}throw;}
        return "已写回 "+e.name;
    }catch(const exception& err){work.keep=true;cout<<at(1)<<red<<fit(err.what(),W,false)<<at(3)<<reset<<"保留本地副本："<<fit(local,512,false)<<at(6)<<"按任意键返回"<<flush;if(!quit)key();return "副本："+local;}
}
string distribute(Sftp& source,bool remote,const string& path,vector<Entry> items,bool& quit){
    auto targets=connected();if(targets.empty())return "没有已连接的目标";
    vector<bool> checked(targets.size());int pos=0;
    for(;;){
        cout<<"\033[2J"<<at(1)<<mint<<"◈ 分发 "<<items.size()<<" 项 · 仅新建，不覆盖"<<at(2)<<dim<<"Space 勾选  j/k 移动  Enter 确认  Esc 取消";
        int start=max(0,pos-max(1,H-6)+1);
        for(int i=start;i<int(targets.size())&&i-start<H-5;++i){auto& t=targets[i];
            cout<<at(4+i-start)<<reset<<(i==pos?"\033[48;5;24m":"")<<(checked[i]?" [✓] ":" [ ] ")<<fit(t.host.name+" ("+t.host.target+") → "+(t.path.empty()?"登录目录":t.path),W-6);}
        cout<<reset<<at(H-1)<<fit(targets[pos].path.empty()?"登录目录":targets[pos].path,W,false)<<flush;
        int c=key(false,true);
        if(c==WheelUp)c='k';
        if(c==WheelDown)c='j';
        if(c==Click){
            int y=pointerEvent.y,i=start+y-4;
            if(y==2)c=barKey(1,"Space 勾选  j/k 移动  Enter 确认  Esc 取消"," j\r\033");
            else if(y>=4&&y<H-1&&i<int(targets.size())){pos=i;c=' ';}
        }
        if(c==24)quit=true;if(quit||c==27||c=='q'||c==3)return "已取消";
        if(c=='j'||c==1002)pos=min(pos+1,int(targets.size())-1);
        if(c=='k'||c==1001)pos=max(0,pos-1);
        if(c==' ')checked[pos]=!checked[pos];
        if(c==13&&count(checked.begin(),checked.end(),true))break;
    }
    string answer;if(!prompt("输入 yes 分发",answer)||answer!="yes")return "已取消";
    string origin=path;
    int ok=0;vector<string> results;
    for(size_t i=0;i<targets.size()&&!quit&&!stopping;i++)if(checked[i]){
        auto& t=targets[i];string label=to_string(i+1)+" "+t.host.name+" · ";
        try{
            Sftp out(t.host,t.socket);out.init();auto dest=t.path.empty()?out.home():t.path;
            Transfer up{remote?source:out,remote,quit};if(remote)up.peer=&out;
            for(auto& e:items)up.copy(e,origin,dest);
            ++ok;results.push_back(label+"完成 → "+dest);
        }catch(const exception& e){results.push_back(label+e.what());if(string(e.what())=="已取消")break;}
    }
    string summary="完成 "+to_string(ok)+" / "+to_string(count(checked.begin(),checked.end(),true))+" 个目标";
    if(!quit){cout<<"\033[2J"<<at(1)<<mint<<summary<<reset;int row=3;for(auto& r:results)if(row<H)cout<<at(row++)<<fit(r,W,false);cout<<at(H)<<"按任意键返回"<<flush;key();}
    return summary;
}
