#include <windows.h>
#include <commdlg.h>
#include <shlwapi.h>
#include <algorithm>
#pragma comment(lib,"comdlg32.lib")
#include <shellapi.h>
#include <shlobj.h>
#include <dwmapi.h>
#include <wrl.h>
#include <WebView2.h>
#include <filesystem>
#include <fstream>
#include <functional>
#include <sstream>
#include "apps/shell/dock_session.h"
#include "platform/windows/dynamic_island/system_media_session.h"
#include "apps/shell/glass_settings_session.h"
#include "apps/shell/calendar_session.h"
#include "apps/shell/clock_session.h"
#include "platform/windows/widget_ui/desktop_level.h"
#include "apps/shell/organizer_session.h"
#include "apps/shell/desktop_icons_session.h"
#include "apps/shell/taskbar_session.h"
#include "apps/shell/minimize_animation_session.h"
#include "apps/shell/dynamic_island_session.h"
#include "core/settings/json_settings_codec.h"
#include "core/settings/settings_store.h"
#include "vendor/nlohmann/json.hpp"
#include "lite-page.h"
#include "platform/windows/dynamic_island/island_drop.h"
#include "platform/windows/dynamic_island/island_preview.h"
using namespace lume;
using namespace lume::shell;
using namespace lume::platform::windows;
using Microsoft::WRL::ComPtr;
using Microsoft::WRL::Callback;
namespace fs=std::filesystem;
using J=nlohmann::json;
using C=lume::ui::PageCommand;
constexpr UINT Open=WM_APP+120,Changed=WM_APP+121,Tray=WM_APP+122;
#include <wincrypt.h>
#pragma comment(lib,"crypt32.lib")
static HWND mainWindow;
static void TintSettingsFrame(bool light){
    BOOL dark=!light;
    COLORREF caption=light?RGB(235,244,255):RGB(16,29,48);
    COLORREF text=light?RGB(18,41,67):RGB(236,245,255);
    DwmSetWindowAttribute(mainWindow,20,&dark,sizeof(dark));
    DwmSetWindowAttribute(mainWindow,35,&caption,sizeof(caption));
    DwmSetWindowAttribute(mainWindow,36,&text,sizeof(text));
}

