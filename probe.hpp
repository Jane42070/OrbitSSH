#pragma once
#include "ui.hpp"
#include <cmath>
// Each complete record contains percentages or KiB, never terminal output.
const char probe[]=R"ORBIT(
export LC_ALL=C
system=$(uname -s)
case "$system" in
Linux)
  prev=0; idle=0
  while :; do
    set -- $(awk -v p="$prev" -v i="$idle" 'NR==1{t=0;for(j=2;j<=9;j++)t+=$j;d=$5+$6;printf "%.0f %.0f %.1f\n",t,d,(p&&t>p)?100*(1-(d-i)/(t-p)):-1;exit}' /proc/stat)
    prev=$1; idle=$2; cpu=$3
    mem=$(awk '/^MemTotal:/{t=$2}/^MemAvailable:/{a=$2}/^MemFree:/{f=$2}/^Buffers:|^Cached:/{c+=$2}END{printf "%.0f %.0f",t-(a?a:f+c),t}' /proc/meminfo)
    disk=$(df -Pk / | awk 'END{print $3,$2,$5+0}')
    read load rest < /proc/loadavg
    echo ORBIT Linux "$cpu" $mem $disk "$load"
    sleep 2 || exit
  done;;
Darwin)
  total=$(($(sysctl -n hw.memsize)/1024))
  while :; do
    cpu=$(top -l 2 -s 1 -n 0 | awk '/CPU usage:/{u=100-$7}END{if(u!="")print u;else print -1}')
    used=$(vm_stat | awk 'NR==1{p=$8}/Pages active:|Pages wired down:|Pages occupied by compressor:/{n+=$NF}END{printf "%.0f",n*p/1024}')
    disk=$(df -Pk / | awk 'END{print $3,$2,$5+0}')
    load=$(sysctl -n vm.loadavg | awk '{print $2}')
    echo ORBIT Darwin "$cpu" "$used" "$total" $disk "$load"
    sleep 1 || exit
  done;;
esac
)ORBIT";
string decimal(double d){ostringstream s;s<<fixed<<setprecision(1)<<d;return s.str();}
string sizePair(double u,double t){double unit=t>=1073741824?1073741824:1048576;return decimal(u/unit)+"/"+decimal(t/unit)+(unit>1048576?" TiB":" GiB");}
struct Stats{
    string os;double cpu=-1,used=0,total=1,disk=0,capacity=1,percent=0,load=0;
    vector<int> trend[3];Clock::time_point updated{};
    bool ingest(string line){
        istringstream in(line);string tag,sys;double c,u,t,d,k,p,l;
        if(!(in>>tag>>sys>>c>>u>>t>>d>>k>>p>>l)||tag!="ORBIT"||(sys!="Linux"&&sys!="Darwin"))return false;
        if(!(c>=-1&&c<=100&&u>=0&&u<=t&&t>0&&t<1e18&&d>=0&&d<=k&&k>0&&k<1e18&&p>=0&&p<=100&&l>=0&&l<1e8))return false;
        os=sys;cpu=c;used=u;total=t;disk=d;capacity=k;percent=p;load=l;updated=Clock::now();
        int i=0;for(double val:{c,u/t*100,p}){auto& v=trend[i++];if(val>=0)v.push_back(int(val));if(v.size()>120)v.erase(v.begin());}
        return true;
    }
    void drawFull(int row,int height,const string& name,const string& status)const{
        bool stale=!os.empty()&&Clock::now()-updated>chrono::seconds(9);
        string info=os.empty()?status:stale?"STALE · 数据过期":os+"  LOAD "+decimal(load);
        int titleWidth=min(28,W-40);
        cout<<mint<<"◉ "<<fit(name,titleWidth)<<dim<<" │ "<<(stale?red:blue)
            <<fit(info,W-titleWidth-25)<<dim<<shortcuts.label("compact")<<" 简洁";
        for(int r=1;r<height;++r)cout<<at(row+r)<<reset<<"\033[K";
        const string labels[]={"CPU","RAM","ROOT /"},shades[]={mint,blue,gold};
        const string blocks[]={"▁","▂","▃","▄","▅","▆","▇","█"};
        const double values[]={cpu,used/total*100,percent};
        int w=W/3-3;
        for(int i=0;i<3;++i){
            int x=i*(W/3)+2;
            double n=os.empty()?-1:values[i];
            string color=n>=90?red:shades[i];
            cout<<at(row+1,x)<<color<<boldStyle<<fit(labels[i],w-6)<<(n<0?"—":decimal(n)+"%")<<reset;
            int bars=int(max(0.0,n)*w/100);
            cout<<at(row+2,x)<<color<<rep("━",bars)<<dim<<rep("┄",w-bars);
            if(height==5){
                cout<<at(row+3,x)<<color;
                auto& v=trend[i];
                for(int j=max(0,int(v.size())-w);j<int(v.size());++j)cout<<blocks[min(7,v[j]*8/100)];
            }
            string detail=i==0?"load 1m "+decimal(load):i==1?sizePair(used,total):sizePair(disk,capacity);
            cout<<at(row+height-1,x)<<dim<<fit(os.empty()?"—":detail,w);
        }
    }
    void draw(int rows,int height,const string& name,const string& status)const{
        time_t now=time(nullptr);tm local{};char clockText[9]="--:--:--";
        if(localtime_r(&now,&local))strftime(clockText,sizeof clockText,"%H:%M:%S",&local);
        const int row=rows+1,clockCol=W-7;
        cout<<at(row)<<reset<<"\033[K ";
        if(height>1)drawFull(row,height,name,status);
        else if(os.empty())cout<<dim<<fit(status,clockCol-3,false);
        else{
            bool stale=Clock::now()-updated>chrono::seconds(9);
            bool compact=W<64;
            auto pct=[&](double n){return n<0?string("--"):(compact?to_string(int(n+0.5)):decimal(n))+"%";};
            double ram=used/total*100;
            string c="CPU "+pct(cpu),m="RAM "+pct(ram),d="ROOT "+pct(percent);
            string l=stale?"STALE":"LOAD "+decimal(load);
            string gap=compact?" ":"  ";
            int space=clockCol-3-int(c.size()+m.size()+d.size()+3*gap.size());
            if(int(l.size())>space)l="L "+decimal(load);
            if(int(l.size())>space)l="L >1k";
            string mem=" "+sizePair(used,total),diskSize=" "+sizePair(disk,capacity);
            if(int(l.size()+mem.size()+diskSize.size())<=space){m+=mem;d+=diskSize;}
            cout<<(cpu>=90?red:mint)<<c<<gap<<(ram>=90?red:blue)<<m<<gap
                <<(percent>=90?red:gold)<<d<<gap<<(stale?red:dim)<<l;
        }
        cout<<at(row,clockCol)<<reset<<boldStyle<<clockText<<reset;
    }
};
