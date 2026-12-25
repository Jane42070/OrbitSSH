#pragma once
#include <algorithm>
#include <chrono>
#include <climits>
#include <clocale>
#include <csignal>
#include <cstring>
#include <cwchar>
#include <ctime>
#include <fcntl.h>
#include <fstream>
#include <iomanip>
#include <iostream>
#include <poll.h>
#include <sstream>
#include <stdexcept>
#include <string>
#include <sys/ioctl.h>
#include <sys/stat.h>
#include <sys/wait.h>
#include <termios.h>
#include <unistd.h>
#include <vector>
using namespace std;
using Clock=chrono::steady_clock;
static volatile sig_atomic_t stopping=0;
static void (*pumpTabs)()=nullptr;
static termios editorTTY{};
static int W=80,H=24;
static const string mint="\033[38;5;80m", blue="\033[38;5;111m", gold="\033[38;5;221m", dim="\033[38;5;245m", red="\033[38;5;210m", reset="\033[0m", boldStyle="\033[1m";
string at(int row,int col=1){return "\033["+to_string(row)+";"+to_string(col)+"H";}
string rep(string s,int n){string r;while(n-->0)r+=s;return r;}
string fit(const string& s,int width,bool pad=true){
    string out; mbstate_t state{};
    for(size_t i=0;i<s.size();){
        wchar_t c; size_t n=mbrtowc(&c,s.data()+i,s.size()-i,&state);
        if(n==size_t(-1)||n==size_t(-2)||!n){state={};++i;continue;}
        int w=wcwidth(c); if(w>width)break;
        if(w>=0 && c>=32 && !(c>=127&&c<=159)){out.append(s,i,n);width-=w;}
        i+=n;
    }
    if(pad && width>0)out.append(width,' ');
    return out;
}
bool resizeUI(){winsize s{};if(ioctl(1,TIOCGWINSZ,&s)||!s.ws_col||!s.ws_row)return false;
    int w=min(1000,int(s.ws_col)),h=min(500,int(s.ws_row));bool changed=W!=w||H!=h; W=w;H=h;return changed;}
