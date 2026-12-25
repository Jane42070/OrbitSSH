#pragma once
#include <map>

struct Shortcuts {
    const map<string,int> defaults={{"split",2},{"layout",15},{"local",14},{"new_tab",20},
        {"previous",8},{"next",12},{"close",24},{"files",6},{"monitor",29},{"compact",16},
        {"highlight",7},{"scroll_up",11},{"scroll_down",10}};
    map<string,int> keys=defaults;
    string warning;
    int action(int byte)const{
        if(byte>31)return -1;
        for(auto& entry:keys)if(entry.second==byte)return defaults.at(entry.first);
        return -1;
    }
    string label(const string& name)const{return string("^")+char(keys.at(name)+64);}
    void load(const string& home){
        string file=home+"/.config/OrbitSSH/config.ini";
        ifstream in(file);
        if(!in){if(access(file.c_str(),F_OK)==0)warning="无法读取 config.ini，使用默认快捷键";return;}
        parse(in);
    }
    void parse(istream& in){
        keys=defaults;warning.clear();
        auto draft=defaults;map<string,bool> seen;
        string line;int number=0;
        while(getline(in,line)){
            ++number;line=lower(line.substr(0,line.find_first_of("#;")));
            line.erase(remove_if(line.begin(),line.end(),[](char c){return c==' '||c=='\t'||c=='\r';}),line.end());
            if(line.empty()||line=="[keys]")continue;
            auto eq=line.find('=');string name=line.substr(0,eq),v=line.substr(eq+1);
            int code=0;
            if(v.size()==6&&(v.substr(0,5)=="ctrl+"||v.substr(0,5)=="ctrl-")){
                char ch=v.back();if(ch>='a'&&ch<='z')code=ch-'a'+1;else if(ch==']')code=29;
            }
            if(eq==string::npos||!defaults.count(name)||seen[name]||!code||code==3||code==4||code==9||code==13){
                warning="config.ini 第 "+to_string(number)+" 行无效，使用默认快捷键";return;
            }
            draft[name]=code;seen[name]=true;
        }
        map<int,string> used;
        for(auto& entry:draft){
            auto& other=used[entry.second];
            if(!other.empty()){warning="快捷键冲突："+other+" / "+entry.first+"，使用默认值";return;}
            other=entry.first;
        }
        if(in.bad()){warning="读取 config.ini 失败，使用默认快捷键";return;}
        keys=draft;
    }
};
static Shortcuts shortcuts;
static constexpr int OpenLocal=-2;
static mode_t shellMask=0022;
