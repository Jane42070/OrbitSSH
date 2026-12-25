#pragma once
#include <arpa/inet.h>

static const string version="v0.4.1";
static string maskIPs(string text){
    const string chars="0123456789abcdefABCDEF:.";
    for(size_t i=0;(i=text.find_first_of(chars,i))!=string::npos;){
        size_t end=min(text.find_first_not_of(chars,i),text.size());
        string token=text.substr(i,end-i);
        if(count(token.begin(),token.end(),':')>=2){
            string masked=token.substr(0,token.find(':'))+"::****";
            text.replace(i,end-i,masked);i+=masked.size();continue;
        }
        size_t first=token.find_first_of("0123456789");
        if(first!=string::npos){
            string ip=token.substr(first,token.find_first_not_of("0123456789.",first)-first);
            in_addr addr{};
            if(inet_pton(AF_INET,ip.c_str(),&addr)==1){
                string masked=ip.substr(0,ip.find('.'))+".***.***"+ip.substr(ip.rfind('.'));
                text.replace(i+first,ip.size(),masked);i+=first+masked.size();continue;
            }
        }
        i=end;
    }
    return text;
}

static void showHelp(){
    auto k=[](const string& name){return shortcuts.label(name);};
    const vector<string> lines={
        "鼠标", "单击选择，双击连接或打开，滚轮浏览", "点击底部操作、标签或文件栏标题",
        "主机库", "Enter 连接    j/k 或 ↑↓ 移动    / 搜索", "g/G 首尾  PgUp/PgDn 翻页", "搜索：空格分词  Enter 应用  Esc 取消", "a 新增  e 编辑  r 改名  d 删除  v 详情", "u 撤销本次列表内最近一次删除", "s 收藏  f 筛选  p 密码  R 刷新配置", "m 用户名 / 完整账号  i 导入  A 导入筛选项", "编辑页：Enter 修改  x 继承  s 保存",
        "终端 · ^ 表示 Ctrl", k("local")+" 本地终端  "+k("new_tab")+" 主机库  "+k("close")+" 关闭",
        k("split")+" 分屏/标签  "+k("layout")+" 左右/上下/网格",
        k("previous")+" / "+k("next")+" 切换焦点  或点击窗格",
        k("scroll_up")+" / "+k("scroll_down")+" 上下翻半屏  Esc 到底",
        k("highlight")+" 命令高亮  "+k("files")+" 远程文件",
        k("compact")+" 完整/简洁监控  "+k("monitor")+" 显隐",
        "双栏文件", "V 目录总览  空格勾选  v 全部/仅选中", "总览：h/l 绑定左/右栏  R 刷新  q 返回", "Ctrl-H / L 左右栏  Ctrl-J / K 切换主机", "b 绑定主机  h 上级  l 进入  空格多选", "t 传输  y/p 复制粘贴  M 多机分发", "o 打开  e 编辑  s 排序  S 反向", "a 建目录  r 改名  d 删除  q 返回"
    };
    int start=0;
    while(!stopping){
        int rows=max(1,H-5);
        start=clamp(start,0,max(0,int(lines.size())-rows));
        cout<<reset<<"\033[2J"<<at(1,3)<<boldStyle<<mint<<"◈ ORBIT / 操作帮助  "<<version<<reset;
        for(int i=0;i<rows&&i+start<int(lines.size());++i){
            auto& line=lines[i+start];
            cout<<at(i+3,3)<<(line.size()<16?gold:reset)<<fit(line,W-4,false);
        }
        cout<<at(H-1,3)<<mint<<"j/k 滚动   ? / Esc / q 关闭"<<reset<<flush;
        int c=key(false,true);
        if(c==Click&&pointerEvent.y==H-1)break;
        if(c==WheelUp)c='k';if(c==WheelDown)c='j';
        if(c==27||c==3||c=='?'||c=='q')break;
        if(c=='j'||c==1002)++start;
        if(c=='k'||c==1001)--start;
    }
}