static std::wstring SettingsPage(){
    std::wstring page(Page);
    const wchar_t* tokens[]={L"asset:snow",L"asset:0",L"asset:1",L"asset:2",L"asset:3"};
    for(int n=0;n<5;++n){
        auto pos=page.find(tokens[n]);
        auto resource=FindResourceW(nullptr,MAKEINTRESOURCEW(201+n),RT_RCDATA);
        if(!resource||pos==std::wstring::npos)continue;
        auto data=static_cast<const BYTE*>(LockResource(LoadResource(nullptr,resource)));
        DWORD size=SizeofResource(nullptr,resource),length=0;
        constexpr DWORD flags=CRYPT_STRING_BASE64|CRYPT_STRING_NOCRLF;
        if(!data||!CryptBinaryToStringW(data,size,flags,nullptr,&length))continue;
        std::wstring image(length,0);
        if(CryptBinaryToStringW(data,size,flags,image.data(),&length)){
            image.resize(length);
            page.replace(pos,wcslen(tokens[n]),L"data:image/png;base64,"+image);
        }
    }
    return page;
}
static bool gameMode=false, changingMode=false;
static bool loading=false,pageReady=false,initialNav=false,reopened=false;
static int pendingSection=0;
static std::function<int()> islandStatus;
static std::function<void(bool)> setHidden;
static fs::path root,bin;
static bool testing=false,quitting=false,verifyDesktop=false;
static ComPtr<ICoreWebView2Controller> controller;
static ComPtr<ICoreWebView2> web;
static constexpr auto runKey=L"Software\\Microsoft\\Windows\\CurrentVersion\\Run";
static std::wstring launchCommand(){
    return L"\""+(bin/L"Yuki.exe").wstring()+L"\" --tray";
}
static bool ownsStartup(const wchar_t* name){
    wchar_t command[1024]{};
    DWORD bytes=sizeof(command);
    return RegGetValueW(HKEY_CURRENT_USER,runKey,name,RRF_RT_REG_SZ,nullptr,command,&bytes)==ERROR_SUCCESS
        &&_wcsicmp(command,launchCommand().c_str())==0;
}
static bool startsAtLogin(){
    return ownsStartup(L"ChengJing")||ownsStartup(L"ChengJingInstalled");
}
static bool setStartup(bool enabled){
    if(testing)return false;
    if(enabled){
        if(startsAtLogin())return true;
        const auto command=launchCommand();
        for(auto name:{L"ChengJing",L"ChengJingInstalled"}){
            DWORD size=0;
            if(RegGetValueW(HKEY_CURRENT_USER,runKey,name,RRF_RT_ANY,nullptr,nullptr,&size)!=ERROR_FILE_NOT_FOUND)continue;
            return RegSetKeyValueW(HKEY_CURRENT_USER,runKey,name,REG_SZ,command.c_str(),
                static_cast<DWORD>((command.size()+1)*sizeof(wchar_t)))==ERROR_SUCCESS;
        }
        return false;
    }
    for(auto name:{L"ChengJing",L"ChengJingInstalled"})
        if(ownsStartup(name)&&RegDeleteKeyValueW(HKEY_CURRENT_USER,runKey,name)!=ERROR_SUCCESS)return false;
    return !startsAtLogin();
}
static std::function<void(J)> receive;
static std::function<void()> publish,onIdle;
static std::string path(const char* name){return (root/name).u8string();}
static void show(){PostMessageW(mainWindow,Open,0,0);}
static void changed(){if(!quitting) PostMessageW(mainWindow,Changed,0,0);}
static void notify(const std::wstring&,bool attention){changed();if(attention&&!testing)show();}
static J json(const std::wstring& s){auto j=J::parse(s,nullptr,false);return j.is_object()?j:J::object();}
static void send(const J& j){
 if(!web)return;
 if(testing)std::ofstream(root/L"flow.log",std::ios::app)<<"send "<<j.size()<<std::endl;
 auto s=j.dump(-1,' ',true,J::error_handler_t::replace);
 web->PostWebMessageAsJson(std::wstring(s.begin(),s.end()).c_str());
}
static bool clearingCache=false;
static std::uintmax_t disposableBytes(){
    auto total=testing?0ULL:lume::platform::windows::ExpiredIslandDragBytes();
    std::error_code ec;
    const auto folder=root/L"WebView2"/L"EBWebView"/L"Default"/L"Cache";
    for(fs::recursive_directory_iterator it(folder,fs::directory_options::skip_permission_denied,ec),end;
        !ec && it!=end;it.increment(ec)){
        std::error_code error;
        if(!it->is_regular_file(error)||it->is_symlink(error))continue;
        const auto size=it->file_size(error);
        if(!error)total+=size;
    }
    return total;
}
static void cacheAction(bool clear){
    if(clearingCache)return;
    const auto before=disposableBytes();
    if(!clear){send({{"cacheBytes",before}});return;}
    clearingCache=true;
    auto finish=[before](HRESULT result)->HRESULT{
        clearingCache=false;
        if(!testing)lume::platform::windows::CleanIslandDragImages();
        const auto after=disposableBytes();
        send({{"cacheBytes",after},{"released",before>after?before-after:0},{"cacheError",FAILED(result)}});
        return S_OK;
    };
    ComPtr<ICoreWebView2_13> view;
    ComPtr<ICoreWebView2Profile> profile;
    ComPtr<ICoreWebView2Profile2> cleaner;
    if(!web||FAILED(web.As(&view))||FAILED(view->get_Profile(&profile))||FAILED(profile.As(&cleaner))){
        finish(E_NOINTERFACE);
        return;
    }
    auto callback=Callback<ICoreWebView2ClearBrowsingDataCompletedHandler>(finish);
    HRESULT result=cleaner->ClearBrowsingData(COREWEBVIEW2_BROWSING_DATA_KINDS_DISK_CACHE,callback.Get());
    if(FAILED(result))finish(result);
}
static DynamicIslandSessionOptions islandOptions(SystemMediaSession& media){
 DynamicIslandSessionOptions o{};
 o.preferencesPath=path("dynamic-island-preferences.json");
 o.notify=[](const std::wstring&){changed();};o.openSettings=show;
 o.manageTools=[](){PostMessageW(mainWindow,Open,1,0);};
 o.openReminderSettings=[](){PostMessageW(mainWindow,Open,2,0);};
 o.externalMedia=[&media]{return media.Snapshot();};
 o.externalControl=[&media](dynamic_island::Action a){media.Control(a);};
 o.externalSetPlaying=[&media](bool b){media.SetPlaying(b);};
 return o;
}
static DockSessionOptions dockOptions(){
 DockSessionOptions o{};o.preferencesPath=path("dock-preferences.json");
 o.managerWindow=[](){return mainWindow;};return o;
}
struct Desktop {
 HINSTANCE instance=GetModuleHandleW(nullptr);
 LocalSettingsFileStore files;
 settings::JsonSettingsCodec codec;
 settings::SettingsStore store{files,codec};
 settings::SettingsSnapshot prefs=store.Load(path("ui-preferences.json"));
 GlassSettingsSession glass{path("glass-settings.json")};
 ClockSession timeWidget{instance,prefs.clock,[this](const settings::ClockSettings& c){
    auto n=prefs;n.clock=c;if(!store.Save(path("ui-preferences.json"),n))return false;prefs=n;return true;},notify,show};
 CalendarSession calendarWidget{instance,path("calendar-preferences.json"),notify,show};
 OrganizerSession folders{instance,path("organizer-preferences.json"),notify,show,nullptr,{},{},true};
 DesktopIconsSession icons{instance,path("desktop-icons-preferences.json"),notify};
 TaskbarSession bar{instance,{path("taskbar-state.json"),bin/L"taskbar-runtime",root/L"native-taskbar-runtime"},notify};
 MinimizeAnimationSession minimize{instance,path("minimize-preferences.json"),notify};
 DockSession strip{instance,dockOptions(),notify,show,show,[]{return !!IsWindowVisible(mainWindow);}};
 SystemMediaSession media;
 DynamicIslandSession pill{instance,islandOptions(media)};
 J options=J::object();
 bool idle=false;
 void persist(){
   const auto dest=path("interface.json");
   if(files.Write(dest+".tmp",options.dump(2)))files.Rename(dest+".tmp",dest);
 }
 void exportSettings(const J& modes){
    wchar_t name[MAX_PATH]=L"霁雪玻璃.json";
    OPENFILENAMEW dlg{sizeof(dlg)};dlg.hwndOwner=mainWindow;dlg.lpstrFile=name;dlg.nMaxFile=MAX_PATH;
    dlg.lpstrFilter=L"JSON\0*.json\0\0";dlg.lpstrDefExt=L"json";dlg.Flags=OFN_OVERWRITEPROMPT|OFN_PATHMUSTEXIST|OFN_NOCHANGEDIR;
    if(GetSaveFileNameW(&dlg)){
      auto values=json(glass.State())["components"];J out;
      for(auto key:{"dock","dynamicIsland","clock","calendar","organizer"})out[key]=values.at(key);
      std::ofstream f{fs::path(name)};f<<J{{"version",1},{"components",out},{"mode",modes}}.dump(2);f.close();
      send({{"notice",f?"已导出方案":"导出失败"}});
    }
 }
 void start(bool resuming){
   std::string bytes;
   if(files.ReadBounded(path("interface.json"),16384,bytes)){
     auto saved=J::parse(bytes,nullptr,false);if(saved.is_object())options=saved;
   }
   pill.IslandPlus(resuming ? "{}" : R"({"op":"startup"})");
   timeWidget.Restore();calendarWidget.Restore();folders.Restore();icons.Restore();bar.Restore();
   minimize.Restore();strip.Restore();pill.Restore();
 }
 void tick(){
   pill.PollNotifications();
   QUERY_USER_NOTIFICATION_STATE s{};
   bool now=SUCCEEDED(SHQueryUserNotificationState(&s))&&(s==QUNS_RUNNING_D3D_FULL_SCREEN||s==QUNS_PRESENTATION_MODE);
   if(now!=idle){strip.SetGameIdle(now);idle=now;}
 }
 void stop(bool clearRecent){
   pill.Shutdown(clearRecent);strip.Shutdown();minimize.Shutdown();bar.Shutdown();icons.Shutdown();
   folders.Shutdown();calendarWidget.Shutdown();timeWidget.Shutdown();glass.Flush();
 }
 J extraState(){
   auto island=json(pill.State()),org=json(folders.State()),icon=json(icons.State());
   auto mini=minimize.Preferences();auto task=bar.Preferences();
   const auto& d=strip.Snapshot();const auto& c=timeWidget.Snapshot().Active();
   std::vector<lume::dynamic_island::ExpandedWidget> cards;
   lume::dynamic_island::DecodeExpandedLayout(island.value("expandedLayout",1u),cards);
   const auto day=pill.CountdownSettings();
   return {{"dayTitle",day.title},{"dayDate",day.date},{"dayAlert",day.reminder},{"islandState",island},{"cards",cards},{"plus",J::parse(pill.IslandPlus())},
      {"iconAuto",icon.value("enableAutoHide",false)},{"iconDelay",icon.value("autoHideDelay",5)},{"iconRestore",icon.value("showIconsOnAnyInput",true)},
      {"orgNames",org.value("showNames",true)},{"orgScale",org.value("iconScale",70)},{"orgGap",org.value("iconSpacing",8)},{"orgCollect",org.value("collectNew",true)},
      {"clockScale",c.scale},{"clockMat",c.material},{"clockError",json(timeWidget.State()).value("error","")},
      {"calMat",int(calendarWidget.Snapshot().MaterialChoice())},
      {"barClear",task.transparentTaskbar},{"barHide",task.autoHideTaskbar},
      {"miniRestore",mini.restore},{"miniLaunch",mini.launch},{"miniTime",mini.durationMs},
      {"gridSize",d.launchpadScale},{"gridIcons",d.launchpadIconScale},{"dockRunning",d.showRunning},
      {"animLaunch",d.animateLaunch},{"animRestore",d.animateRestore},{"animClose",d.animateClose}};
 }
 bool extraAction(const std::string& k,const J& j,bool b){
   const int val=j.value("value",0);
   auto entry=[&](C first,int lo,int hi){return C(int(first)+std::clamp(val,lo,hi)-lo);};
   auto clockCommand=[&](C cmd){timeWidget.HandlePage(cmd,mainWindow);};
   auto calendarCommand=[&](C cmd){calendarWidget.HandlePage(cmd,mainWindow);};
   if(k=="iScreen")pill.HandlePage(entry(C::IslandScreenFirst,0,64));
   else if(k=="iSize")pill.HandlePage(entry(C::IslandSizeSmall,0,2));
   else if(k=="iLeft"||k=="iRight"){
      if((val>=0&&val<=8)||val==10||(val>=12&&val<=15))
        pill.HandlePage(entry(k=="iLeft"?C::IslandLeftWidgetFirst:C::IslandRightWidgetFirst,0,15));
   }
   else if(k=="iWidth")pill.SetCompactOptions(val,-1,-1);
   else if(k=="iFont")pill.SetCompactOptions(-1,val,-1);
   else if(k=="iMedia")pill.SetCompactOptions(-1,-1,int(b));
   else if(k=="iShape")pill.HandlePage(entry(C::IslandShapeStandard,0,1));
   else if(k=="iMaterial")pill.HandlePage(entry(C::IslandMaterialNone,0,2));
   else if(k=="iHover")pill.HandlePage(b?C::IslandHoverOn:C::IslandHoverOff);
   else if(k=="iDelay")pill.HandlePage(entry(C::IslandHoverDelayFirst,100,1000));
   else if(k=="iTop")pill.HandlePage(b?C::IslandTopmostOn:C::IslandTopmostOff);
   else if(k=="iFullscreen")pill.HandlePage(b?C::IslandHideFullscreenOn:C::IslandHideFullscreenOff);
   else if(k=="iAuto")pill.HandlePage(b?C::IslandAutoHideOn:C::IslandAutoHideOff);
   else if(k=="iPopup")pill.HandlePage(b?C::IslandAutoPopupOn:C::IslandAutoPopupOff);
   else if(k=="iClock")pill.HandlePage(entry(C::IslandClockSimple,0,5));
   else if(k=="iCal")pill.HandlePage(entry(C::IslandCalendarDefault,0,1));
   else if(k=="iSpeed")pill.HandlePage(entry(C::IslandAnimationSlow,0,2));
   else if(k=="iBounce")pill.HandlePage(entry(C::IslandBounceSubtle,0,2));
   else if(k=="iExpand")pill.HandlePage(C::IslandExpand);
   else if(k=="iCollapse")pill.HandlePage(C::IslandCollapse);
   else if(k=="iReset")pill.HandlePage(C::IslandResetAppearance);
   else if(k=="iDay"){
     auto day=pill.CountdownSettings();
     day.title=j.at("title").get<std::string>();
     day.date=j.at("date").get<int>();
     day.countUp=false;
     day.reminder=j.value("alert",false);
     if(day.date>0 && pill.SaveCountdownSettings(day)){
       auto values=j.at("cards").get<std::vector<lume::dynamic_island::ExpandedWidget>>();
       auto code=lume::dynamic_island::EncodeExpandedLayout(values);
       if(code<=lume::dynamic_island::ExpandedLayoutMaximum) pill.HandlePage(C(int(C::IslandExpandedLayoutFirst)+code));
     }
   }
   else if(k=="iCards"){
     auto values=j.at("cards").get<std::vector<lume::dynamic_island::ExpandedWidget>>();
     auto code=lume::dynamic_island::EncodeExpandedLayout(values);
     if(code<=lume::dynamic_island::ExpandedLayoutMaximum) pill.HandlePage(C(int(C::IslandExpandedLayoutFirst)+code));
   }
   else if(k=="clockMat")clockCommand(entry(C::ClockMaterialNone,0,2));
   else if(k=="clockScale")clockCommand(entry(C::ClockScaleFirst,50,300));
   else if(k=="clockCenter")clockCommand(C::ClockCenter);
   else if(k=="clockPosition")clockCommand(C::ClockPosition);
   else if(k=="clockColor")clockCommand(C::ClockColor);
   else if(k=="clockReset")clockCommand(C::ClockReset);
   else if(k=="calMat")calendarCommand(val==3?C::CalendarMaterialNone:entry(C::CalendarLiquidGlass,0,2));
   else if(k=="calText")calendarCommand(C::CalendarTextColor);
   else if(k=="calHighlight")calendarCommand(C::CalendarHighlightColor);
   else if(k=="calColor")calendarCommand(C::CalendarPanelColor);
   else if(k=="calReset")calendarCommand(C::CalendarReset);
   else if(k=="orgScale")folders.HandlePage(entry(C::OrganizerIconScaleFirst,50,120));
   else if(k=="orgGap")folders.HandlePage(entry(C::OrganizerIconSpacingFirst,0,24));
   else if(k=="orgNames")folders.HandlePage(b?C::OrganizerShowNamesOn:C::OrganizerShowNamesOff);
   else if(k=="orgCollect")folders.HandlePage(b?C::OrganizerCollectNewOn:C::OrganizerCollectNewOff);
   else if(k=="iconAuto")icons.HandlePage(b?C::IconsAutoHideOn:C::IconsAutoHideOff);
   else if(k=="iconDelay")icons.HandlePage(entry(C::IconsDelayFirst,3,60));
   else if(k=="iconRestore")icons.HandlePage(b?C::IconsRestoreOn:C::IconsRestoreOff);
   else if(k=="gridSize")strip.HandlePage(entry(C::DockLaunchpadScaleFirst,60,140));
   else if(k=="gridIcons")strip.HandlePage(entry(C::DockLaunchpadIconScaleFirst,50,120));
   else if(k=="dockRunning")strip.HandlePage(b?C::DockShowRunningOn:C::DockShowRunningOff);
   else if(k=="animLaunch")strip.HandlePage(b?C::DockAnimateLaunchOn:C::DockAnimateLaunchOff);
   else if(k=="animClose")strip.HandlePage(b?C::DockAnimateCloseOn:C::DockAnimateCloseOff);
   else if(k=="animRestore")strip.HandlePage(b?C::DockAnimateRestoreOn:C::DockAnimateRestoreOff);
   else if(k=="barHide"||k=="barClear"){
     auto v=bar.Preferences();if(k=="barHide")v.autoHideTaskbar=b;else v.transparentTaskbar=b;
     bar.Apply(v);
   }else if(k=="miniTime"||k=="miniRestore"||k=="miniLaunch"){
     auto v=minimize.Preferences();
     if(k=="miniTime")v.durationMs=std::clamp(val,50,2000);
     else if(k=="miniRestore")v.restore=b;else v.launch=b;
     minimize.Apply(v);
   }else return false;
   return true;
 }
 J state(){
   const auto& d=strip.Snapshot();
   auto style=int(lume::clock::ParseStyle(timeWidget.Snapshot().style));
   return {{"startup",startsAtLogin()},{"extra",extraState()},{"clockStyle",style>=5?style-2:style},{"calendarStyle",int(calendarWidget.Snapshot().theme)},{"glass",json(glass.State())},{"dock",d.enabled},{"island",pill.Running()},
      {"clock",timeWidget.Running()},{"calendar",calendarWidget.Running()},{"organizer",folders.Running()},
      {"icons",icons.Running()},{"bar",bar.Preferences().enabled},{"minimize",minimize.Preferences().enabled},
      {"launchpad",d.launchpadEnabled},{"animation",d.animation},{"reflection",d.reflection},
      {"offset",d.bottomOffset},{"size",d.iconScale},{"spacing",d.iconSpacing},{"duration",d.animationDuration},
      {"tray",d.controlCenter},{"start",d.showStartMenu},{"edge",static_cast<int>(d.edge)},
      {"dockReady",strip.Running()},{"material",d.transparent?"none":d.frosted?"frosted":"liquid"}};
 }
 void act(const J& j){
   auto k=j.value("action","");bool b=j.value("on",false);
   auto number=[&](C first,int lo,int hi){return C(int(first)+std::clamp(j.value("value",lo),lo,hi)-lo);};
   auto dockSet=[&](C cmd){strip.HandlePage(cmd);};
   if(k=="cache"){cacheAction(b);return;}
   if(k=="startup"){
      const bool saved=setStartup(b);
      send(state());
      if(!saved)send({{"notice","无法修改 Windows 启动项"}});
      return;
   }
   if(k=="plus"){
      auto result=J::parse(pill.IslandPlus(j.dump()));
      if(result.contains("error"))send({{"plusError",result["error"]}});
      else if(result.contains("timers")&&j.value("op","")=="timers")send({{"careUpdate",result}});
      else if(result.contains("items"))send({{"library",result}});
      else send(state());
      return;
   }
   if(extraAction(k,j,b)){send(state());return;}
   if(k=="frameTheme"){TintSettingsFrame(b);return;}
   if(k=="theme"){TintSettingsFrame(b);options["light"]=b;persist();return;}
   if(k=="export"){exportSettings(j.at("mode"));return;}
   if(k=="glass"){
     const auto& items=j.at("items");if(!items.is_array()||items.size()>10)return;
     for(const auto& x:items){
       const auto c=x.at("component").get<std::string>();
       const auto& values=x.at("values");if(!values.is_object()||values.size()>45)return;
       for(const auto& pair:values.items()){
         J cmd={{"scope","glass-settings"},{"action","set"},{"version",1},{"component",c},
                 {"key",pair.key()},{"value",pair.value()},{"final",false}};
         auto s=cmd.dump(-1,' ',true);glass.Handle(std::wstring(s.begin(),s.end()));
       }
       if(x.value("select",false)){
         if(!testing)options["modes"][c]=std::clamp(x.value("mode",0),0,3);
         if(testing)continue;
         bool frost=x.value("frost",false);
         if(c=="dock")dockSet(frost?C::DockFrostedGlass:C::DockLiquidGlass);
         if(c=="dynamicIsland")pill.HandlePage(frost?C::IslandMaterialFrosted:C::IslandMaterialLiquid);
         if(c=="calendar")calendarWidget.HandlePage(frost?C::CalendarFrostedGlass:C::CalendarLiquidGlass,mainWindow);
         if(c=="clock")timeWidget.HandlePage(frost?C::ClockMaterialFrosted:C::ClockMaterialLiquid,mainWindow);
         if(c=="organizer")folders.HandlePage(frost?C::OrganizerFrostedGlass:C::OrganizerLiquidGlass);
       }
     }
     if(!j.value("final",true))return;
     glass.Flush();if(!testing)persist();
   }else if(k=="dock")dockSet(b?C::DockEnable:C::DockDisable);
   else if(k=="animation")dockSet(b?C::DockAnimationOn:C::DockAnimationOff);
   else if(k=="reflection")dockSet(b?C::DockReflectionOn:C::DockReflectionOff);
   else if(k=="launchpad")dockSet(b?C::DockLaunchpadEnable:C::DockLaunchpadDisable);
   else if(k=="start")dockSet(b?C::DockStartMenuOn:C::DockStartMenuOff);
   else if(k=="tray")dockSet(b?C::DockSystemTrayOn:C::DockSystemTrayOff);
   else if(k=="openGrid")strip.ToggleLaunchpad();
   else if(k=="size")dockSet(number(C::DockIconScaleFirst,50,120));
   else if(k=="spacing")dockSet(number(C::DockIconSpacingFirst,4,24));
   else if(k=="offset")dockSet(number(C::DockBottomOffsetFirst,0,160));
   else if(k=="duration")dockSet(number(C::DockAnimationDurationFirst,50,2000));
   else if(k=="edge")dockSet(number(C::DockEdgeBottom,0,3));
   else if(k=="island")pill.HandlePage(b?C::IslandEnable:C::IslandDisable);
   else if(k=="capsule")pill.HandlePage(b?C::IslandShapeCapsule:C::IslandShapeStandard);
   else if(k=="clock")timeWidget.HandlePage(b?C::ClockEnable:C::ClockDisable,mainWindow);
   else if(k=="clockStyle")timeWidget.HandlePage(j.value("value",0)==9?C::ClockCityCard:number(C::ClockWelfare,0,8),mainWindow);
   else if(k=="calendar")calendarWidget.HandlePage(b?C::CalendarEnable:C::CalendarDisable,mainWindow);
   else if(k=="calendarStyle")calendarWidget.HandlePage(j.value("value",0)>=4?number(C::CalendarTile,4,7):number(C::CalendarSpacious,0,3),mainWindow);
   else if(k=="organizer")folders.HandlePage(b?C::OrganizerEnable:C::OrganizerDisable);
   else if(k=="icons")icons.HandlePage(b?C::IconsEnable:C::IconsDisable);
   else if(k=="bar"){auto v=bar.Preferences();v.enabled=b;bar.Apply(v);}
   else if(k=="minimize"){auto v=minimize.Preferences();v.enabled=b;minimize.Apply(v);}
   else if(k=="exit")PostMessageW(mainWindow,WM_COMMAND,2,0);
   else if(k=="hide")PostMessageW(mainWindow,WM_CLOSE,0,0);
   send(state());
 }
};


