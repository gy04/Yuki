#define AppVersion "1.5.1"
[Setup]
AppId={{79A81830-68E9-442B-BEB5-702647E59145}
AppName=Yuki
AppVersion={#AppVersion}
AppPublisher=霁雪 · Yuki
DefaultDirName={localappdata}\Programs\Yuki
DefaultGroupName=Yuki
DisableProgramGroupPage=yes
DisableDirPage=no
DisableWelcomePage=no
PrivilegesRequired=lowest
MinVersion=10.0.19041
ArchitecturesAllowed=x64os
ArchitecturesInstallIn64BitMode=x64os
OutputDir={#ReleaseDir}
OutputBaseFilename=Yuki-{#AppVersion}-Setup-x64
SetupIconFile=chengjing.ico
UninstallDisplayIcon={app}\Yuki.exe
Compression=lzma2/normal
SolidCompression=yes
WizardStyle=modern
WizardImageFile=welcome.bmp
WizardSmallImageFile=badge.bmp
CloseApplications=yes
CloseApplicationsFilter=Yuki*.exe,YukiGlass.dll,LumeLite.exe,LumeGlass.dll,LumeIconHost.exe,LumeMinimizeHost*.exe,LumeMinimizeHook*.dll
RestartApplications=no
VersionInfoVersion={#AppVersion}
VersionInfoProductName=Yuki
VersionInfoDescription=Yuki Desktop Setup
[Languages]
Name: "chinesesimp"; MessagesFile: "..\packaging\installer-languages\ChineseSimplified.isl"
[Messages]
WelcomeLabel1=欢迎安装霁雪 · Yuki
WelcomeLabel2=Yuki 是一款以液态玻璃为设计语言的 Windows 桌面美化工具，无需登录。%n%n• 调节玻璃折射、模糊和透明效果%n• 在灵动岛控制媒体、查看通知、管理剪贴板与暂存文件%n• 使用程序坞、时钟和日历整理桌面%n• 设置喝水、久坐和自定义定时提醒%n• 玩游戏时可从托盘开启高性能模式%n%n从澄境 1.4.7 升级时，请保留原安装路径。%n安装程序会沿用当前账户的个人设置。
[Tasks]
Name: "desktopicon"; Description: "创建桌面快捷方式"; Flags: unchecked
Name: "autostart"; Description: "登录 Windows 后启动 Yuki（仅托盘）"; Flags: unchecked
Name: "source"; Description: "保存对应源码压缩包（可选，约 50 MB）"; Flags: unchecked
[Files]
Source: "{#PayloadDir}\*"; DestDir: "{app}"; Flags: ignoreversion recursesubdirs createallsubdirs
Source: "{#CompanionSource}"; DestDir: "{app}\源码"; Flags: ignoreversion nocompression; Tasks: source
Source: "{#WebViewInstaller}"; DestName: "MicrosoftEdgeWebView2Setup.exe"; Flags: dontcopy
[Icons]
Name: "{autoprograms}\Yuki"; Filename: "{app}\Yuki.exe"; WorkingDir: "{app}"; AppUserModelID: "Yuki.Desktop.Settings"
Name: "{autodesktop}\Yuki"; Filename: "{app}\Yuki.exe"; WorkingDir: "{app}"; Tasks: desktopicon; AppUserModelID: "Yuki.Desktop.Settings"
[Registry]
Root: HKCU; Subkey: "Software\Microsoft\Windows\CurrentVersion\Run"; ValueType: string; ValueName: "ChengJingInstalled"; ValueData: """{app}\Yuki.exe"" --tray"; Flags: uninsdeletevalue; Tasks: autostart
Root: HKCU; Subkey: "Software\Microsoft\Windows\CurrentVersion\Run"; ValueType: none; ValueName: "ChengJingInstalled"; Flags: deletevalue uninsdeletevalue; Tasks: not autostart
[Run]
Filename: "{app}\Yuki.exe"; WorkingDir: "{app}"; Description: "打开 Yuki 设置"; Flags: nowait postinstall skipifsilent
[Code]
const
  RunPath = 'Software\Microsoft\Windows\CurrentVersion\Run';
  PreviousKey = 'Software\Microsoft\Windows\CurrentVersion\Uninstall\{79A81830-68E9-442B-BEB5-702647E59145}_is1';
procedure InitializeWizard;
var
  Prior, Cmd, Selected: String;
begin
  WizardForm.WelcomePage.Color := $FFF6EB;
  WizardForm.WelcomeLabel1.Font.Color := $532B10;
  WizardForm.WelcomeLabel2.Font.Color := $633D21;
  if RegQueryStringValue(HKCU, PreviousKey, 'InstallLocation', Prior) then begin
    Prior := AddBackslash(Prior);
    if FileExists(Prior+'LumeLite.exe') or FileExists(Prior+'Yuki.exe') then begin
      Selected := '!desktopicon,!autostart,!source';
      if FileExists(ExpandConstant('{autodesktop}\澄境.lnk')) or FileExists(ExpandConstant('{autodesktop}\Yuki.lnk')) then
        Selected := 'desktopicon,!autostart,!source';
      if RegQueryStringValue(HKCU, RunPath, 'ChengJingInstalled', Cmd) and (Pos(Lowercase(Prior),Lowercase(Cmd))>0) then
        StringChangeEx(Selected,'!autostart','autostart',True);
      WizardSelectTasks(Selected);
      WizardForm.DirEdit.ReadOnly := True;
      WizardForm.DirBrowseButton.Enabled := False;
    end;
  end;
end;
procedure RetireFile(Relative, Expected: String);
var Path: String;
begin
  Path := ExpandConstant('{app}\')+Relative;
  if FileExists(Path) and (CompareText(GetSHA256OfFile(Path),Expected)=0) then
    if not DeleteFile(Path) then RestartReplace(Path,'');
end;
procedure CurStepChanged(Step: TSetupStep);
begin
  if (Step=ssPostInstall) and FileExists(ExpandConstant('{app}\LumeLite.exe')) then begin
    DeleteFile(ExpandConstant('{autodesktop}\澄境.lnk'));
    DeleteFile(ExpandConstant('{autoprograms}\澄境.lnk'));
    DeleteFile(ExpandConstant('{autoprograms}\澄境（源码）.lnk'));
    RetireFile('licenses\allura-OFL.txt', 'C8CB4C94A558B6CB82AC5DC981A73A0B8AEE35A5C52C8A7832FC0280C289AD49');
    RetireFile('licenses\dr-flac-LICENSE.txt', 'A13603628866863F196C0201891A6DCC8062481E83B5D686F34CF9E45CEEC899');
    RetireFile('licenses\dr-flac-SOURCES.md', 'D80F518826D7C74D1F3C1A9B6686AF9077610EBE2CEA5E3CA1AB7759E9FCA71B');
    RetireFile('licenses\lunar-javascript-LICENSE.txt', '42B559A84807D17AB4CDC4807D68CFA9FCDBFB65383536F835662A54B19F6333');
    RetireFile('licenses\lunar-javascript-SOURCES.md', 'CD4E14AA29772B806658A37904434282B06497E9AFCF7854E215F6640FD3815D');
    RetireFile('licenses\nlohmann-json-LICENSE.txt', '90D019C7D57E14CB84E45F3BCA6C345A42CA3F6B15DDE91BE0CC62577BBFDEDE');
    RetireFile('licenses\nlohmann-json-SOURCES.md', '9016C9EDD614C6F4B451E365DAC7F8F9A575744F738C1BAC7621EF89E7288393');
    RetireFile('licenses\opencc-data-LICENSE.txt', 'D4D265B6EF2CFD0FB645ACEE9D9092103D5FADBDAE887EB87C58A5D9B0780E19');
    RetireFile('licenses\opencc-data-SOURCES.md', 'A8EDAE51FE78EDEB65CE4E375B89CF573E1C0B3055A9E1148C4C5ADC1F3AD37D');
    RetireFile('licenses\opencc-js-LICENSE.txt', '034BA71A169F194945B57A8F494F3B2CFA32DD77C98EF3DB466CFC7EB51F3DED');
    RetireFile('licenses\opencc-js-THIRD_PARTY_LICENSES.md', '3173C2C91BC80A93AFA62FB40EA14D7EADB206350106446167901C6472515C6D');
    RetireFile('licenses\quicksand-OFL.txt', '14D28541780D90F6577BB7ABCC6F005BF6969614294E75C82ABB8758A696AD46');
    RetireFile('使用说明.txt', '96149B1DAC0B4C6EF62143DA51F26F090A374F9A4332ABEBD4134153B1ADD4EA');
RetireFile('LICENSE', 'E0EEDBA615D5CD1B986AFB6C5B3A4B1AE33713E7E9DC74D19DAEC5E3221F9D2E');
RetireFile('LumeGlass.dll', 'D2EDC4424389D79636D40F71F4FD335FD23CCDAEDCFC3B6BCAC774B45DC7C2CB');
RetireFile('LumeGlass.NOTICE', 'B3851700BB684CCF51E501B5C922055C69B3DBE1873C2085EE594BB4566339A0');
RetireFile('LumeIconHost.exe', 'E52171FCF495FF082EB32344918878FDAB9791040B2B29625C44D8A2713B6440');
RetireFile('LumeLite.exe', 'C5B474930721E2EDDAFA27B97AA11816849B1708F9E80426EE16D5B07EEB62C3');
RetireFile('LumeMinimize.NOTICE.md', '5315F157DFAA7FC550FD0A9FF33009EEB9C17A437C3BD5161DD74C8193FC5EE3');
RetireFile('LumeMinimize.SOURCES.md', 'B8364003BC2F5FE9DF0507EDEE6EFDDA31A6C9715AEE68C1161A42493BE405EF');
RetireFile('LumeMinimizeHost32.exe', '205121E3F5D5272940A1AB0C48DC7FEE33ADC297F7F1DA7E9B04215854D0B9E8');
RetireFile('LumeMinimizeHost64.exe', 'E39003F3B5247483D49FAD7C5564BC5BB9F7587F753599B361BECDE2003FF77B');
RetireFile('THIRD-PARTY.md', '8C0F3862195EA14105448E9F03F832C60888E655A3516479A43141CC4AEA29B9');
RetireFile('WebView2-LICENSE.txt', '0AF8F1B807512AAE39C2AC1AA4D0CAE65CABECB6FD554B8439A5162A0D6ECA55');
RetireFile('WebView2-NOTICE.txt', '106423785C5B7EBA0A8E61D1837F2132E9C828E20AD530F565D981C1DF60DD90');
RetireFile('WidgetUI-LICENSE.txt', '189B1AF95D661151E054CEA10C91B3D754E4DE4D3FECFB074C1FB29476F7167B');
RetireFile('WidgetUI-SOURCES.md', '0CE3B6A26F6D5964901F34B59903ACCA0AE2309D4D1A638E6C0227552594FDE0');
RetireFile('taskbar-runtime\FRAMEWORKS-SOURCES.md', '17330F0A829C236F1AA32A0AA6C3A80A63CCA5FB6089F6202E23E7AE667D46EA');
RetireFile('taskbar-runtime\LICENSE.md', '5C30B33202453DFA813E7660EACF015487A06D34248FE04932E0E41CEE5A932A');
RetireFile('taskbar-runtime\lume-taskbar-core.patch', '1187E36628323315C1684DAE4601A0983A4063E4AADD15417BEFCBA25BA22869');
RetireFile('taskbar-runtime\MSVC-RUNTIME-DEPENDENCIES.json', '392DBF56D5091F9B424B5EB423A069E5EF671E4CA8A3832BA6DD733FCFEAFE3F');
RetireFile('taskbar-runtime\MSVC-RUNTIME-LICENSE.docx', 'F1E3D56CEB2AD68AAE0711B910375009E651AC5530FA0760F0DEA6E81E54FAE1');
RetireFile('taskbar-runtime\MSVC-RUNTIME-SOURCES.md', '5F9C4DF5CBA1555FF80F920879D2F4E41F0D316D6F7B54786B306C7FCA9821EE');
RetireFile('taskbar-runtime\NOTICE.md', '7642DC60C7104ACCF5CC17B4D1D79430D0145CCCD2753914F7BA7390AFED3CFA');
RetireFile('taskbar-runtime\SOURCE.md', '56DBFE8762A41D0424BB07AC3F63ED39CE5092D538DF5EBFE6CBC1599BCEDB5F');
RetireFile('taskbar-runtime\WINUI-LICENSE.txt', '394500B97C5F2F7CBB18FD9AA3A9BCC4E11F48B6423AA1E48F3E9C1BBE4A9FEA');
RetireFile('taskbar-runtime\arm64\LumeTaskbarCore.exe', '6E679E79B9132C679CA9970FAABF48D2146BB92DA579D0B07662C007A82BE9DD');
RetireFile('taskbar-runtime\x64\LumeTaskbarCore.exe', '9205B384B72BF734802B39492C06277C862519D4A978C4B9542E54B463AEF23C');
RetireFile('ui\assets\notifications\SOURCES.md', '49757C819C2224BBE1A8E75526574E33A8E1A623FD4DF379DB892B5CE26F86B3');
  end;
end;

const WebViewKey = 'Software\Microsoft\EdgeUpdate\Clients\{F3017226-FE2A-4295-8BDF-00C3A9A7E4C5}';

function HasWebView2(): Boolean;
var
  Version: String;
begin
  Result :=
    (RegQueryStringValue(HKLM32, WebViewKey, 'pv', Version) and (Version <> '') and (Version <> '0.0.0.0')) or
    (RegQueryStringValue(HKCU, WebViewKey, 'pv', Version) and (Version <> '') and (Version <> '0.0.0.0'));
end;

function PrepareToInstall(var NeedsRestart: Boolean): String;
var
  ExitCode: Integer;
begin
  Result := '';
  if HasWebView2() then
    Exit;
  Log('WebView2 Runtime missing; running the bundled Microsoft bootstrapper.');
  ExtractTemporaryFile('MicrosoftEdgeWebView2Setup.exe');
  if Exec(ExpandConstant('{tmp}\MicrosoftEdgeWebView2Setup.exe'), '/silent /install',
    '', SW_HIDE, ewWaitUntilTerminated, ExitCode) then
    Log(Format('WebView2 bootstrapper exit code: %d', [ExitCode]));
  if not HasWebView2() then
    Result := '无法安装 Microsoft Edge WebView2 运行时。请检查网络，或从微软官网安装 WebView2 后再运行此安装程序。';
end;