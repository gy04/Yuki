// Included inside DynamicIslandSession::Impl. Only the Lite host opts into this scheduler.
using PJ=nlohmann::json;
bool plusActive=false,quietNow=false;
PJ plus=PJ::object(),journal=PJ::object();
std::uint64_t previousTick=0,breakUntil=0;
struct Alarm {std::uint64_t elapsed=0,again=0,retry=0;bool pending=false;};
std::map<std::string,Alarm> alarms;
static PJ PlusDefaults(){
    return PJ{{"smart",true},{"panelShade",68},{"ink",0},{"shade",26},{"shadow",38},{"threshold",160},{"transition",200},
        {"feedback",0},{"paused",false},{"clearExit",false},{"drag",true},{"capacity",32},{"exclusions",""},
        {"clearHistoryOnStart",false},{"dot",true},{"sound",false},{"volume",40},{"tone",0},{"duration",3},{"careDuration",20},{"pauseOnHover",true},{"holdCare",false},{"quiet",false},{"quietStart",1320},{"quietEnd",480},
        {"waterFixed",false},{"standFixed",false},{"waterTimes","10:00,14:30,16:00"},{"standTimes","11:00,15:00,17:00"},{"allDay",false},{"start",540},{"end",1080},{"days",0},{"snooze",10},{"idle",5},{"rest",3},
        {"waterText","喝点水，休息一下"},{"standText","起来走走，舒展一下"},{"custom",PJ::array()}};
}
static std::vector<int> ClockTimes(const std::string& list){
    std::vector<int> times;
    for(std::size_t i=0;i<list.size();i+=6){
        if(i+5>list.size()||list[i+2]!=':'||(i+5<list.size()&&list[i+5]!=','))return {};
        for(int pos:{0,1,3,4})if(list[i+pos]<'0'||list[i+pos]>'9')return {};
        const int h=(list[i]-'0')*10+list[i+1]-'0',m=(list[i+3]-'0')*10+list[i+4]-'0';
        if(h>23||m>59||times.size()>=24)return {};
        times.push_back(h*60+m);
    }
    std::sort(times.begin(),times.end());
    return times;
}
static bool AllowedPlus(const std::string& key,const PJ& j){
    if(key=="waterTimes"||key=="standTimes")return j.is_string()&&!ClockTimes(j.get<std::string>()).empty();
    if(key=="custom"){
        if(!j.is_array()||j.size()>24)return false;
        for(const auto& r:j){
            if(!r.is_object()||!r.contains("label")||!r.at("label").is_string()||r.at("label").get<std::string>().empty()||r.at("label").get<std::string>().size()>200)return false;
            for(const auto& [name,high]:std::map<std::string,int>{{"id",2000000000},{"mode",2},{"minute",1439},{"interval",1440},{"days",3},{"color",4},{"date",99991231}}){
                auto it=r.find(name);
                if(it==r.end()||!it->is_number_integer()||*it<0||*it>high)return false;
            }
            for(const auto* opt:{"chime","icon"})if(r.contains(opt)&&(!r.at(opt).is_number_integer()||r.at(opt)<0||r.at(opt)>4))return false;
            if(r.at("interval")<1||!r.contains("enabled")||!r.at("enabled").is_boolean())return false;
        }
        return true;
    }
    static const std::map<std::string,std::pair<int,int>> limits{
        {"feedback",{0,2}},{"ink",{0,2}},{"panelShade",{25,90}},{"shade",{0,80}},{"shadow",{0,100}},{"threshold",{90,210}},{"transition",{0,600}},
        {"duration",{1,15}},{"careDuration",{5,120}},{"volume",{0,100}},{"tone",{0,2}},{"capacity",{1,32}},{"start",{0,1439}},{"end",{0,1439}},
        {"quietStart",{0,1439}},{"quietEnd",{0,1439}},{"days",{0,3}},{"snooze",{1,60}},{"idle",{1,60}},{"rest",{1,30}}};
    auto range=limits.find(key);
    if(range!=limits.end())return j.is_number_integer()&&j>=range->second.first&&j<=range->second.second;
    auto defaults=PlusDefaults();
    if(!defaults.contains(key))return false;
    return defaults[key].is_boolean()?j.is_boolean():j.is_string()&&j.get<std::string>().size()<512;
}
bool SavePlus(const char* suffix,const PJ& obj){
    const auto path=options.preferencesPath+suffix,bytes=obj.dump();
    return !options.preferencesPath.empty()&&bytes.size()<65536&&files.Write(path+".tmp",bytes)&&files.Rename(path+".tmp",path);
}
void ApplyPlus(){
    auto& c=tools->prefs;
    c.panelShade=plus.at("panelShade");c.smart=plus.at("smart");c.ink=plus.at("ink");c.shade=plus.at("shade");
    c.transition=plus.at("transition");c.threshold=plus.at("threshold");c.shadow=plus.at("shadow");
    c.copyDurationMs=1000u*plus.value("duration",3u);
    c.feedback=plus.at("feedback");c.paused=plus.at("paused");c.clearExit=plus.at("clearExit");c.drag=plus.at("drag");c.dot=plus.at("dot");
    c.capacity=plus.at("capacity");c.exclusions=text::Wide(plus.at("exclusions").get<std::string>());
}
void BeginPlus(){
    if(plusActive)return;
    plus=PlusDefaults();
    std::string raw;
    if(files.ReadBounded(options.preferencesPath+".plus",65536,raw)){
        const auto saved=PJ::parse(raw,nullptr,false);
        if(saved.is_object()){
            for(auto& row:saved.items())if(AllowedPlus(row.key(),row.value()))plus[row.key()]=row.value();
            if(saved.contains("duration")&&saved.at("duration").is_number_integer())
                plus["duration"]=std::clamp(saved.value("duration",3),1,15);
        }
    }
    if(files.ReadBounded(options.preferencesPath+".progress",65536,raw)){
        const auto saved=PJ::parse(raw,nullptr,false);
        if(saved.is_object()){
            PJ values=PJ::object();
            for(auto& row:saved.items())if(row.value().is_number_integer()){
                values[row.key()]=row.value();
                if(row.key()=="day"||row.key()=="cups"||row.key().rfind("clock.",0)==0||row.key().rfind("task",0)==0)journal[row.key()]=row.value();
            }
            RestoreTimers(values,Now(),WallMs());
        }
    }
    ApplyPlus();plusActive=true;
}
static bool During(int t,int a,int b){return a==b||(a<b?(t>=a&&t<b):(t>=a||t<b));}
static bool OnDay(int days,int weekday){return !days||(days==1&&weekday>=1&&weekday<=5)||(days==2&&(weekday==0||weekday==6))||(days==3&&weekday>=1&&weekday<=6);}
bool Quiet(int t)const{return plus.at("quiet").get<bool>()&&During(t,plus.at("quietStart"),plus.at("quietEnd"));}
void NewDay(std::int64_t day){
    if(journal.value("day",-1LL)==day)return;
    journal=PJ{{"day",day},{"cups",0}};
    for(auto& [key,a]:alarms){
        if(key.rfind("task",0)==0&&!a.again&&!a.elapsed)a.pending=false;
    }
}
void AnswerPlus(const std::string& key,int action){
    const auto tick=NotificationContext();NewDay(tick.localDay);
    auto& a=alarms[key];a={};
    if(action==1)a.again=tick.nowMs+plus.value("snooze",10)*60000ull;
    else if(action==0&&key=="water"){
        journal["cups"]=std::min(notificationPreferences.Snapshot().waterGoal,journal.value("cups",0)+1);

    }else if(action==0&&key=="stand")breakUntil=tick.nowMs+plus.value("rest",3)*60000ull;
    tools->restUntil=breakUntil;
    SaveTimers();Notify();
}
IslandNotification CareNotice(const std::string& key,const std::wstring& title,int color=0,bool demo=false){
    const auto water=key=="water",stand=key=="stand";
    const std::wstring heading=water?L"喝水提醒":stand?L"久坐提醒":L"自定义提醒";
    const std::wstring body=water?title+L"  ·  "+std::to_wstring(journal.value("cups",0))+L" / "+std::to_wstring(notificationPreferences.Snapshot().waterGoal):title;
    IslandNotification n{(demo?"demo-":"care-")+key+"-"+std::to_string(Now()),(demo?L"预览  ·  ":L"")+heading,body,{},water?"water":stand?"stand":"custom",key};
    n.primary=water?L"已喝水":stand?L"开始休息":L"完成";
    static const unsigned colors[]={0x8de9d2,0x92cfff,0xffca80,0xefadcd,0xbeb5fc};
    n.tone=colors[water?1:stand?0:std::clamp(color,0,4)];
    auto used=std::make_shared<bool>(false);
    n.respond=[this,key,demo,used](int action){
        if(!demo&&!stopped&&!std::exchange(*used,true))AnswerPlus(key,action);
    };
    return n;
}
static std::uint64_t WallMs(){
    return std::chrono::duration_cast<std::chrono::milliseconds>(
        std::chrono::system_clock::now().time_since_epoch()).count();
}
std::uint64_t lastCheckpoint=0;
PJ lastSaved;
void SaveTimers(){
    if(!plusActive)return;
    PJ state=journal;
    const auto now=Now();
    const auto wall=WallMs();
    for(const auto& [key,a]:alarms){
        if(a.elapsed)state["elapsed."+key]=a.elapsed;
        if(a.again)state["again."+key]=wall+(a.again>now?a.again-now:0);
        if(a.pending)state["pending."+key]=1;
    }
    if(breakUntil>now)state["restEnd"]=wall+breakUntil-now;
    if(state!=lastSaved&&SavePlus(".progress",state))lastSaved=state;
    lastCheckpoint=now;
}
void RestoreTimers(const PJ& saved,std::uint64_t now,std::uint64_t wall){
    const auto remaining=[&](const std::string& name){
        const auto end=saved.value(name,0ull);
        return end>wall&&end-wall<=3600000?end-wall:0ull;
    };
    auto read=[&](const std::string& key){
        auto& a=alarms[key];
        a.elapsed=std::min(86400000ull,saved.value("elapsed."+key,0ull));
        if(saved.contains("again."+key))a.again=now+remaining("again."+key);
        a.pending=saved.value("pending."+key,0)==1;
    };
    read("water");read("stand");
    for(const auto& task:plus.at("custom"))read("task"+std::to_string(task.value("id",0)));
    if(auto rest=remaining("restEnd"))breakUntil=now+rest;
    tools->restUntil=breakUntil;
}
bool InHours(int minute)const{
    return plus.value("allDay",false)||During(minute,plus.at("start"),plus.at("end"));
}
std::string PauseReason(const IslandReminderTick& tick,bool stand=false,bool custom=false)const{
    if(tick.locked)return "锁屏中";
    if(Quiet(tick.minuteOfDay))return "免打扰中";
    if(!custom){
        const int weekday=static_cast<int>((tick.localDay+4)%7);
        if(!OnDay(plus.at("days"),weekday))return "今天未安排提醒";
        if(!InHours(tick.minuteOfDay))return "当前不在提醒时段";
    }
    if(stand&&tick.idleMs>=plus.value("idle",5)*60000ull)return "电脑空闲，操作后继续";
    return {};
}
void PlusTick(const IslandReminderTick& tick,const IslandNotificationSettings& p){
    NewDay(tick.localDay);
    const auto delta=previousTick&&tick.nowMs>=previousTick?tick.nowMs-previousTick:0;
    previousTick=tick.nowMs;
    const auto dt=delta<=60000?delta:0;
    const int weekday=static_cast<int>((tick.localDay+4)%7);
    const bool quiet=Quiet(tick.minuteOfDay);
    auto schedule=[&](const std::string& key,bool enabled,int minutes,bool paused,bool fixedDue,auto makeNotice){
        auto& a=alarms[key];
        if(!enabled){a={};return;}
        if(fixedDue&&!a.pending&&!a.again){a.pending=true;SaveTimers();}
        if(paused)return;
        if(!a.pending){
            if(a.again){
                if(tick.nowMs<a.again)return;
            }else{
                if(!minutes)return;
                a.elapsed+=dt;
                if(a.elapsed<minutes*60000ull)return;
            }
            a.pending=true;
            SaveTimers();
        }
        if(tick.nowMs<a.retry)return;
        a.retry=tick.nowMs+5000;
        auto notice=makeNotice();
        // Busy windows must decline instead of accepting into their expiring queue.
        notice.requireImmediate=true;
        notice.shown=[this,key,minutes]{
            alarms[key]={};
            if(!minutes)journal[key]=1;
            SaveTimers();
        };
        if(plusActive)PresentNotification(std::move(notice));
        else QueueNotification(std::move(notice));
    };
    auto care=[&](const std::string& key,bool enabled,int interval){
        const bool fixed=plus.value(key+"Fixed",false);
        const auto marker="clock."+key;
        bool due=false;
        if(fixed&&enabled&&OnDay(plus.at("days"),weekday)){
            const auto times=ClockTimes(plus.value(key+"Times",""));
            due=std::binary_search(times.begin(),times.end(),tick.minuteOfDay)
                &&journal.value(marker,-1)!=tick.minuteOfDay;
            if(due)journal[marker]=tick.minuteOfDay;
        }
        const auto reason=PauseReason(tick,key=="stand"&&!fixed,fixed);
        schedule(key,enabled,fixed?0:interval,!reason.empty(),due,[&]{
            return CareNotice(key,text::Wide(plus.value(key+"Text","")));
        });
    };
    care("water",p.waterEnabled&&journal.value("cups",0)<p.waterGoal,p.waterIntervalMinutes);
    care("stand",p.standEnabled&&!breakUntil,p.standIntervalMinutes);
    if(breakUntil&&tick.nowMs>=breakUntil){
        if(!quiet&&!tick.locked&&tick.nowMs-breakUntil<60000&&p.standEnabled)
            QueueNotification({"rest-done-"+std::to_string(tick.nowMs),L"休息结束",L"本次休息已完成",{},"stand"});
        breakUntil=0;tools->restUntil=0;SaveTimers();Notify();
    }
    SYSTEMTIME time{};GetLocalTime(&time);
    const int date=time.wYear*10000+time.wMonth*100+time.wDay;
    for(const auto& row:plus.at("custom")){
        const auto key="task"+std::to_string(row.at("id").get<int>());
        const int mode=row.at("mode");
        const bool day=OnDay(row.at("days"),weekday)&&(mode!=2||row.at("date")==date);
        const bool due=day&&mode!=1&&row.at("minute")==tick.minuteOfDay&&!journal.contains(key);
        schedule(key,row.value("enabled",false),mode==1?row.value("interval",0):0,
            quiet||tick.locked||(!day&&!alarms[key].again),due,[&]{
                auto notice=CareNotice(key,text::Wide(row.value("label","")),row.value("color",0));
                const wchar_t* symbols[]={L"◇",L"☀",L"☆",L"✓",L"♫"};
                notice.title=std::wstring(symbols[std::clamp(row.value("icon",0),0,4)])+L"  自定义提醒";
                return notice;
            });
    }
    if(tick.nowMs-lastCheckpoint>=30000)SaveTimers();
}
PJ TimerState(const IslandReminderTick& tick){
    PJ status=PJ::object();
    const auto p=notificationPreferences.Snapshot();
    auto describe=[&](const std::string& key,bool enabled,int minutes,std::string reason){
        const auto& a=alarms[key];
        if(!enabled)reason="已关闭";
        else if(!prefs.enabled)reason="灵动岛已关闭";
        else if(reason.empty()&&a.pending)reason="已到期，等待显示并自动重试";
        auto left=minutes*60000ull;
        left=left>a.elapsed?left-a.elapsed:0;
        if(a.again)left=a.again>tick.nowMs?a.again-tick.nowMs:0;
        status[key]={{"reason",reason},{"seconds",(left+999)/1000},{"snooze",a.again!=0}};
    };
    for(const std::string key:{"water","stand"}){
        const bool water=key=="water",fixed=plus.value(key+"Fixed",false);
        auto reason=PauseReason(tick,!water&&!fixed,fixed);
        if(water&&journal.value("cups",0)>=p.waterGoal)reason="今日目标已完成";
        describe(key,water?p.waterEnabled:p.standEnabled,water?p.waterIntervalMinutes:p.standIntervalMinutes,reason);
        if(fixed&&!alarms[key].again){
            int next=8*1440;
            for(int offset=0;offset<=7;++offset){
                if(!OnDay(plus.at("days"),static_cast<int>((tick.localDay+4+offset)%7)))continue;
                for(int m:ClockTimes(plus.value(key+"Times",""))){
                    int distance=offset*1440+m-tick.minuteOfDay;
                    if(distance>0)next=std::min(next,distance);
                }
            }
            status[key]["seconds"]=next*60-tick.secondOfMinute;
        }
    }
    for(const auto& row:plus.at("custom")){
        const auto key="task"+std::to_string(row.value("id",0));
        const bool interval=row.value("mode",0)==1;
        auto reason=PauseReason(tick,false,true);
        if(!alarms[key].again&&!OnDay(row.at("days"),static_cast<int>((tick.localDay+4)%7)))reason="今天未安排";
        if(!interval&&journal.contains(key)&&!alarms[key].again)reason="今日已提醒";
        describe(key,row.value("enabled",false),interval?row.value("interval",0):0,reason);
        if(!interval&&!alarms[key].again&&!alarms[key].pending&&reason.empty()){
            std::int64_t offset=0;
            const int minute=row.value("minute",0);
            if(row.value("mode",0)==2){
                const int date=row.value("date",0);
                offset=calendar::DaysSinceUnixEpoch({date/10000,date/100%100,date%100})-tick.localDay;
            }else if(minute<tick.minuteOfDay){
                offset=1;
                while(offset<7&&!OnDay(row.at("days"),static_cast<int>((tick.localDay+4+offset)%7)))++offset;
            }
            const auto seconds=(offset*1440LL+minute-tick.minuteOfDay)*60-tick.secondOfMinute;
            if(seconds<0)status[key]["reason"]="已过提醒时间";
            else status[key]["seconds"]=seconds;
        }
    }
    return status;
}
bool ScheduleCheck(){
    if(plusActive||window.Handle()||notificationsEnabled)return false;
    plus=PlusDefaults();IslandReminderTick t{};t.localDay=20800;t.minuteOfDay=1200;t.nowMs=1;
    IslandNotificationSettings p{};p.waterEnabled=true;p.waterIntervalMinutes=15;
    p.standEnabled=true;p.standIntervalMinutes=15;
    PlusTick(t,p);
    auto run=[&](int seconds){for(int i=0;i<seconds;i++){t.nowMs+=1000;PlusTick(t,p);}};
    run(901);if(!pendingNotifications.empty())return false;
    plus["allDay"]=true;t.idleMs=400000;
    run(899);if(!pendingNotifications.empty()||alarms["stand"].elapsed)return false;
    run(1);if(pendingNotifications.size()!=1||!alarms["water"].pending)return false;
    pendingNotifications.clear();run(125);
    if(pendingNotifications.size()!=1||alarms["water"].elapsed!=900000)return false;
    pendingNotifications.front().notice.shown();pendingNotifications.clear();
    if(alarms["water"].pending||alarms["water"].elapsed)return false;
    RestoreTimers(PJ{{"elapsed.stand",899000},{"elapsed.water",10000}},t.nowMs,WallMs());
    t.idleMs=0;run(1);
    if(pendingNotifications.size()!=1||pendingNotifications.front().notice.icon!="stand")return false;
    pendingNotifications.clear();p.standEnabled=false;
    plus["custom"]=PJ::array({PJ{{"id",12},{"mode",1},{"days",0},{"interval",1},{"enabled",true},{"label","test"},{"date",0},{"minute",0},{"color",0}}});
    run(60);if(pendingNotifications.size()!=1||pendingNotifications.front().notice.icon!="custom")return false;
    pendingNotifications.clear();t.locked=true;run(65);
    if(!pendingNotifications.empty())return false;
    t.locked=false;t.idleMs=900000;t.minuteOfDay=870;
    plus["custom"]=PJ::array();plus["waterFixed"]=true;
    run(1);if(pendingNotifications.size()!=1||pendingNotifications.front().notice.icon!="water")return false;
    pendingNotifications.front().notice.shown();pendingNotifications.clear();
    run(10);
    if(!pendingNotifications.empty())return false;
    plus["custom"]=PJ::array({PJ{{"id",13},{"mode",0},{"days",0},{"enabled",true},{"label","fixed"},{"minute",871}}});
    t.minuteOfDay=871;t.locked=true;run(61);
    if(!pendingNotifications.empty()||!alarms["task13"].pending)return false;
    t.minuteOfDay=872;t.locked=false;run(6);
    if(pendingNotifications.size()!=1||pendingNotifications.front().notice.icon!="custom")return false;
    pendingNotifications.front().notice.shown();pendingNotifications.clear();
    run(6);
    return pendingNotifications.empty()&&During(15,1320,480)&&!During(750,1320,480);
}
PJ PlusAction(const PJ& j){
    BeginPlus();
    const std::string op=j.value("op","state"),key=j.value("key","");
    const auto failure=[](const char* reason){return PJ{{"error",reason}};};
    if(op=="startup"){
        if(plus.value("clearHistoryOnStart",false)&&!reminderHistory.empty()&&!ClearReminderHistory())return failure("save");
    }else if(op=="set"){
        const auto& value=j.at("value");
        if(!AllowedPlus(key,value))return failure("invalid");
        auto next=plus;next[key]=value;
        const auto previous=plus;
        if(!SavePlus(".plus",next))return failure("save");
        plus=std::move(next);ApplyPlus();
        for(const std::string name:{"water","stand"})if(key==name+"Fixed"||key==name+"Times"){
            alarms.erase(name);journal.erase("clock."+name);
        }
        if(key=="quiet"||key=="quietStart"||key=="quietEnd"||key=="custom")ClearNotifications();
        if(key=="custom"){
            for(const auto& old:previous.at("custom")){
                if(std::find(value.begin(),value.end(),old)!=value.end())continue;
                const auto id="task"+std::to_string(old.value("id",0));
                alarms.erase(id);journal.erase(id);
            }
        }
        SaveTimers();
        EachWindow([](auto& target){if(target.Handle())target.RefreshTools();});
    }else if(op=="notices"||op=="tools"){
        PJ cmd{{"version",1},{"action","set"},{"scope",op=="tools"?"island-tools":"island-notifications"},{"key",key},{"value",j.at("value")}};
        const auto input=text::Wide(cmd.dump());
        const auto response=op=="tools"?HandleTools(input):HandleNotifications(input);
        if(!response||!PJ::parse(*response).value("saved",false))return failure("save");
        if(key=="waterEnabled"&&!j.at("value").get<bool>())alarms.erase("water");
        if(key=="standEnabled"&&!j.at("value").get<bool>()){alarms.erase("stand");breakUntil=0;tools->restUntil=0;}
        SaveTimers();
    }else if(op=="preview"){
        if(!prefs.enabled)return failure("disabled");
        const bool qq=key=="qq";
        auto n=key=="qq"||key=="wechat"?
            IslandNotification{"demo-"+key,qq?L"预览  ·  QQ":L"预览  ·  微信",L"收到一条模拟消息",{},key,"demo"}:
            CareNotice(key,text::Wide(plus.value(key=="water"?"waterText":"standText","")),0,true);
        if(!PresentNotification(std::move(n)))return failure("blocked");
    }else if(op=="soundTest"){
        Chime(plus.value("tone",0),plus.value("volume",40));
    }else if(op=="water"){
        AnswerPlus("water",0);
    }else if(op=="historyClear"){
        if(!ClearReminderHistory())return failure("save");
    }else if(op=="library"){
        return PJ::parse(ToolsState());
    }else if(op=="clear"||op=="favorite"||op=="copy"||op=="remove"||op=="edit"||op=="prune"||op=="stashClear"){
        if(op=="clear")tools->ClearRecent();
        else if(op=="stashClear"){tools->files.clear();tools->Changed();}
        else if(op=="prune"){
            auto& paths=tools->files;
            paths.erase(std::remove_if(paths.begin(),paths.end(),[](auto& path){
                if(GetFileAttributesW(path.c_str())!=INVALID_FILE_ATTRIBUTES)return false;
                const auto err=GetLastError();return err==ERROR_FILE_NOT_FOUND||err==ERROR_PATH_NOT_FOUND;
            }),paths.end());tools->Changed();
        }else{
            auto id=std::stoull(key);auto clip=tools->FindClip(id);if(!clip)return failure("gone");
            if(op=="favorite")tools->Favorite(id);
            else if(op=="copy"){
                auto owner=window.Handle();if(!owner||!WriteIslandClipboard(owner,*clip))return failure("copy");
                tools->selfCopySequence=GetClipboardSequenceNumber();
            }else if(op=="edit"){
                auto val=text::Wide(j.at("value").get<std::string>());
                if(clip->kind!=IslandClip::Kind::Text||val.empty()||val.size()>IslandTextLimit||val.find(L'\0')!=std::wstring::npos)return failure("invalid");
                auto updated=std::make_shared<IslandClip>(*clip);updated->text=val;
                for(auto& entry:tools->history)if(entry->id==id)entry=updated;
                tools->Changed();
            }else tools->RemoveClip(id);
        }
        EachWindow([](auto& target){if(target.Handle())target.RefreshTools();});
        if(op!="prune"&&op!="stashClear")return PJ::parse(ToolsState());
    }else if(op=="auth"){
        if(!notificationReceiver.RequestAccess())return failure("identity");
    }
    const auto t=NotificationContext();NewDay(t.localDay);
    if(op=="timers")return PJ{{"timers",TimerState(t)},{"cups",journal.value("cups",0)},{"restLeft",breakUntil>t.nowMs?(breakUntil-t.nowMs+999)/1000:0ull}};
    auto result=plus;
    result["timers"]=TimerState(t);
    result["cups"]=journal.value("cups",0);
    result["restLeft"]=breakUntil>t.nowMs?(breakUntil-t.nowMs+999)/1000:0ull;
    result["notifications"]=PJ::parse(NotificationsState());
    result["tools"]=PJ::parse(ToolsState("snapshot",false,false));
    result["libraryCount"]=tools->history.size();
    result["historyCount"]=reminderHistory.size();
    result["dropReady"]=window.DropReady();result["clipReady"]=window.ClipboardReady();
    return result;
}