#include <optional>
#include "mouse.hpp"
struct Terminal{
    termios saved{};
    Terminal(){if(tcgetattr(0,&saved)||!isatty(1))throw runtime_error("请使用交互终端运行");
        termios raw=saved;cfmakeraw(&raw);if(tcsetattr(0,TCSAFLUSH,&raw))throw runtime_error("无法设置终端");
        cout<<"\033[?1049h\033[?25l\033[?7l"<<mouseOn<<flush;resizeUI();}
    ~Terminal(){cout<<mouseOff<<flush;tcsetattr(0,TCSAFLUSH,&saved);cout<<"\033[0m\033[?7h\033[?25h\033[?1049l"<<flush;}
};
int key(bool timed=false,bool mouse=false){
    char c;
    while(!stopping){if(pumpTabs)pumpTabs();pollfd p{0,POLLIN,0};int n=poll(&p,1,100);if(resizeUI())return 1000;
        if(n<1){if(timed)return 0;continue;}
        if(read(0,&c,1)!=1){stopping=1;break;}
        if(c==27 && poll(&p,1,45)>0 && read(0,&c,1)==1 && (c=='['||c=='O')){
            string seq="\033";seq+=c;
            do {if(!getNextByte(c)||seq.size()>32)return 1000;seq+=c;}while(c<'@'||c>'~');
            if(seq.compare(0,3,"\033[<")==0){
                int event=pointerEvent.parse(seq);
                if(mouse&&event)return event;
                if(timed)return 0;
                continue;
            }
            pointerEvent.last.clear();
            if(seq=="\033[5~")return 1003;
            if(seq=="\033[6~")return 1004;
            if(seq=="\033[H"||seq=="\033OH"||seq=="\033[1~")return 1005;
            if(seq=="\033[F"||seq=="\033OF"||seq=="\033[4~")return 1006;
            return c=='A'?1001:c=='B'?1002:1000;
        }
        pointerEvent.last.clear();return (unsigned char)c;
    }return 3;
}
bool prompt(string label,string& value){
    string s=value;
    for(;;){cout<<at(H)<<reset<<"\033[K"<<mint<<label<<" › "<<reset<<fit(s,max(0,W-20),false)<<"\033[?25h"<<flush;
        int c=key();cout<<"\033[?25l";
        if(c==27||c==3)return false;
        if(c==13||c==10){value=fit(s,512,false);return true;}
        if(c==21)s.clear();
        else if((c==8||c==127)&&!s.empty()){
            size_t i=s.size()-1;while(i&&((s[i]&192)==128))--i;s.erase(i);
        }else if(c>=32&&c<256&&c!=127&&s.size()<512)s+=char(c);
    }
}
struct Host{string name,target,port,group;bool star=false;long long last=0;string identity{},jump{},alive{},address{};};
bool valid(const Host& h){
    const string& t=h.target;auto a=t.find('@');
    if(t.empty()||t.front()=='-'||a==0||t.size()>255||t.find_first_not_of("abcdefghijklmnopqrstuvwxyzABCDEFGHIJKLMNOPQRSTUVWXYZ0123456789_-.@:%")!=string::npos)return false;
    if(a!=string::npos&&(a!=t.rfind('@')||a+1==t.size()||t[a+1]=='-'))return false;
    if(!h.address.empty()&&(h.address.front()=='-'||h.address.size()>255||
       h.address.find_first_not_of("abcdefghijklmnopqrstuvwxyzABCDEFGHIJKLMNOPQRSTUVWXYZ0123456789_-.:")!=string::npos))return false;
    if(!h.alive.empty()&&(h.alive.size()>5||h.alive.find_first_not_of("0123456789")!=string::npos))return false;
    if(!h.jump.empty()&&(h.jump.front()=='-'||h.jump.find_first_not_of("abcdefghijklmnopqrstuvwxyzABCDEFGHIJKLMNOPQRSTUVWXYZ0123456789_-.@:,[]")!=string::npos))return false;
    if(!h.identity.empty()&&h.identity.front()!='/')return false;
    return h.port.empty()||(h.port.size()<=5&&h.port.find_first_not_of("0123456789")==string::npos&&stoi(h.port)>0&&stoi(h.port)<=65535);
}
bool exists(const vector<Host>& v,const Host& h){return any_of(v.begin(),v.end(),[&](auto& x){return x.target==h.target&&x.port==h.port&&x.address==h.address;});}
vector<Host> discover(const string& home){
    vector<Host> result;
    for(bool config:{true,false}){
        ifstream f(home+(config?"/.ssh/config":"/.ssh/known_hosts"));string line;
        while(getline(f,line)){
            line=line.substr(0,line.find('#'));if(config)replace(line.begin(),line.end(),'=',' ');
            istringstream in(line);string item;if(!(in>>item))continue;
            if(config){if(strcasecmp(item.c_str(),"Host"))continue;}
            else{if(item[0]=='@'||item[0]=='|')continue;replace(item.begin(),item.end(),',',' ');in.clear();in.str(item);}
            while(in>>item){Host h{item,item,"",config?"Config":"Known"};
                auto end=item.find("]:");if(item[0]=='['&&end!=string::npos){h.target=item.substr(1,end-1);h.port=item.substr(end+2);}
                if(valid(h)&&!exists(result,h))result.push_back(h);
            }
        }
    }return result;
}
vector<Host> load(const string& file){
    ifstream f(file);vector<Host> v;
    if(!f&&access(file.c_str(),F_OK)==0)throw runtime_error("无法读取主机库");
    string line;while(getline(f,line)){Host h;istringstream in(line);
        if(!(in>>quoted(h.name)>>quoted(h.target)>>quoted(h.port)>>quoted(h.group)>>h.star>>h.last)||!valid(h))throw runtime_error("主机库格式错误，已停止写入");
        in>>ws;
        if(!in.eof()&&(!(in>>quoted(h.identity)>>quoted(h.jump)>>quoted(h.alive))||!valid(h)))throw runtime_error("主机扩展配置无效");
        in>>ws;
        if(!in.eof()&&(!(in>>quoted(h.address))||!valid(h)))throw runtime_error("主机地址覆盖无效");
        v.push_back(h);
    }return v;
}
void save(const string& file,const vector<Host>& v){
    string tmp=file+".tmp."+to_string(getpid());ofstream f(tmp);
    for(auto& h:v)f<<quoted(h.name)<<' '<<quoted(h.target)<<' '<<quoted(h.port)<<' '<<quoted(h.group)<<' '<<h.star<<' '<<h.last<<' '<<quoted(h.identity)<<' '<<quoted(h.jump)<<' '<<quoted(h.alive)<<' '<<quoted(h.address)<<'\n';
    f.close();if(!f||rename(tmp.c_str(),file.c_str())){unlink(tmp.c_str());throw runtime_error("无法保存主机库");}
}
string dateOf(time_t t){char buf[32];tm time{};if(!t||!localtime_r(&t,&time))return "—";strftime(buf,sizeof buf,"%m/%d %H:%M",&time);return buf;}
string lower(string s){for(char& c:s)if(c>='A'&&c<='Z')c+=32;return s;}
#include "vault.hpp"
#include "host_editor.hpp"
#include "shortcuts.hpp"
#include "help.hpp"
int selectHost(vector<Host>& hosts,const string& home,const string& file,string message){
    bool userOnly=true;
    auto display=[&](const string& text){return userOnly?maskIPs(text):text;};
    map<pair<bool,int>,Effective> accounts;
    int pos=0,start=0,focus=-1,priorPos=0,priorStart=0;
    bool stars=false,importing=false,searching=false;
    string search,priorSearch;vector<Host> found;
    optional<pair<int,Host>> removed;
    for(;;){auto& list=importing?found:hosts;vector<int> view;
        istringstream query(lower(search));vector<string> terms;
        for(string word;query>>word;)terms.push_back(word);
        for(size_t i=0;i<list.size();++i){
            auto& h=list[i];if(stars&&!h.star)continue;
            if(!terms.empty()){
                string text=lower(h.name+" "+h.target+" "+h.group+" "+h.address+" "+h.port);
                if(!all_of(terms.begin(),terms.end(),[&](const string& word){return text.find(word)!=string::npos;}))continue;
            }
            view.push_back(i);
        }
        stable_sort(view.begin(),view.end(),[&](int a,int b){auto& x=list[a];auto& y=list[b];return x.star!=y.star?x.star:x.last>y.last;});
        if(focus>=0){
            auto it=find(view.begin(),view.end(),focus);
            if(it!=view.end())pos=int(it-view.begin());
            else if(!search.empty()){search.clear();continue;}
            focus=-1;
        }
        int rows=max(1,H-10);
        pos=clamp(pos,0,max(0,int(view.size())-1));
        start=clamp(start,max(0,pos-rows+1),min(pos,max(0,int(view.size())-rows)));

        int name=W/4,group=W>=84?14:0,recent=W>=72?13:0,target=W-name-group-recent-7;
        cout<<reset<<"\033[2J"<<at(1,3)<<boldStyle<<mint<<"◉ ORBIT"<<blue<<" / SSH"<<reset<<dim<<"    "<<(importing?"导入预览":stars?"我的收藏":"主机库")<<"  "<<view.size()<<"/"<<list.size()<<"  "<<gold<<fit(display(search), W-40,false);
        cout<<at(2)<<mint<<"╭"<<rep("─",W-2)<<"╮"<<at(3,4)<<dim<<fit("  名称",name+2)<<fit(userOnly?"用户名":"实际账号 : 端口",target)<<fit("分组",group)<<fit("最近连接",recent);
        string selected;
        for(int i=0;i<rows;i++){
            cout<<at(4+i)<<dim<<"│"<<at(4+i,W)<<"│";if(i+start>=int(view.size()))continue;
            auto& h=list[view[i+start]];bool chosen=i+start==pos;
            auto id=make_pair(importing,view[i+start]);
            auto entry=accounts.find(id);
            if(entry==accounts.end()&&!searching)entry=accounts.emplace(id,resolveHost(h)).first;
            const Effective pending{};
            const auto& e=entry==accounts.end()?pending:entry->second;
            string account=e.user.empty()?"—":e.user;
            if(!userOnly){
                string address=e.address.find(':')==string::npos?e.address:"["+e.address+"]";
                account=e.account().empty()?h.target:e.user+"@"+address+":"+e.port;
            }
            if(entry==accounts.end())account="…";
            if(chosen){
                if(entry==accounts.end())selected="";
                else if(userOnly)selected=e.user.empty()?"OpenSSH 解析失败":"用户名："+account;
                else selected=h.target+" → "+(e.account().empty()?"OpenSSH 解析失败":account);
            }
            cout<<at(4+i,2)<<reset<<(chosen?"\033[48;5;24m":"")<<(chosen?mint+"▎ ":"  ")<<(h.star?gold+"★ ":"  ")<<"\033[97m"<<fit(display(h.name),name)<<mint<<fit(account,target)<<blue<<fit(display(h.group),group)<<(chosen?mint:dim)<<fit(dateOf(h.last),recent)<<" "<<reset;
        }
        if(view.empty())cout<<at(4,4)<<gold<<fit(!terms.empty()?"无匹配 · 换个关键词或按 Esc 返回":importing?"未发现可导入项目":"没有匹配项 · a 新增 / i 导入",W-6,false);
        string primary=importing?"Enter 导入选中   A 全部导入   Esc 返回":"Enter 连接  a 新增  e 编辑  r 改名  d 删除  i 导入";
        string nav="↑↓/jk 移动   / 搜索   Esc 清除   q 返回";
        string extras=importing?"只读来源 · SSH config + known_hosts":"v 详情  p 密码  s 收藏  f 筛选  R 刷新";
        string footer=userOnly?"? 帮助   m 显示地址和端口":"? 帮助   m 只显示用户名";
        if(!importing)footer+="  "+shortcuts.label("local")+" 本地";
        cout<<at(H-6)<<mint<<"╰"<<rep("─",W-2)<<"╯"<<at(H-5,3)<<blue<<fit(display(message.empty()?selected:message),W-4,false)
            <<at(H-4,3)<<mint<<primary<<at(H-3,3)<<dim<<nav<<at(H-2,3)<<extras<<reset
            <<at(H,3)<<mint<<footer<<at(H,max(1,W-int(version.size())))<<dim<<version<<reset;
        if(searching){
            cout<<at(H-3)<<reset<<"\033[K"<<at(H-2)<<"\033[K"<<at(H)<<"\033[K";
            cout<<at(H-5)<<reset<<"\033[K"<<mint<<" / "<<reset<<fit(search,W-5,false)<<"▏"
                <<at(H-4)<<"\033[K"<<blue<<fit(" 空格分词  ↑↓ 选择  Enter 应用  Esc 取消",W,false);
        }else if(!view.empty())cout<<at(H-1,3)<<dim<<fit(to_string(pos+1)+"/"+to_string(view.size())+"  g/G 首尾  PgUp/PgDn 翻页"+(removed&&!importing?"  u 撤销删除":""),W-4,false)<<reset;
        if(W<50||H<13)cout<<"\033[2J"<<at(1)<<"Resize to 50 x 13 · q quit";
        cout<<flush;int c=key(false,true);if(c==1000)continue;message.clear();
        if(searching){
            if(stopping)return -1;
            if(c==27||c==3){search=priorSearch;pos=priorPos;start=priorStart;searching=false;continue;}
            if(c==13||c==10){searching=false;continue;}
            if(c==Click){
                int hit=start+pointerEvent.y-4;
                if(hit>=start&&hit<start+rows&&hit<int(view.size())){pos=hit;searching=false;}
                continue;
            }
            if(c<1000){
                if(c==21)search.clear();
                else if((c==8||c==127)&&!search.empty()){
                    size_t i=search.size()-1;while(i&&(search[i]&192)==128)--i;search.erase(i);
                }else if(c>=32&&c<256&&c!=127&&search.size()<512)search+=char(c);
                pos=start=0;continue;
            }
        }
        if(c==1003||c==1004){pos+=c==1003?-rows:rows;continue;}
        if(c==1005||c==1006||c=='g'||c=='G'){pos=(c==1005||c=='g')?0:int(view.size())-1;continue;}
        if(c==WheelUp||c==WheelDown){pos+=c==WheelUp?-1:1;continue;}
        if(c==Click&&W>=50&&H>=13){
            int y=pointerEvent.y,hit=start+y-4;
            if(y>=4&&y<4+rows&&hit<int(view.size())){
                pos=hit;
                if(!pointerEvent.twice(string(importing?"import:":"host:")+to_string(view[pos])))continue;
                c=13;
            }else if(y==H-4)c=barKey(3,primary,importing?"\rA\033":"\raerdi");
            else if(y==H-3)c=barKey(3,nav," /\033q");
            else if(y==H-2&&!importing)c=barKey(3,extras,"vpsfR");
            else if(y==H)c=barKey(3,footer,importing?"?m":"?mN");
            else continue;
        }
        if(c==3||stopping)return -1;
        if(c=='q'||c==27){if(c==27&&(!search.empty()||stars)){search.clear();stars=false;}else if(importing){importing=false;search.clear();pos=0;}else return -1;continue;}
        if(W<50||H<13)continue;
        if(c==1001||c=='k'){--pos;continue;}if(c==1002||c=='j'){++pos;continue;}
        if(c=='/'){priorSearch=search;priorPos=pos;priorStart=start;searching=true;continue;}
        int idx=view.empty()?-1:view[pos];
        if(c=='?'){showHelp();continue;}
        if(c=='m'){userOnly=!userOnly;continue;}
        if(c=='R'){accounts.clear();continue;}
        if(importing){if(c==13||c=='A'){int n=0;for(int j:view)if((c=='A'||idx==j)&&!exists(hosts,list[j])){hosts.push_back(list[j]);++n;}
            save(file,hosts);message="已导入 "+to_string(n)+" 台，重复项已跳过";importing=false;pos=0;search.clear();}continue;}
        if(c=='i'){accounts.clear();found=discover(home);importing=true;stars=false;search.clear();pos=0;continue;}
        if(c=='f'){stars=!stars;pos=0;continue;}
        if(c=='u'&&removed){
            focus=removed->first;hosts.insert(hosts.begin()+focus,removed->second);
            removed.reset();accounts.clear();stars=false;search.clear();
            save(file,hosts);message="已恢复主机记录";continue;
        }
        if(c=='N'||c==shortcuts.keys.at("local"))return OpenLocal;
        if(c=='v'&&idx>=0){c=details(hosts[idx]);if(c!='e'&&c!='p')continue;}
        if(c=='p'&&idx>=0){message=managePassword(hosts[idx]);continue;}
        if(c=='r'&&idx>=0){
            string name=hosts[idx].name;
            if(!prompt("显示名称",name))continue;
            hosts[idx].name=name.empty()?hosts[idx].target:name;focus=idx;message="名称已更新";
        }else if(c=='a'||(c=='e'&&idx>=0)){
            Host h=c=='a'?Host{}:hosts[idx];
            if(!editHost(h))continue;
            if(c=='e'){
                accounts.erase({false,idx});
                if(h.target!=hosts[idx].target||h.port!=hosts[idx].port||h.address!=hosts[idx].address){
                    h.last=0;message="连接目标已更改，密码按实际账号匹配";
                }
            }
            if(c=='a'){hosts.push_back(h);search.clear();stars=false;focus=int(hosts.size())-1;}else{hosts[idx]=h;focus=idx;}
            if(message.empty())message="主机配置已保存";
        }else if(idx<0)continue;
        else if(c=='s'){hosts[idx].star=!hosts[idx].star;if(!stars)focus=idx;message=hosts[idx].star?"已收藏":"已取消收藏";}
        else if(c=='d'){string answer;if(!prompt("输入 yes 删除",answer)||answer!="yes")continue;removed=make_pair(idx,hosts[idx]);hosts.erase(hosts.begin()+idx);accounts.clear();message="已删除本地记录 · u 撤销";}
        else if(c==13||c==10)return idx;
        else continue;
        save(file,hosts);
    }
}
