#pragma once
#include <sys/un.h>
#ifdef __APPLE__
#include <sys/ucred.h>
#endif
string orbitPath(){
    char path[PATH_MAX]{};
#ifdef __APPLE__
    uint32_t n=sizeof path;if(_NSGetExecutablePath(path,&n))return "";
#else
    if(readlink("/proc/self/exe",path,sizeof(path)-1)<=0)return "";
#endif
    char resolved[PATH_MAX];return realpath(path,resolved)?resolved:"";
}
bool sendAll(int fd,const char* buf,size_t len){
    while(len){auto n=write(fd,buf,len);if(n<=0)return false;buf+=n;len-=n;}return true;
}
int askHelper(const char* path,const char* label){
    sockaddr_un addr{};addr.sun_family=AF_UNIX;
    if(strlen(path)>=sizeof addr.sun_path)return 1;
    strcpy(addr.sun_path,path);int fd=socket(AF_UNIX,SOCK_STREAM,0);
    if(fd<0||connect(fd,(sockaddr*)&addr,sizeof addr))return 1;
    string msg=string(getenv("SSH_ASKPASS_PROMPT")?"C":"P")+label;
    if(!sendAll(fd,msg.data(),msg.size()))return 1;
    shutdown(fd,SHUT_WR);Secret reply;
    while(reply.len<sizeof(reply.data)){
        auto n=read(fd,reply.data+reply.len,sizeof(reply.data)-reply.len);if(n<0)return 1;if(!n)break;reply.len+=n;
    }
    close(fd);if(!reply.len||reply.data[reply.len-1]!='\n')return 1;
    return sendAll(1,reply.data,reply.len)?0:1;
}
bool directHelper(int fd,pid_t master){
#ifdef __APPLE__
    pid_t pid=0;socklen_t size=sizeof pid;
    if(getsockopt(fd,SOL_LOCAL,LOCAL_PEERPID,&pid,&size))return false;
    proc_bsdinfo info{};
    return proc_pidinfo(pid,PROC_PIDTBSDINFO,0,&info,sizeof info)==sizeof info&&info.pbi_ppid==unsigned(master)&&info.pbi_uid==getuid();
#else
    ucred info{};socklen_t size=sizeof info;
    if(getsockopt(fd,SOL_SOCKET,SO_PEERCRED,&info,&size)||info.uid!=getuid())return false;
    ifstream f("/proc/"+to_string(info.pid)+"/status");string line;
    while(getline(f,line))if(line.rfind("PPid:",0)==0)return atoi(line.c_str()+5)==master;
    return false;
#endif
}
struct Auth {
    string path,exe;Effective config;Secret candidate;bool attempted=false;int listener=-1;
    void setup(const Host& host,const string& dir){
        config=resolveHost(host);exe=orbitPath();if(exe.empty())return;
        path=dir+"/ask";sockaddr_un addr{};addr.sun_family=AF_UNIX;strcpy(addr.sun_path,path.c_str());
        listener=socket(AF_UNIX,SOCK_STREAM,0);if(listener<0)return;
        fcntl(listener,F_SETFD,FD_CLOEXEC);fcntl(listener,F_SETFL,O_NONBLOCK);
        if(::bind(listener,(sockaddr*)&addr,sizeof addr)||listen(listener,4))stop();
    }
    void stop(){if(listener>=0){close(listener);listener=-1;unlink(path.c_str());}}
    ~Auth(){stop();}
    void enable(){if(listener<0)return;
        setenv("SSH_ASKPASS_REQUIRE","force",1);setenv("SSH_ASKPASS",exe.c_str(),1);setenv("ORBIT_ASK_SOCKET",path.c_str(),1);
    }
    bool interact(pid_t master,const Host& host,bool& dead){
        if(listener<0)return false;
        int fd=accept(listener,nullptr,nullptr);if(fd<0)return false;
        fcntl(fd,F_SETFD,FD_CLOEXEC);fcntl(fd,F_SETFL,0);
        timeval timeout{2,0};setsockopt(fd,SOL_SOCKET,SO_RCVTIMEO,&timeout,sizeof timeout);
        string msg;char block[512];while(msg.size()<16384){auto n=read(fd,block,sizeof block);if(n<=0)break;msg.append(block,n);}
        if(msg.empty()){close(fd);return false;}
        bool normal=msg[0]=='P';string label=msg.substr(1);while(!label.empty()&&label.back()==' ')label.pop_back();
        bool password=normal&&directHelper(fd,master)&&!config.account().empty()&&label==config.login()+"'s password:"&&config.auth=="yes";
        candidate.clear();Secret temporary;
        bool stored=false;
        if(password&&!attempted){attempted=true;stored=vault(VaultOp::Read,config.account(),temporary)==Result::Ok&&temporary.len;}
        auto& response=password&&!stored?candidate:temporary;
        if(!stored){
            cout<<reset<<"\033[2J"<<at(1,2)<<mint<<"Orbit · "<<fit(host.name,W-12,false)<<reset;
            istringstream lines(label);string line;int row=3;
            while(getline(lines,line)&&row<H-1){while(!line.empty()&&row<H-1){auto part=fit(line,W-3,false);if(part.empty())break;cout<<at(row++,2)<<part;line.erase(0,part.size());}}
            if(!inputSecret(password?"登录密码":normal?"认证响应":"确认 (yes/no)",response)){close(fd);dead=true;return true;}
        }
        if(!sendAll(fd,response.data,response.len)||!sendAll(fd,"\n",1))candidate.clear();
        close(fd);return true;
    }
    void offer(){
        stop();if(!candidate.len)return;
        cout<<at(H)<<reset<<"\033[K"<<gold<<fit(config.account(),W-35,false)<<" 登录成功 · 记住密码？ [y/N]"<<flush;
        int c=key();if(c=='y'||c=='Y'){
            auto result=vault(VaultOp::Write,config.account(),candidate);candidate.clear();
            if(result!=Result::Ok){cout<<at(H)<<reset<<"\033[K"<<red<<"密码库不可用，未保存 · 按任意键继续"<<flush;key();}
        }else candidate.clear();
    }
};
