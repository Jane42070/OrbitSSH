#pragma once
#include "ui.hpp"
#include <sys/socket.h>
#include <filesystem>
#include <memory>
namespace fs=std::filesystem;
struct Entry{string name;uint64_t size=0;unsigned mode=0;time_t modified=0;bool dir()const{return S_ISDIR(mode);}bool regular()const{return S_ISREG(mode);}};
bool simpleName(const string& n){return !n.empty()&&n!="."&&n!=".."&&n.find('/')==string::npos&&n.find('\0')==string::npos;}
string joinPath(const string& base,const string& n){if(!simpleName(n))throw runtime_error("无效的文件名");return base+(base=="/"?"":"/")+n;}
// SSH File Transfer Protocol v3. All names and data are length-prefixed.
string u32(uint32_t n){string s(4,0);for(int i=3;i>=0;--i){s[i]=char(n);n>>=8;}return s;}
string u64(uint64_t n){return u32(n>>32)+u32(n);}
string field(const string& s){return u32(s.size())+s;}
struct Packet{
    string bytes;size_t pos=0;bool eof=false;
    uint32_t num(){if(bytes.size()-pos<4)throw runtime_error("SFTP 响应不完整");uint32_t v=0;for(int i=0;i<4;++i)v=v*256+(unsigned char)bytes[pos++];return v;}
    string text(){auto n=num();if(n>bytes.size()-pos)throw runtime_error("SFTP 长度异常");auto v=bytes.substr(pos,n);pos+=n;return v;}
    Entry entry(){Entry e;e.name=text();text();auto flags=num();
        if(flags&1){e.size=uint64_t(num())<<32;e.size+=num();}
        if(flags&2){num();num();}if(flags&4)e.mode=num();if(flags&8){num();e.modified=num();}
        if(flags&0x80000000u){for(auto i=num();i;--i){text();text();}}
        return e;
    }
};
class Sftp{
    int fd=-1;pid_t pid=-1;uint32_t id=0;
    void io(string& data,bool send){
        for(size_t off=0;off<data.size();){
            if(pumpTabs)pumpTabs();
            pollfd p{fd,short(send?POLLOUT:POLLIN),0};
            if(stopping||poll(&p,1,10000)<=0)throw runtime_error("SFTP 超时");
            ssize_t n=send?write(fd,data.data()+off,data.size()-off):read(fd,data.data()+off,data.size()-off);
            if(n<=0)throw runtime_error("SFTP 通道已关闭，请检查服务器是否支持 SFTP 或并发会话");
            off+=n;
        }
    }
    Packet exchange(int op,string data){
        string request=field(string(1,char(op))+data);io(request,true);
        Packet p{string(4,0)};io(p.bytes,false);auto n=p.num();
        if(n<5||n>4194304)throw runtime_error("SFTP 响应异常");
        p.pos=0;p.bytes.resize(n);io(p.bytes,false);return p;
    }
public:
    Sftp(const Host& h,const string& sock){
        int pair[2];if(socketpair(AF_UNIX,SOCK_STREAM,0,pair))throw runtime_error(strerror(errno));
        pid=fork();if(!pid){setsid();close(pair[0]);dup2(pair[1],0);dup2(pair[1],1);close(pair[1]);
            int dev=open("/dev/null",O_WRONLY);if(dev>=0){dup2(dev,2);close(dev);}sshExec(h,sock,Channel::Files);}
        close(pair[1]);fd=pair[0];if(pid<0){close(fd);throw runtime_error("无法启动 SFTP");}
        fcntl(fd,F_SETFD,FD_CLOEXEC);fcntl(fd,F_SETFL,O_NONBLOCK);
    }
    ~Sftp(){close(fd);reap(pid);}
    void init(){auto p=exchange(1,u32(3));p.pos=1;if(p.bytes[0]!=2||p.num()!=3)throw runtime_error("需要 SFTP v3");}
    Packet call(int op,const string& data,int response=101,bool allowEOF=false){
        auto p=exchange(op,u32(++id)+data);int type=(unsigned char)p.bytes[0];p.pos=1;
        if(p.num()!=id)throw runtime_error("SFTP 序号异常，请重新进入文件界面");
        if(type==101){auto code=p.num();if(code==1&&allowEOF){p.eof=true;return p;}
            if(code)throw runtime_error("SFTP: "+p.text());}
        if(type!=response)throw runtime_error("SFTP 响应类型异常");
        return p;
    }
    string home(){auto p=call(16,field("."),104);if(p.num()!=1)throw runtime_error("无法定位远程目录");string s=p.text();if(s.empty()||s[0]!='/'||s.find('\0')!=string::npos)throw runtime_error("远程路径异常");return s;}
    void finish(const string& handle){call(4,field(handle));}
    vector<Entry> list(const string& path){
        auto handle=call(11,field(path),102).text();vector<Entry> out;
        try{for(;;){auto p=call(12,field(handle),104,true);if(p.eof)break;
            auto n=p.num();if(!n||out.size()+n>100000)throw runtime_error("目录过大或读取异常");
            while(n--){auto e=p.entry();if(simpleName(e.name))out.push_back(e);}
        }}catch(...){try{finish(handle);}catch(...){}throw;}
        finish(handle);return out;
    }
};
vector<Entry> listPath(Sftp& s,bool remote,const string& path){
    if(remote)return s.list(path);
    vector<Entry> out;
    for(auto& item:fs::directory_iterator(path)){
        struct stat st{};if(!lstat(item.path().c_str(),&st))out.push_back({item.path().filename().string(),uint64_t(st.st_size),unsigned(st.st_mode),st.st_mtime});
    }return out;
}
void makeFolder(Sftp& s,bool remote,const string& path){
    if(remote)s.call(14,field(path)+u32(4)+u32(0755));
    else if(mkdir(path.c_str(),0755))throw runtime_error(strerror(errno));
}
struct Transfer{
    Sftp& s;bool down;bool& disconnect;size_t count=0;Clock::time_point last{};
    Sftp* peer=nullptr;
    void relay(const Entry& e,const string& src,const string& dst){
        string input=s.call(3,field(src)+u32(1)+u32(0),102).text(),output;
        bool created=false,reading=true;
        try{
            output=peer->call(3,field(dst)+u32(42)+u32(4)+u32(0600),102).text();
            created=true;
            for(uint64_t off=0;off<e.size;){
                uint32_t n=min<uint64_t>(32768,e.size-off);
                auto block=s.call(5,field(input)+u64(off)+u32(n),103).text();
                if(block.empty()||block.size()>n)throw runtime_error("源文件长度异常");
                peer->call(6,field(output)+u64(off)+field(block));
                off+=block.size();progress(e,off);
            }
            auto end=s.call(5,field(input)+u64(e.size)+u32(1),103,true);
            if(!end.eof)throw runtime_error("源文件大小发生变化，请刷新后重试");
            s.finish(input);reading=false;peer->finish(output);
        }catch(...){
            if(reading){try{s.finish(input);}catch(...){}}
            if(created){
                try{peer->finish(output);}catch(...){}
                try{peer->call(13,field(dst));}catch(...){}
            }
            throw;
        }
    }
    void progress(const Entry& e,uint64_t offset){
        if(Clock::now()-last<chrono::milliseconds(80))return;
        last=Clock::now();cout<<at(H)<<reset<<"\033[K"<<mint<<(peer?"远程互传 ":down?"下载 ":"上传 ")<<fit(e.name,max(1,W-35),false)<<"  "<<int(100.0*offset/max<uint64_t>(1,e.size))<<"%  Esc 取消"<<flush;
        pollfd p{0,POLLIN,0};if(poll(&p,1,0)>0){int c=key(true);if(c==24)disconnect=true;if(c==27||c==3||disconnect)throw runtime_error("已取消");}
    }
    void copy(const Entry& e,const string& from,const string& to,int depth=0){
        if(depth>48||++count>100000)throw runtime_error("目录深度或数量超限");
        string src=joinPath(from,e.name),dst=joinPath(to,e.name);progress(e,0);
        if(e.dir()){
            auto children=listPath(s,down,src);
            if(peer&&depth==0&&(to==src||to.find(src+"/")==0))throw runtime_error("请勿复制到源目录内部的同路径");
            makeFolder(peer?*peer:s,peer||!down,dst);
            for(auto& sub:children)copy(sub,src,dst,depth+1);
            return;
        }
        if(!e.regular())throw runtime_error("不复制符号链接或特殊文件: "+e.name);
        if(peer){relay(e,src,dst);return;}
        string local=down?dst:src,remote=down?src:dst;
        int fd=open(local.c_str(),O_NOFOLLOW|O_NONBLOCK|(down?(O_WRONLY|O_CREAT|O_EXCL):O_RDONLY),0600);
        if(fd<0)throw runtime_error(strerror(errno));
        string handle;bool opened=false;
        try{
            struct stat st{};if(fstat(fd,&st)||!S_ISREG(st.st_mode))throw runtime_error("不是普通文件");
            handle=s.call(3,field(remote)+(down?u32(1)+u32(0):u32(42)+u32(4)+u32(0600)),102).text();opened=true;
            for(uint64_t offset=0;offset<e.size;){
                size_t n=min<uint64_t>(32768,e.size-offset);string block;
                if(down){block=s.call(5,field(handle)+u64(offset)+u32(n),103).text();
                    if(block.empty()||block.size()>n)throw runtime_error("文件长度异常");
                    for(size_t i=0;i<block.size();){auto r=write(fd,block.data()+i,block.size()-i);if(r<=0)throw runtime_error(strerror(errno));i+=r;}
                }else{block.resize(n);auto r=read(fd,block.data(),n);if(r<=0)throw runtime_error("读取本地文件失败");block.resize(r);
                    s.call(6,field(handle)+u64(offset)+field(block));}
                offset+=block.size();progress(e,offset);
            }
            s.finish(handle);int rc=close(fd);fd=-1;if(rc)throw runtime_error("关闭本地文件失败");
        }catch(...){if(fd>=0)close(fd);
            if(opened){try{s.finish(handle);}catch(...){} }
            if(down)unlink(local.c_str());else if(opened){try{s.call(13,field(remote));}catch(...){} }
            throw;
        }
    }
};