static NOTIFYICONDATAW trayIcon{};
static UINT trayReset=RegisterWindowMessageW(L"TaskbarCreated");
static void bounds(){
 if(controller){RECT r{};GetClientRect(mainWindow,&r);controller->put_Bounds(r);}
}
static void deliverPending(){
 if(!pageReady||!pendingSection)return;
 if(pendingSection==1)send({{"manageTools",true}});
 if(pendingSection==2)send({{"manageCare",true}});
 pendingSection=0;
}
static void releasePanel(){
 pageReady=false;
 if(controller)controller->Close();
 web.Reset();controller.Reset();
}
static void failed(){
 loading=false;releasePanel();
 if(!testing)MessageBoxW(mainWindow,L"无法载入设置面板，请检查 Microsoft Edge WebView2 运行环境。",L"霁雪",MB_ICONWARNING);
 if(testing)PostQuitMessage(3);else ShowWindow(mainWindow,SW_HIDE);
}
static void browser(){
 if(controller||loading||quitting)return;
 loading=true;
 HRESULT result=CreateCoreWebView2EnvironmentWithOptions(nullptr,(root/L"WebView2").c_str(),nullptr,
 Callback<ICoreWebView2CreateCoreWebView2EnvironmentCompletedHandler>([](HRESULT hr,ICoreWebView2Environment* env)->HRESULT{
   if(FAILED(hr)||!env){failed();return S_OK;}
   auto r=env->CreateCoreWebView2Controller(mainWindow,Callback<ICoreWebView2CreateCoreWebView2ControllerCompletedHandler>(
   [](HRESULT h,ICoreWebView2Controller* c)->HRESULT{
     if(FAILED(h)||!c){failed();return S_OK;}
     loading=false;controller=c;controller->put_IsVisible(testing||(IsWindowVisible(mainWindow)&&!IsIconic(mainWindow)));c->get_CoreWebView2(&web);if(!web){failed();return S_OK;}bounds();
     ComPtr<ICoreWebView2Settings> settings;web->get_Settings(&settings);
     settings->put_AreDefaultContextMenusEnabled(FALSE);settings->put_AreDevToolsEnabled(FALSE);
     settings->put_IsStatusBarEnabled(FALSE);settings->put_IsZoomControlEnabled(FALSE);
     EventRegistrationToken token{};
     web->add_NavigationStarting(Callback<ICoreWebView2NavigationStartingEventHandler>(
      [](ICoreWebView2*,ICoreWebView2NavigationStartingEventArgs* a)->HRESULT{
        LPWSTR u=nullptr;a->get_Uri(&u);if(testing)std::wofstream(root/L"flow.log",std::ios::app)<<L"nav "<<std::wstring(u?u:L"").substr(0,26)<<std::endl;
        if(!initialNav||!u||(wcscmp(u,L"about:blank")&&wcsncmp(u,L"data:text/html",14)))a->put_Cancel(TRUE);
        initialNav=false;CoTaskMemFree(u);return S_OK;
      }).Get(),&token);
     web->add_WebMessageReceived(Callback<ICoreWebView2WebMessageReceivedEventHandler>(
      [](ICoreWebView2*,ICoreWebView2WebMessageReceivedEventArgs* a)->HRESULT{
        LPWSTR raw=nullptr;a->get_WebMessageAsJson(&raw);
        if(raw&&wcslen(raw)<420000&&receive&&!quitting){
          try{auto data=json(raw);if(testing)std::ofstream(root/L"flow.log",std::ios::app)<<data.dump().substr(0,200)<<std::endl;receive(data);}
          catch(const std::exception& ex){if(testing)std::ofstream(root/L"flow.log",std::ios::app)<<ex.what()<<std::endl;send({{"error",true}});}
        }
        CoTaskMemFree(raw);return S_OK;
      }).Get(),&token);
     if(testing)web->add_NavigationCompleted(Callback<ICoreWebView2NavigationCompletedEventHandler>(
      [](ICoreWebView2*,ICoreWebView2NavigationCompletedEventArgs* a)->HRESULT{BOOL ok=FALSE;a->get_IsSuccess(&ok);std::ofstream(root/L"flow.log",std::ios::app)<<"navdone "<<ok<<std::endl;return S_OK;}).Get(),&token);
     initialNav=true;if(FAILED(web->NavigateToString(SettingsPage().c_str())))failed();
     return S_OK;
   }).Get());
   if(FAILED(r))failed();return S_OK;
 }).Get());
 if(FAILED(result))failed();
}
static void SwitchPerformanceMode() {
 if(testing||changingMode)return;
 const auto exe=bin/L"Yuki.exe";
 auto command=L"\""+exe.wstring()+L"\" "+(gameMode?L"--resume-mode ":L"--game-mode ")+std::to_wstring(GetCurrentProcessId());
 STARTUPINFOW startup{};startup.cb=sizeof(startup);
 startup.dwFlags=STARTF_USESHOWWINDOW;startup.wShowWindow=SW_HIDE;
 PROCESS_INFORMATION child{};
 if(!CreateProcessW(exe.c_str(),command.data(),nullptr,nullptr,FALSE,0,nullptr,bin.c_str(),&startup,&child)){
    MessageBoxW(mainWindow,L"切换失败，霁雪继续按当前模式运行。",L"霁雪",MB_ICONWARNING);
    return;
 }
 CloseHandle(child.hThread);CloseHandle(child.hProcess);
 changingMode=true;
 PostQuitMessage(0);
}
static LRESULT CALLBACK procedure(HWND w,UINT m,WPARAM a,LPARAM l){
 if(m==trayReset&&!testing){Shell_NotifyIconW(NIM_ADD,&trayIcon);return 0;}
 switch(m){
 case WM_SIZE:bounds();if(controller)controller->put_IsVisible(a!=SIZE_MINIMIZED&&IsWindowVisible(w));
  if(a==SIZE_RESTORED&&pageReady)changed();return 0;
 case WM_DPICHANGED:{auto r=reinterpret_cast<RECT*>(l);SetWindowPos(w,nullptr,r->left,r->top,r->right-r->left,r->bottom-r->top,SWP_NOZORDER);return 0;}
 case WM_GETMINMAXINFO:{auto p=reinterpret_cast<MINMAXINFO*>(l);p->ptMinTrackSize={700,515};return 0;}
 case WM_CLOSE:pendingSection=0;send({{"hideLibrary",true}});ShowWindow(w,SW_HIDE);
  if(controller)controller->put_IsVisible(FALSE);
  KillTimer(w,4);SetTimer(w,7,testing?30:7000,nullptr);return 0;
 case WM_ENDSESSION:if(a)PostQuitMessage(0);return 0;
 case WM_DESTROY:PostQuitMessage(0);return 0;
 case WM_APP+42:case Open:
  if(gameMode)return 0;
  if(m==Open&&(a==1||a==2))pendingSection=int(a);
  KillTimer(w,7);ShowWindow(w,SW_RESTORE);SetForegroundWindow(w);bounds();
  if(controller)controller->put_IsVisible(TRUE);else browser();
  if(pageReady&&publish){publish();deliverPending();}return 0;
 case Changed:if(pageReady&&IsWindowVisible(w)&&!IsIconic(w))SetTimer(w,4,90,nullptr);return 0;
 case WM_TIMER:
  if(a==3&&onIdle)onIdle();
  if(a==4){KillTimer(w,4);if(pageReady&&publish&&IsWindowVisible(w)&&!IsIconic(w))publish();}
  if(a==5)PostQuitMessage(5);
  if(a==6)PostQuitMessage(0);
  if(a==7&&!loading){
    KillTimer(w,7);
    if(!IsWindowVisible(w)){releasePanel();if(testing&&reopened)browser();}
  }
  return 0;
 case WM_COMMAND:if(LOWORD(a)==2)PostQuitMessage(0);else if(LOWORD(a)==1)show();
  else if(LOWORD(a)==3&&setHidden)setHidden(true);
  else if(LOWORD(a)==4&&setHidden)setHidden(false);
  else if(LOWORD(a)==5)SwitchPerformanceMode();
  return 0;
 case Tray:
   if(l==WM_LBUTTONUP)show();
   if(l==WM_RBUTTONUP){
     HMENU menu=CreatePopupMenu();
     if(!gameMode)AppendMenuW(menu,MF_STRING,1,L"打开霁雪");
     const int state=islandStatus?islandStatus():0;
     if(state)AppendMenuW(menu,MF_STRING,state==2?4:3,state==2?L"恢复灵动岛":L"暂时隐藏灵动岛");
     AppendMenuW(menu,MF_STRING,5,gameMode?L"退出高性能模式，恢复桌面组件":L"开启高性能模式");
     AppendMenuW(menu,MF_STRING,2,L"退出");
     POINT p{};GetCursorPos(&p);SetForegroundWindow(w);TrackPopupMenu(menu,TPM_RIGHTBUTTON,p.x,p.y,0,w,nullptr);DestroyMenu(menu);
   }return 0;
 }
 return DefWindowProcW(w,m,a,l);
}
int WINAPI WinMain(HINSTANCE instance,HINSTANCE,LPSTR args,int){
 SetCurrentProcessExplicitAppUserModelID(L"Yuki.Desktop.Settings");
 std::istringstream arguments(args);
 std::string launch;arguments>>launch;
 testing=launch=="--smoke";verifyDesktop=launch=="--verify";
 gameMode=launch=="--game-mode";
 const bool resuming=launch=="--resume-mode";
 if(gameMode||resuming){
    DWORD prior=0;
    if(!(arguments>>prior)||!prior||prior==GetCurrentProcessId())return 7;
    if(HANDLE process=OpenProcess(SYNCHRONIZE,FALSE,prior)){
       const auto ended=WaitForSingleObject(process,25000);
       CloseHandle(process);
       if(ended!=WAIT_OBJECT_0){
          MessageBoxW(nullptr,L"上一个霁雪进程尚未退出，暂时无法切换模式。",L"霁雪",MB_ICONWARNING);
          return 7;
       }
    }
 }
 SetProcessDpiAwarenessContext(DPI_AWARENESS_CONTEXT_PER_MONITOR_AWARE_V2);
 HANDLE unique=CreateMutexW(nullptr,FALSE,testing?L"Local\\ChengJingSmoke":L"Local\\LumeNativeShell1021");
 if(!unique)return 1;
 if(GetLastError()==ERROR_ALREADY_EXISTS){
    if(HWND w=FindWindowW(L"ChengJingSettings",nullptr))PostMessageW(w,Open,0,0);
    else MessageBoxW(nullptr,L"已有桌面组件正在运行，请先从托盘退出。",L"霁雪",MB_ICONINFORMATION);
    return 2;
 }
 if(FAILED(OleInitialize(nullptr)))return 1;
 wchar_t exe[32768]{};GetModuleFileNameW(nullptr,exe,32768);bin=fs::path(exe).parent_path();
 PWSTR appData=nullptr;if(FAILED(SHGetKnownFolderPath(FOLDERID_LocalAppData,0,nullptr,&appData)))return 1;
 root=testing?bin/L"SmokeProfile":fs::path(appData)/L"ChengJing";CoTaskMemFree(appData);
 std::error_code ec;fs::create_directories(root,ec);if(ec)return 1;
 WNDCLASSW wc{};wc.hInstance=instance;wc.lpszClassName=L"ChengJingSettings";wc.lpfnWndProc=procedure;
 wc.hCursor=LoadCursorW(nullptr,IDC_ARROW);wc.hIcon=LoadIconW(instance,MAKEINTRESOURCEW(101));
 if(!wc.hIcon)wc.hIcon=LoadIconW(nullptr,IDI_APPLICATION);
 wc.hbrBackground=static_cast<HBRUSH>(GetStockObject(BLACK_BRUSH));RegisterClassW(&wc);
 RECT work{};SystemParametersInfoW(SPI_GETWORKAREA,0,&work,0);int dpi=GetDpiForSystem();
 int width=std::min<int>(MulDiv(980,dpi,96),work.right-work.left);
 int height=std::min<int>(MulDiv(730,dpi,96),work.bottom-work.top);
 mainWindow=CreateWindowExW(0,wc.lpszClassName,L"Yuki",WS_OVERLAPPEDWINDOW|WS_CLIPCHILDREN,
  (work.right+work.left-width)/2,(work.bottom+work.top-height)/2,width,height,nullptr,nullptr,instance,nullptr);
 if(!mainWindow)return 1;
 // Give Explorer explicit per-window icons instead of relying on its cached executable icon.
 const UINT iconDpi=GetDpiForWindow(mainWindow);
 const auto loadFrameIcon=[&](int metric){
    const int size=GetSystemMetricsForDpi(metric,iconDpi);
    return static_cast<HICON>(LoadImageW(instance,MAKEINTRESOURCEW(101),IMAGE_ICON,size,size,LR_DEFAULTCOLOR));
 };
 struct FrameIcons {
    HICON large,compactIcon;
    ~FrameIcons(){if(large)DestroyIcon(large);if(compactIcon)DestroyIcon(compactIcon);}
 } frameIcons{loadFrameIcon(SM_CXICON),loadFrameIcon(SM_CXSMICON)};
 SendMessageW(mainWindow,WM_SETICON,ICON_BIG,reinterpret_cast<LPARAM>(frameIcons.large?frameIcons.large:wc.hIcon));
 SendMessageW(mainWindow,WM_SETICON,ICON_SMALL,reinterpret_cast<LPARAM>(frameIcons.compactIcon?frameIcons.compactIcon:wc.hIcon));
 TintSettingsFrame(true);
 if(!testing){
  trayIcon.cbSize=sizeof(trayIcon);trayIcon.hWnd=mainWindow;trayIcon.uID=1;trayIcon.uFlags=NIF_ICON|NIF_TIP|NIF_MESSAGE;
  trayIcon.uCallbackMessage=Tray;trayIcon.hIcon=wc.hIcon;wcscpy_s(trayIcon.szTip,L"霁雪 · 桌面设置");
  Shell_NotifyIconW(NIM_ADD,&trayIcon);
  if(gameMode){
      wcscpy_s(trayIcon.szTip,L"霁雪 · 高性能模式");
      Shell_NotifyIconW(NIM_MODIFY,&trayIcon);
  }
  if(!gameMode&&!resuming&&launch!="--tray")ShowWindow(mainWindow,SW_SHOW);
 }
 int code=0;
 if(gameMode){
    MSG msg{};
    while(GetMessageW(&msg,nullptr,0,0)>0){TranslateMessage(&msg);DispatchMessageW(&msg);}
    Shell_NotifyIconW(NIM_DELETE,&trayIcon);
    DestroyWindow(mainWindow);OleUninitialize();CloseHandle(unique);
    return int(msg.wParam);
 }
 {
   lume::platform::windows::desktop_level::Watcher levels;
   if(!testing)levels.Start(instance,false);
   bool first=!fs::exists(path("dock-preferences.json"));
   auto desktop=std::make_unique<Desktop>();auto& d=*desktop;
   if(testing){
     {
       DynamicIslandSession check(instance,islandOptions(d.media));
       if(!check.CheckLiteSchedule())return 37;
       auto historyOptions=islandOptions(d.media);
       historyOptions.preferencesPath=path("history-check.json");
       const auto historyPath=path("history-check-reminder-history.json");
       const auto historySample=R"({"version":1,"entries":[{"kind":"water","title":"test","body":"test","displayedAt":1797200000}]})";
       if(!d.files.Write(historyPath,historySample))return 41;
       {
          DynamicIslandSession history(instance,historyOptions);
          history.IslandPlus(R"({"op":"set","key":"clearHistoryOnStart","value":false})");
          if(J::parse(history.IslandPlus(R"({"op":"startup"})")).at("historyCount")!=1)return 42;
          if(J::parse(history.IslandPlus(R"({"op":"historyClear"})")).at("historyCount")!=0)return 43;
          history.IslandPlus(R"({"op":"set","key":"clearHistoryOnStart","value":true})");
       }
       if(!d.files.Write(historyPath,historySample))return 44;
       {
          DynamicIslandSession history(instance,historyOptions);
          if(J::parse(history.IslandPlus()).at("historyCount")!=1)return 45;
          if(J::parse(history.IslandPlus(R"({"op":"startup"})")).at("historyCount")!=0)return 46;
       }
       DynamicIslandSession afterClear(instance,historyOptions);
       if(J::parse(afterClear.IslandPlus()).at("historyCount")!=0)return 47;
       IslandWindow probeIsland(instance,[](dynamic_island::Action){});
       IslandDisplay config;
       config.material=IslandMaterial::Liquid;config.clockStyle=IslandClockStyle::Progress;
       config.expandedWidgets={dynamic_island::ExpandedWidget::Clock,dynamic_island::ExpandedWidget::System};
       auto fg=probeIsland.Preview(config,true,0);
       if(!fg.width||fg.pixels.pixels.empty())return 30;
       auto contrast=fg.pixels;
       for(size_t i=0;i<contrast.pixels.size();++i){
          auto& argb=contrast.pixels[i];auto inverse=255-(argb>>24);
          auto bg=((i%contrast.width)/29+(i/contrast.width)/26)%2?0xffffffu:0xf4b3c8u;
          for(int shift=0;shift<=16;shift+=8)argb+=(((bg>>shift)&255)*inverse/255)<<shift;
          argb|=0xff000000u;
       }
       if(!IslandPreviewRenderer::WritePng(contrast,(root/L"readability.png").wstring()))return 31;
       auto footerTools=std::make_shared<IslandToolsData>();
       footerTools->manage=[]{};
       probeIsland.SetToolsData(footerTools);
       for(int mode=0;mode<3;++mode){
          footerTools->prefs.paused=mode==1;
          const auto frame=probeIsland.Preview(config,true,0,IslandPage::Clipboard,mode==2);
          const auto file=root/(L"clipboard-footer-"+std::to_wstring(mode)+L".png");
          if(!frame.width||!IslandPreviewRenderer::WritePng(frame.pixels,file.wstring()))return 45;
       }
       probeIsland.ReleasePreview();
       widget::Preferences prefs{};prefs.enabled=true;prefs.locked=true;
       auto temporaryTools=std::make_shared<IslandToolsData>();
       temporaryTools->clipboardEnabled=false;
       probeIsland.SetToolsData(temporaryTools);config.material=IslandMaterial::None;
       if(!probeIsland.Start(prefs,config))return 38;
       if(!probeIsland.DropReady())return 39;
       probeIsland.Settle();
       const auto handle=probeIsland.Handle();
       const bool wasVisible=IsWindowVisible(handle)!=FALSE;
       probeIsland.SetTemporaryHide(true);probeIsland.Settle();
       if(!probeIsland.TemporarilyHidden()||IsWindowVisible(handle))return 46;
       if(wasVisible){
          if(!probeIsland.ShowNotice("test",L"测试提醒",L"",[]{}))return 48;
          probeIsland.Settle();
          if(!IsWindowVisible(handle)||!probeIsland.TemporarilyHidden())return 49;
          SendMessageW(handle,WM_TIMER,7,0);
          probeIsland.Settle();
          if(IsWindowVisible(handle)||!probeIsland.TemporarilyHidden())return 50;
          IslandNotification care{"demo-care",L"计时测试",L"测试",{},"water","water"};
          care.primary=L"完成";care.durationMs=1000;
          bool answered=false,chatShown=false;
          care.respond=[&](int){answered=true;};
          IslandNotification chat{"demo-chat",L"队列测试",L"测试",{},"qq","qq"};
          chat.shown=[&]{chatShown=true;};
          if(!probeIsland.ShowNotification(care))return 65;
          probeIsland.Settle();
          SendMessageW(handle,WM_MOUSEMOVE,0,MAKELPARAM(40,20));
          Sleep(1050);
          SendMessageW(handle,WM_TIMER,7,0);
          probeIsland.Settle();
          if(!IsWindowVisible(handle))return 66;
          SendMessageW(handle,WM_MOUSELEAVE,0,0);
          Sleep(1050);
          SendMessageW(handle,WM_TIMER,7,0);
          probeIsland.Settle();
          if(IsWindowVisible(handle))return 67;
          care.hold=true;
          if(!probeIsland.ShowNotification(care)||!probeIsland.ShowNotification(chat)||chatShown)return 68;
          probeIsland.Settle();
          Sleep(1050);
          SendMessageW(handle,WM_TIMER,7,0);
          if(chatShown)return 69;
          RECT rect{};GetClientRect(handle,&rect);
          const auto point=MAKELPARAM(rect.right/2,rect.bottom*2/3);
          SendMessageW(handle,WM_LBUTTONDOWN,MK_LBUTTON,point);
          SendMessageW(handle,WM_LBUTTONUP,0,point);
          if(!answered||!chatShown)return 70;
          probeIsland.ClearNotifications();
          probeIsland.Settle();

       }
       probeIsland.SetTemporaryHide(false);probeIsland.Settle();
       if(probeIsland.TemporarilyHidden()||!probeIsland.DropReady())return 47;
       if(wasVisible){
          probeIsland.Expand(true);
          probeIsland.Settle();
          auto clickTimer=[&](int x,int y,int width){
              RECT area{};
              GetClientRect(handle,&area);
              auto point=MAKELPARAM(x*area.right/width,y*area.right/width);
              SendMessageW(handle,WM_LBUTTONDOWN,MK_LBUTTON,point);
              SendMessageW(handle,WM_LBUTTONUP,0,point);
              probeIsland.Settle();
          };
          RECT panel{};
          GetClientRect(handle,&panel);
          auto logicalWidth=MulDiv(panel.right,96,GetDpiForWindow(handle));
          clickTimer(temporaryTools->stashEnabled?82:54,14,logicalWidth);
          if(probeIsland.Page()!=IslandPage::Timer)return 83;
          clickTimer(33,125,360);
          clickTimer(90,196,360);
          Sleep(1100);
          SendMessageW(handle,WM_TIMER,750,0);
          probeIsland.Settle();
          if(probeIsland.Expanded())return 84;
          GetClientRect(handle,&panel);
          if(panel.bottom*100<panel.right*20)return 85;
          probeIsland.ClearNotifications();
          probeIsland.Settle();
       }
       probeIsland.Stop();
       IslandClip source,roundTrip;source.text=L"霁雪 · drag 123";
       auto object=IslandDragObject(source);
       if(!object||IslandDrop::Choose(object.Get())!=CF_UNICODETEXT||
          !IslandDrop::Read(object.Get(),CF_UNICODETEXT,roundTrip)||roundTrip.text!=source.text)return 21;
       bool arrived=false;
       IslandDropRegistration reg;
       if(!reg.Attach(mainWindow,[&](int phase,UINT,IslandClip* clip){if(phase==2&&clip)arrived=clip->text==source.text;return true;}))return 22;
       reg.Detach();
       auto target=new IslandDrop;
       target->handle=[&](int phase,UINT,IslandClip* clip){if(phase==2&&clip)arrived=clip->text==source.text;return true;};
       DWORD effect=DROPEFFECT_COPY;
       target->DragEnter(object.Get(),0,{},&effect);
       target->Drop(object.Get(),0,{},&effect);target->Release();
       if(!arrived||effect!=DROPEFFECT_COPY)return 32;
       IslandClip sample;sample.kind=IslandClip::Kind::Image;sample.imageType=IslandClip::ImageType::Dib;
       BITMAPINFOHEADER bi{};bi.biSize=sizeof(bi);bi.biWidth=2;bi.biHeight=2;bi.biPlanes=1;bi.biBitCount=32;bi.biSizeImage=16;
       sample.image.resize(sizeof(bi)+16);memcpy(sample.image.data(),&bi,sizeof(bi));
       auto imageData=IslandDragObject(sample);
       IslandClip imported;
       if(!imageData||!IslandDrop::Read(imageData.Get(),IslandDrop::Choose(imageData.Get()),imported)||imported.imageWidth!=2)return 33;
       fs::path dragPath;
       auto dragData=IslandDragObject(sample,&dragPath);
       IslandClip imageFiles;
       if(!dragData||!IslandDrop::Read(dragData.Get(),CF_HDROP,imageFiles)||
          imageFiles.files.size()!=1||imageFiles.files[0]!=dragPath.wstring())return 48;
       const auto destination=root/L"image-drop-test";
       fs::create_directories(destination);
       ComPtr<IShellItem> folderItem;
       ComPtr<IDropTarget> folderTarget;
       if(FAILED(SHCreateItemFromParsingName(destination.c_str(),nullptr,IID_PPV_ARGS(&folderItem)))||
          FAILED(folderItem->BindToHandler(nullptr,BHID_SFUIObject,IID_PPV_ARGS(&folderTarget))))return 49;
       DWORD copyEffect=DROPEFFECT_COPY;
       if(FAILED(folderTarget->DragEnter(dragData.Get(),MK_LBUTTON,{},&copyEffect))||!copyEffect)return 50;
       copyEffect=DROPEFFECT_COPY;
       if(FAILED(folderTarget->Drop(dragData.Get(),0,{},&copyEffect))||!copyEffect)return 51;
       auto copied=destination/dragPath.filename();
       if(!fs::exists(copied))return 52;
       IslandClip png;
       png.kind=IslandClip::Kind::Image;
       png.imageType=IslandClip::ImageType::Png;
       {
          std::ifstream input(copied,std::ios::binary);
          png.image.assign(std::istreambuf_iterator<char>(input),std::istreambuf_iterator<char>());
       }
       if(!PrepareIslandImage(png)||png.imageWidth!=2||png.imageHeight!=2)return 53;
       fs::remove(copied);
       png.loadImage=[original=png.image]{return original;};
       png.image.clear();
       fs::path pngPath;
       auto pngObject=IslandDragObject(png,&pngPath);
       if(!pngObject||!IslandDrop::Read(pngObject.Get(),CF_DIBV5,imported))return 54;
       {
          std::ifstream input(pngPath,std::ios::binary);
          std::vector<unsigned char> bytes(std::istreambuf_iterator<char>(input),{});
          if(bytes!=png.ImageData())return 55;
       }
       fs::last_write_time(dragPath,fs::file_time_type::clock::now()-std::chrono::minutes(11));
       CleanIslandDragImages();
       if(fs::exists(dragPath)||!fs::exists(pngPath))return 56;
       fs::remove(pngPath);
       auto alphaDib=IslandPngDib(png.ImageData());
       if(alphaDib.size()!=sizeof(BITMAPV5HEADER)+16)return 57;
       alphaDib[sizeof(BITMAPV5HEADER)+3]=128;
       const auto alphaPath=ExportIslandDragImage(alphaDib,IslandClip::ImageType::DibV5);
       if(alphaPath.empty())return 58;
       std::vector<unsigned char> alphaPng;
       {
          std::ifstream input(alphaPath,std::ios::binary);
          alphaPng.assign(std::istreambuf_iterator<char>(input),std::istreambuf_iterator<char>());
       }
       fs::remove(alphaPath);
       const auto alphaResult=IslandPngDib(alphaPng);
       if(alphaResult.size()!=alphaDib.size()||alphaResult[sizeof(BITMAPV5HEADER)+3]!=128)return 59;
       Microsoft::WRL::ComPtr<IDataObject> fileData;
       if(FAILED(SHCreateDataObject(nullptr,0,nullptr,nullptr,IID_PPV_ARGS(fileData.GetAddressOf()))))return 34;
       auto fileFormat=IslandDrop::Format(CF_HDROP);const auto testPath=(root/L"readability.png").wstring();
       STGMEDIUM medium{};medium.tymed=TYMED_HGLOBAL;
       medium.hGlobal=GlobalAlloc(GMEM_MOVEABLE|GMEM_ZEROINIT,sizeof(DROPFILES)+(testPath.size()+2)*2);
       auto listing=static_cast<DROPFILES*>(GlobalLock(medium.hGlobal));listing->pFiles=sizeof(DROPFILES);listing->fWide=TRUE;
       memcpy(listing+1,testPath.data(),testPath.size()*2);GlobalUnlock(medium.hGlobal);
       if(FAILED(fileData->SetData(&fileFormat,&medium,TRUE)))return 35;
       IslandClip receivedFile;
       if(!IslandDrop::Read(fileData.Get(),IslandDrop::Choose(fileData.Get()),receivedFile)||receivedFile.files.size()!=1||receivedFile.files[0]!=testPath)return 36;
       auto plus=[&](J j){return J::parse(d.pill.IslandPlus(j.dump()));};
       auto test=plus({{"op","set"},{"key","shade"},{"value",36}});
       if(test.value("shade",0)!=36||test.value("feedback",-1)!=0)return 23;
       test=plus({{"op","set"},{"key","shade"},{"value",26}});
       if(test.value("panelShade",0)!=68)return 40;
       if(!plus({{"op","set"},{"key","duration"},{"value",16}}).contains("error"))return 61;
       if(!plus({{"op","set"},{"key","careDuration"},{"value",121}}).contains("error"))return 62;
       test=plus({{"op","set"},{"key","duration"},{"value",3}});
       test=plus({{"op","set"},{"key","careDuration"},{"value",120}});
       if(test.value("duration",0)!=3||test.value("careDuration",0)!=120)return 63;
       test=plus({{"op","set"},{"key","careDuration"},{"value",20}});
       if(!test.value("pauseOnHover",false)||test.value("holdCare",true))return 64;
       auto previous=test.value("cups",0);
       test=plus({{"op","water"}});
       if(test.value("cups",0)!=std::min(8,previous+1))return 24;
       test=plus({{"op","notices"},{"key","waterIntervalMinutes"},{"value",45}});
       if(test["notifications"]["preferences"]["waterIntervalMinutes"]!=45)return 25;
       test=plus({{"op","tools"},{"key","clipboardLimit"},{"value",50}});
       if(test["tools"]["preferences"]["clipboardLimit"]!=50)return 26;
       if(!plus({{"op","set"},{"key","ink"},{"value",100}}).contains("error"))return 27;
       IslandToolsData data;
       data.Remember(source);if(data.Remember(source)||!data.Favorite(data.history.front()->id))return 28;
       IslandClip another;another.text=L"new";data.Remember(another);data.ClearRecent();
       if(data.history.size()!=1||!data.history.front()->favorite||data.history.front()->text!=source.text)return 29;
     }
     d.timeWidget.Restore();
     d.timeWidget.HandlePage(C::ClockLargeDate,mainWindow);
     d.timeWidget.HandlePage(C::ClockEnable,mainWindow);
     if(!d.timeWidget.Running())return 11;
     d.act({{"action","iHover"},{"on",true}});
     d.act({{"action","iSize"},{"value",2}});
     d.act({{"action","iDay"},{"title","test"},{"date",25000},{"alert",true},{"cards",J::array({5,6})}});
     auto dayProbe=d.extraState();
     if(dayProbe["dayDate"]!=25000||dayProbe["dayTitle"]!="test"||dayProbe["cards"]!=J::array({5,6}))return 81;
     d.act({{"action","iCards"},{"cards",J::array({5,3,1})}});
     auto compactShot=[&](const wchar_t* name){
        auto response=d.pill.HandlePage(C::IslandPreviewCompact);
        if(response)std::ofstream(root/name)<<json(*response).dump();
        d.pill.HandlePage(C::IslandPreviewStop);
     };
     d.act({{"action","iLeft"},{"value",0}});
     d.act({{"action","iRight"},{"value",0}});
     d.act({{"action","iWidth"},{"value",100}});
     d.act({{"action","iFont"},{"value",18}});
     d.act({{"action","iMedia"},{"on",false}});
     auto empty=d.extraState()["islandState"];
     if(empty["leftWidget"]!=0||empty["rightWidget"]!=0||empty["compactWidth"]!=100||empty["compactFont"]!=18||empty["compactMedia"]!=false)return 14;
     {
        DynamicIslandSession reload(instance,islandOptions(d.media));
        if(reload.CountdownSettings().date!=25000||!reload.CountdownSettings().reminder)return 82;
        auto saved=json(reload.State());
        for(auto key:{"leftWidget","rightWidget","compactWidth","compactFont","compactMedia","expandedLayout"})
            if(saved[key]!=empty[key])return 15;
     }
     d.act({{"action","iLeft"},{"value",5}});
     compactShot(L"single.json");
     d.act({{"action","iRight"},{"value",4}});
     compactShot(L"narrow.json");
     d.act({{"action","iRight"},{"value",3}});
     d.act({{"action","iWidth"},{"value",120}});
     d.act({{"action","iFont"},{"value",13}});
     compactShot(L"compact.json");
     d.act({{"action","iSize"},{"value",1}});
     d.act({{"action","iFont"},{"value",14}});
     d.act({{"action","iRight"},{"value",10}});
     compactShot(L"year.json");
     d.act({{"action","iRight"},{"value",1}});
     compactShot(L"lunar.json");
     d.act({{"action","iLeft"},{"value",10}});
     d.act({{"action","iRight"},{"value",5}});
     compactShot(L"reverse.json");
     d.act({{"action","iLeft"},{"value",5}});
     d.act({{"action","iRight"},{"value",3}});
     d.act({{"action","iSize"},{"value",2}});
     d.act({{"action","iFont"},{"value",13}});
     d.act({{"action","iMedia"},{"on",true}});
     compactShot(L"media.json");
     auto probe=d.extraState();
     if(!probe["islandState"].value("hover",false)||probe["islandState"]["size"]!="large"||probe["cards"]!=J::array({5,3,1}))return 12;
   }
   if(!testing){
     if(verifyDesktop)SetEnvironmentVariableW(L"LUME_MATERIAL_DIAGNOSTIC_LOG",(root/L"material.log").c_str());
     d.start(resuming);
     if(std::string(args)=="--show-clock")d.act({{"action","clock"},{"on",true}});
     if(first){
        d.act({{"action","animation"},{"on",true}});d.act({{"action","duration"},{"value",260}});
        d.act({{"action","offset"},{"value",46}});d.act({{"action","tray"},{"on",false}});
        d.act({{"action","dock"},{"on",true}});
        d.act({{"action","island"},{"on",true}});
     }
     SetTimer(mainWindow,3,1300,nullptr);
     if(verifyDesktop)SetTimer(mainWindow,6,12000,nullptr);
   }else SetTimer(mainWindow,5,25000,nullptr);
   islandStatus=[&]{return d.pill.Running()?(d.pill.HasHiddenIsland()?2:1):0;};
   setHidden=[&](bool hide){d.pill.SetIslandsHidden(hide);};
   bool openIsland=std::string(args)=="--island";
   publish=[&]{send(d.state());};onIdle=[&]{d.tick();};
   receive=[&](J j){
      auto k=j.value("action","");
      if(k=="ready"){
        if(testing&&!reopened){reopened=true;PostMessageW(mainWindow,WM_CLOSE,0,0);return;}
        pageReady=true;
        auto s=d.state();s["init"]=true;if(d.options.contains("light"))s["light"]=d.options["light"];if(d.options.contains("modes"))s["modes"]=d.options["modes"];s["fresh"]=!fs::exists(path("glass-settings.json"));s["smoke"]=testing;s["openIsland"]=openIsland;openIsland=false;send(s);deliverPending();
      }else if(k=="islandReady"&&!testing&&std::string(args)=="--island"){
        auto status=J::parse(d.pill.IslandPlus());
        J report={{"tabs",j.value("tabs",0)},{"controls",j.value("controls",0)},{"island",d.pill.Running()},
          {"drag",status.value("dropReady",false)},{"clipboard",status.value("clipReady",false)},{"panelShade",status.value("panelShade",0)},{"feedback",status.value("feedback",-1)}};
        std::ofstream(root/L"island-check.json")<<report.dump();
      }else if(k=="tested"&&testing){
        auto s=d.state();std::ofstream(root/L"test.json")<<s.dump(2);
        int check=j.value("ok",false)&&s["glass"]["saved"]==true?0:6;
        ComPtr<IStream> stream;
        if(SUCCEEDED(SHCreateStreamOnFileEx((root/L"panel.png").c_str(),STGM_CREATE|STGM_WRITE|STGM_SHARE_EXCLUSIVE,FILE_ATTRIBUTE_NORMAL,TRUE,nullptr,&stream))){
           controller->put_IsVisible(TRUE);
           HRESULT captured=web->CapturePreview(COREWEBVIEW2_CAPTURE_PREVIEW_IMAGE_FORMAT_PNG,stream.Get(),
              Callback<ICoreWebView2CapturePreviewCompletedHandler>([stream,check](HRESULT result)->HRESULT{
                stream->Commit(STGC_DEFAULT);PostQuitMessage(FAILED(result)?44:check);return S_OK;}).Get());
           if(FAILED(captured))PostQuitMessage(43);
        }else PostQuitMessage(check);
      }else if(!testing||k=="glass"||k=="cache")d.act(j);
   };
   if(testing||IsWindowVisible(mainWindow))browser();
   MSG msg{};while(GetMessageW(&msg,nullptr,0,0)>0){TranslateMessage(&msg);DispatchMessageW(&msg);}
   if(verifyDesktop){auto report=d.state();auto dockReport=json(d.strip.State());
     for(auto item:{"layersVisible","visibleItems","missingIcons","running","material","materialStatus","error"})if(dockReport.contains(item))report[item]=dockReport[item];
     std::ofstream(root/L"desktop-check.json")<<report.dump(2);}
   code=int(msg.wParam);quitting=true;receive={};publish={};onIdle={};
   islandStatus={};setHidden={};releasePanel();
   if(!testing){Shell_NotifyIconW(NIM_DELETE,&trayIcon);d.stop(!changingMode);}else d.timeWidget.Shutdown();
 }
 DestroyWindow(mainWindow);OleUninitialize();CloseHandle(unique);return code;
}
