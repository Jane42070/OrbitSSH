#pragma once
#include <array>
#include <sys/types.h>
#include <map>
#include <sys/socket.h>
#include <sys/un.h>
#ifdef __APPLE__
#include <Security/Security.h>
#include <mach-o/dyld.h>
#include <libproc.h>
#else
#include <limits.h>
#endif

// A password is never serialized with the host record or passed as an argument.
struct Secret {
    char data[1024]{};size_t len=0;
    Secret()=default;Secret(const Secret&)=delete;Secret& operator=(const Secret&)=delete;
    void clear(){volatile char* p=data;for(size_t i=0;i<sizeof data;i++)p[i]=0;len=0;}
    ~Secret(){clear();}
};
bool inputSecret(const string& label,Secret& out){
    out.clear();
    for(;;){cout<<at(H)<<reset<<"\033[K"<<mint<<fit(label,W-15,false)<<" › "<<reset<<"[隐藏输入]"<<flush;
        int c=key();if(c==3||c==27||c==24){out.clear();return false;}
        if(c==10||c==13)return true;
        if(c==21)out.clear();
        else if((c==8||c==127)&&out.len){do{--out.len;}while(out.len&&((out.data[out.len]&192)==128));}
        else if(c>=32&&c<256&&c!=127&&out.len<sizeof(out.data)-1)out.data[out.len++]=char(c);
    }
}
void addOptions(vector<string>& args,const Host& h){
    if(!h.address.empty())args.push_back("-oHostName="+h.address);
    if(!h.port.empty())args.insert(args.end(),{"-p",h.port});
    if(!h.identity.empty())args.insert(args.end(),{"-i",h.identity});
    if(!h.jump.empty())args.insert(args.end(),{"-J",h.jump});
    if(!h.alive.empty())args.push_back("-oServerAliveInterval="+h.alive);
}
struct Effective {
    string user,address,port,jump,alive,identity,auth,checking;
    string login()const{return user+"@"+address;}
    string account()const{return user.empty()||address.empty()||port.empty()?"":login()+":"+port;}
};
Effective resolveHost(const Host& h){
    Effective e;int f[2];if(pipe(f))return e;
    pid_t pid=fork();if(!pid){
        dup2(f[1],1);close(f[0]);close(f[1]);int nullfd=open("/dev/null",O_RDWR);dup2(nullfd,0);dup2(nullfd,2);close(nullfd);
        vector<string> args={"/usr/bin/ssh","-G"};
#ifdef ORBIT_TEST_VAULT
        args.insert(args.end(),{"-F",string(getenv("HOME"))+"/.ssh/config"});
#endif
        addOptions(args,h);args.insert(args.end(),{"--",h.target});
        vector<char*> argv;for(auto& a:args)argv.push_back(a.data());argv.push_back(nullptr);execv(argv[0],argv.data());_exit(127);
    }
    close(f[1]);if(pid<0){close(f[0]);return e;}
    string text;char buf[4096];bool complete=false;
    while(text.size()<1048576){pollfd p{f[0],POLLIN,0};if(poll(&p,1,3000)<=0)break;
        auto n=read(f[0],buf,sizeof buf);if(n<=0){complete=n==0;break;}text.append(buf,n);}
    close(f[0]);if(!complete)kill(pid,SIGKILL);int status=0;if(waitpid(pid,&status,0)!=pid||status!=0)return e;
    istringstream in(text);string line;while(getline(in,line)){
        auto split=line.find(' ');if(split==string::npos)continue;string k=line.substr(0,split),v=line.substr(split+1);
        if(k=="user")e.user=v;else if(k=="hostname")e.address=v;else if(k=="port")e.port=v;
        else if(k=="proxyjump")e.jump=v;else if(k=="serveraliveinterval")e.alive=v;
        else if(k=="identityfile"&&e.identity.empty())e.identity=v;
        else if(k=="passwordauthentication")e.auth=v;else if(k=="stricthostkeychecking")e.checking=v;
    }return e;
}
enum class VaultOp { Read,Write,Remove };
enum class Result { Ok,Missing,Error };
Result vault(VaultOp op,const string& account,Secret& value){
    if(account.empty())return Result::Error;
#ifdef ORBIT_TEST_VAULT
    static Secret sample;static string id;
    if(op==VaultOp::Write){sample.clear();memcpy(sample.data,value.data,value.len);sample.len=value.len;id=account;return Result::Ok;}
    if(id!=account||!sample.len)return Result::Missing;
    if(op==VaultOp::Remove)sample.clear();else{value.clear();memcpy(value.data,sample.data,sample.len);value.len=sample.len;}
    return Result::Ok;
#elif defined(__APPLE__)
    const char service[]="OrbitSSH.login";
#pragma clang diagnostic push
#pragma clang diagnostic ignored "-Wdeprecated-declarations"
    SecKeychainItemRef item=nullptr;UInt32 length=0;void* bytes=nullptr;
    OSStatus rc=SecKeychainFindGenericPassword(nullptr,sizeof(service)-1,service,account.size(),account.c_str(),op==VaultOp::Read?&length:nullptr,op==VaultOp::Read?&bytes:nullptr,&item);
    if(rc==errSecItemNotFound&&op==VaultOp::Write)rc=SecKeychainAddGenericPassword(nullptr,sizeof(service)-1,service,account.size(),account.c_str(),value.len,value.data,nullptr);
    else if(rc==errSecSuccess){
        if(op==VaultOp::Write)rc=SecKeychainItemModifyAttributesAndData(item,nullptr,value.len,value.data);
        else if(op==VaultOp::Remove)rc=SecKeychainItemDelete(item);
        else if(length&&length<sizeof value.data){value.clear();memcpy(value.data,bytes,length);value.len=length;}
        else rc=errSecParam;
    }
    if(bytes)SecKeychainItemFreeContent(nullptr,bytes);
    if(item)CFRelease(item);
#pragma clang diagnostic pop
    return rc==errSecSuccess?Result::Ok:rc==errSecItemNotFound?Result::Missing:Result::Error;
#else
    if(access("/usr/bin/secret-tool",X_OK))return Result::Error;
    int f[2];if(pipe(f))return Result::Error;bool store=op==VaultOp::Write;pid_t pid=fork();
    if(!pid){int nullfd=open("/dev/null",O_RDWR);dup2(store?f[0]:nullfd,0);dup2(store?nullfd:f[1],1);dup2(nullfd,2);close(nullfd);close(f[0]);close(f[1]);
        vector<string> args={"/usr/bin/secret-tool",store?"store":op==VaultOp::Read?"lookup":"clear"};
        if(store)args.push_back("--label=Orbit SSH "+account);
        args.insert(args.end(),{"application","OrbitSSH.login","account",account});vector<char*> argv;
        for(auto& a:args)argv.push_back(a.data());argv.push_back(nullptr);execv(argv[0],argv.data());_exit(127);}
    close(f[store?0:1]);int fd=f[store?1:0];if(pid<0){close(fd);return Result::Error;}
    bool ok=true;
    if(store)ok=write(fd,value.data,value.len)==ssize_t(value.len);
    else {value.clear();while(value.len<sizeof value.data){auto n=read(fd,value.data+value.len,sizeof(value.data)-value.len);if(n<=0)break;value.len+=n;}
        if(value.len&&value.data[value.len-1]=='\n')--value.len;
        if(value.len>=sizeof value.data)ok=false;}
    close(fd);int status=0;if(waitpid(pid,&status,0)!=pid||!ok)return Result::Error;
    if(status==0)return Result::Ok;
    return op==VaultOp::Read&&WIFEXITED(status)&&WEXITSTATUS(status)==1?Result::Missing:Result::Error;
#endif
}
string managePassword(const Host& h){
    auto account=resolveHost(h).account();if(account.empty())return "无法解析账号，未访问密码库";
    Secret value;auto state=vault(VaultOp::Read,account,value);value.clear();
    cout<<reset<<"\033[2J"<<at(2,3)<<mint<<"◈ 系统密码库"<<at(4,3)<<fit(account,W-5,false)<<at(6,3)<<gold
        <<(state==Result::Ok?"已保存 · ••••••••":state==Result::Missing?"未保存":"系统密码库不可用或拒绝访问")
        <<at(8,3)<<reset<<"a 新增 / e 替换   d 忘记   q 返回"<<at(10,3)<<dim<<"只修改本机保存的密码，不更改服务器密码。"<<flush;
    int c=key();if(c=='d'){string answer;if(prompt("输入 yes 忘记",answer)&&answer=="yes")return vault(VaultOp::Remove,account,value)==Result::Ok?"已忘记密码":"删除失败或未保存";}
    if(c=='a'||c=='e'){
        Secret again;if(!inputSecret("登录密码",value)||!value.len||!inputSecret("再次输入",again))return "已取消";
        if(value.len!=again.len||memcmp(value.data,again.data,value.len))return "两次输入不一致";
        return vault(VaultOp::Write,account,value)==Result::Ok?"已保存到系统密码库":"系统密码库写入失败";
    }return "";
}
int details(const Host& h){
    auto e=resolveHost(h);vector<pair<string,string>> data={{"显示名称",h.name},{"分组",h.group},{"连接目标",h.target},{"实际账号",e.account()},{"跳板机",e.jump},{"首选密钥",e.identity},{"保活秒数",e.alive},{"密码认证",e.auth},{"主机校验",e.checking},{"最近连接",dateOf(h.last)}};
    cout<<reset<<"\033[2J"<<at(1,3)<<boldStyle<<mint<<"◈ 连接配置 · OpenSSH"<<reset;int row=3;
    for(auto& x:data){if(row>=H)break;cout<<at(row++,3)<<dim<<fit(x.first,14)<<reset<<fit(x.second.empty()?"—":x.second,W-18,false);}
    string bar=" e 编辑配置   p 密码管理   q 返回";
    cout<<at(H)<<mint<<bar<<reset<<flush;
    int c=key(false,true);return c==Click&&pointerEvent.y==H?barKey(1,bar,"epq"):c;
}
