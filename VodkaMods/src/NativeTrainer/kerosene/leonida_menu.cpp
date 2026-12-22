#include "kerosene.h"
#include "leonida_menu.h"

namespace ui { void resetSelection(); }

namespace leonida {
namespace {
int pageId=-1;
int bankMenuId=-1;
Section entry{};
Page current{};
bool needsOpen{}, waitingOpen{};
uint64_t openedAfter{};

struct LocalModule {
    HMODULE handle{};
    LocalModule(){GetModuleHandleExW(0,L"CheatMenuMod.dll",&handle);}
    ~LocalModule(){if(handle)FreeLibrary(handle);}
    FARPROC find(const char* name)const{return handle?GetProcAddress(handle,name):nullptr;}
};

bool send(const Input& input){
    const LocalModule local;
    auto submit=reinterpret_cast<Submit>(local.find("leonida_menu_submit"));
    return submit && submit(abi,&input,sizeof(input));
}

void select(Command command,uint32_t item=0,const std::string& text={}){
    Input input{current.revision,command,item};
    snprintf(input.text,sizeof(input.text),"%s",text.c_str());
    if(!send(input))util::notify("本地菜单正在更新，请重试。");
}

void rebuild(ui::Menu& menu){
    menu.title="原版事件与本地功能";
    if(!current.ready || needsOpen || waitingOpen){
        menu.info("正在连接本地故事模式模块","需要配套的 CheatMenuMod 和 TrainerWorld。");
        return;
    }
    menu.title=current.title;
    if(current.canBack)menu.action("返回上一级","",[]{select(Command::Back);});
    for(uint32_t i=0;i<current.count;++i){
        const auto& row=current.rows[i];
        std::string value=row.value;
        if(row.kind==RowKind::Search){
            const std::string label=row.label;
            menu.action(label,"Ctrl+V 粘贴中文，Delete 清空。",[i,label,value]{
                ui::textInput(label,value,[i](const std::string& text){select(Command::Search,i,text);});
            }).val([value]{return value.empty()?std::string("全部"):value;});
        }else if(row.kind==RowKind::Amount){
            menu.action(row.label,"输入非负整数，Enter 确认，Esc 取消。",[i]{
                ui::textInput("输入活期余额，最高为当前账户上限","",[i](const std::string& text){
                    select(Command::SetAmount,i,text);
                });
            }).val([value]{return value;});
        }else if(row.kind==RowKind::Action){
            menu.action(row.label,value,[i]{select(Command::Select,i);}).val([value]{return value;});
        }else{
            menu.info(row.label,"",[value]{return value;});
        }
    }
    if(current.index)menu.action("上一批","",[]{select(Command::Previous);});
    if(current.index+1<current.pages)menu.action("下一批","",[]{select(Command::Next);});
    if(current.pages>1)menu.info("目录批次","",[]{return std::to_string(current.index+1)+" / "+std::to_string(current.pages);});
}

void enter(Section section){
    entry=section;
    needsOpen=true;
    waitingOpen=false;
}
}

void addLinks(int home,int player,int travel){
    pageId=ui::create("原版事件与本地功能");
    ui::get(pageId).rebuild=rebuild;
    ui::get(home).link("原版事件与本地功能",pageId,"原版彩蛋、随机事件、犯罪档案、模型预览和扩展操作。",[]{enter(Section::Home);});
    ui::get(home).link("任务选择",pageId,"搜索并启动原版任务，也可预选当前任务的分支。",[]{enter(Section::MissionSelection);});
    ui::get(home).link("插件预览",pageId,"查看剧情插件的内容和触发条件，勾选启用。",[]{enter(Section::Plugins);});
    ui::get(player).link("人物基础属性与复制钥匙",pageId,"杰森和露西娅的原版健身进度、体型与上车选项。",[]{enter(Section::Player);});
    ui::get(travel).link("原车与乘客传送",pageId,"沿用原车实例和车内座位，支持地图导航点和本地书签。",[]{enter(Section::VehicleTravel);});
    if(bankMenuId>=0)
        ui::get(bankMenuId).link("BuckMe 银行",pageId,"自定义活期余额，或补到当前账户上限。",[]{enter(Section::BuckMe);});
}

void setBankMenu(int cashMenu){bankMenuId=cashMenu;}

bool back(){
    if(ui::currentMenu()!=pageId || !current.ready || needsOpen || waitingOpen || !current.canBack)return false;
    select(Command::Back);
    return true;
}

void tick(){
    const bool menuOpen=ui::isOpen();
    const bool localPage=menuOpen && ui::currentMenu()==pageId;
    const bool clean=ui::settings.cleanMode;
    const auto flags=(menuOpen?MenuOpen:0u)|(localPage?LocalPage:0u)|(clean?CleanMode:0u);
    const LocalModule local;
    auto read=reinterpret_cast<ReadPage>(local.find("leonida_menu_read"));
    Page next{};
    if(!read || !read(abi,flags,&next,sizeof(next)))return;
    if(needsOpen && localPage && send({0,Command::Open,static_cast<uint32_t>(entry)})){
        openedAfter=next.navigation;
        needsOpen=false;
        waitingOpen=true;
    }
    const bool first=current.noticeRevision==0 && current.revision==0;
    const bool navigated=next.navigation!=current.navigation;
    const bool refresh=next.revision!=current.revision || next.ready!=current.ready;
    const bool close=current.closeRequest!=next.closeRequest && !first;
    const bool notice=next.noticeRevision!=current.noticeRevision && !first;
    current=next;
    if(waitingOpen && next.navigation!=openedAfter && next.ready)waitingOpen=false;
    if(close && localPage)ui::close();
    if(notice && (!clean || menuOpen) && next.notice[0])util::toast("%s",next.notice);
    if(localPage && refresh && !ui::textInputActive()){
        if(navigated)ui::resetSelection();
        ui::refresh();
    }
}
}
