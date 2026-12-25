#include "session.hpp"
#include <sys/file.h>
int selfTest(){
    Stats data;Screen screen(10);VTermScreenCell cell{};
    const string sample="\033[2;2HOK";vterm_input_write(screen.vt,sample.data(),sample.size());
    if(!vterm_screen_get_cell(screen.screen,{1,1},&cell)||cell.chars[0]!='O')return 1;
    if(!valid({"","alice@db","2222",""})||valid({"","-oTest","",""})||valid({"","db","65536",""}))return 2;
    if(!data.ingest("ORBIT Linux 30.1 512 1024 10 100 10 0.5")||data.trend[1].back()!=50||data.ingest("ORBIT Linux 10 0 0 0 0 0 0"))return 3;
    if(!data.ingest("ORBIT Darwin 10 3 4 7 8 90 1.2"))return 4;
    if(maskIPs("user@192.168.1.45:22")!="user@192.***.***.45:22"||maskIPs("[2001:db8::1]:22")!="[2001::****]:22")return 5;
    auto colors=commandColors(U"$ ls -l | echo 'ok'");
    if(colors[2]!=80||colors[5]!=111||colors[8]!=210||colors[10]!=80||colors[15]!=221)return 6;
    const string output="row\r\n";
    for(int i=0;i<40;++i)vterm_input_write(screen.vt,output.data(),output.size());
    if(screen.history.lines.size()<30)return 7;
    screen.history.moveBy(5);vterm_input_write(screen.vt,output.data(),output.size());
    if(screen.history.offset!=6)return 8;
    vterm_input_write(screen.vt,"\033[?1049h",8);
    if(!screen.alternate||screen.history.offset)return 9;
    Shortcuts test;
    istringstream custom("[keys]\nlocal=Ctrl-A\n");test.parse(custom);
    if(test.action(1)!=14||test.action(14)!=-1||test.action(2)!=2)return 10;
    for(string bad:{"local=Ctrl+B","local=Ctrl+C","local=Ctrl+A\nlocal=Ctrl+E","bad"}){
        istringstream in(bad);test.parse(in);
        if(test.warning.empty()||test.keys!=test.defaults)return 11;
    }
    cout<<"PASS: shortcuts, scrollback, highlight, masking, terminal, hosts, Linux/macOS metric records\n";return 0;
}
int main(int argc,char** argv){
    setlocale(LC_ALL,"");shellMask=umask(0077);
    if(argc==2&&getenv("ORBIT_ASK_SOCKET"))return askHelper(getenv("ORBIT_ASK_SOCKET"),argv[1]);
    if(argc==2&&string(argv[1])=="--self-test")return selfTest();
    if(argc==2&&string(argv[1])=="--version"){cout<<version<<"\n";return 0;}
    if(argc>1){cout<<"Orbit SSH "<<version<<" · orbit [--self-test]\n? help | m username/full account | Enter connect | i import | a add | e edit | r rename | R refresh | v details | p passwords | s star | / search | q quit\nDefault: Ctrl-N local | Ctrl-B split | Ctrl-O layout | Ctrl-T new tab | Ctrl-H/L switch | Ctrl-K/J scroll | Ctrl-G highlight | Ctrl-X disconnect | Ctrl-P compact/full | Ctrl-] monitor | Ctrl-F files\nFiles: V host overview | o open | e edit | s sort | S reverse | M distribute | t transfer\n";return 0;}
    try{
        if(!getenv("HOME"))throw runtime_error("HOME 未设置");
        string home=getenv("HOME"),dir=home+"/.orbitssh",file=dir+"/hosts";
        if(mkdir(dir.c_str(),0700)&&errno!=EEXIST)throw runtime_error("无法创建主机库");
        int lock=open((dir+"/lock").c_str(),O_CREAT|O_RDWR|O_CLOEXEC,0600);
        if(lock<0||flock(lock,LOCK_EX|LOCK_NB))throw runtime_error("无法锁定主机库，请检查权限或关闭其他 Orbit 实例");
        shortcuts.load(home);
        auto hosts=load(file);for(int sig:{SIGINT,SIGHUP,SIGTERM})signal(sig,[](int){stopping=1;});
        Terminal tty;workspace(hosts,home,file,tty);
        close(lock);
    }catch(const exception& e){cerr<<"Orbit: "<<e.what()<<'\n';return 1;}
}
