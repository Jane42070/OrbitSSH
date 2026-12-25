#pragma once
#include <map>

bool editHost(Host& h){
    auto split=h.target.find('@');
    string user=split==string::npos?"":h.target.substr(0,split);
    string alias=split==string::npos?h.target:h.target.substr(split+1);
    struct Field {string label;string* value;string* effective;};
    Effective e;
    vector<Field> fields={
        {"显示名称",&h.name,nullptr},{"别名 / 目标",&alias,nullptr},
        {"实际地址",&h.address,&e.address},{"用户名",&user,&e.user},
        {"端口",&h.port,&e.port},{"分组",&h.group,nullptr},
        {"私钥绝对路径",&h.identity,&e.identity},{"跳板机",&h.jump,&e.jump},
        {"保活秒数",&h.alive,&e.alive}
    };
    int pos=alias.empty()?1:0;
    bool refresh=true;
    while(!stopping){
        h.target=user.empty()?alias:user+"@"+alias;
        bool ok=valid(h)&&alias.find('@')==string::npos;
        if(refresh){e=ok?resolveHost(h):Effective{};refresh=false;}
        string preview=!ok?"请检查目标、地址、用户名、端口及路径":e.account().empty()?"OpenSSH 解析失败，请检查配置":e.account();
        cout<<reset<<"\033[2J"<<at(1,2)<<mint<<boldStyle<<"◈ 主机配置"<<reset<<"  "<<(e.account().empty()?red:blue)<<fit(preview,W-16,false);
        int rows=max(1,H-4),start=max(0,pos-rows+1);
        for(int i=start;i<int(fields.size())&&i<start+rows;++i){
            auto& f=fields[i];bool inherited=f.effective&&f.value->empty();
            string value=inherited?*f.effective:*f.value;
            string source=!f.effective?"":inherited?"继承":"手动";
            cout<<at(3+i-start,2)<<reset<<(i==pos?"\033[48;5;24m":"")<<mint<<(i==pos?"▎ ":"  ")
                <<fit(f.label,14)<<(inherited?dim:gold)<<fit(source,6)<<reset<<fit(value.empty()?"—":value,W-24,false);
        }
        string bar=" j/k 选择  Enter 修改  x 恢复继承  s 保存  Esc 取消";
        cout<<at(H-1)<<dim<<fit(" 继承 = OpenSSH 配置或默认值 · 仅保存到 Orbit",W,false)
            <<at(H)<<mint<<fit(bar,W,false)<<reset<<flush;
        int c=key(false,true);
        if(c==WheelUp)c='k';if(c==WheelDown)c='j';
        if(c==Click){
            int y=pointerEvent.y,hit=start+y-3;
            if(y==H)c=barKey(1,bar," \rxs\033");
            else if(y>=3&&y<3+rows&&hit<int(fields.size())){
                pos=hit;if(!pointerEvent.twice("field:"+to_string(pos)))continue;c=13;
            }else continue;
        }
        if(c==27||c==3||c=='q')return false;
        if(c=='s'||c==19){
            if(!ok)continue;
            if(h.name.empty())h.name=alias;
            return true;
        }
        auto& field=fields[pos];
        if(c=='j'||c==1002||c==9)pos=(pos+1)%int(fields.size());
        else if(c=='k'||c==1001)pos=(pos+int(fields.size())-1)%int(fields.size());
        else if(c=='x'&&field.effective){field.value->clear();refresh=true;}
        else if(c==13||c==10){
            string value=*field.value;
            if(!prompt(field.label,value)||value==*field.value)continue;
            if(pos==1&&value.find('@')!=string::npos){
                auto a=value.find('@');if(!a)continue;
                user=value.substr(0,a);alias=value.substr(a+1);
            }else *field.value=value;
            refresh=pos!=0&&pos!=5;
        }
    }
    return false;
}
