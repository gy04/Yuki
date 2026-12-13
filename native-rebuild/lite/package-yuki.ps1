param([Parameter(Mandatory=$true)][string]$Destination)
$ErrorActionPreference='Stop'
$src=(Resolve-Path "$PSScriptRoot/..").Path
$out=(Resolve-Path "$src/../build-artifacts/native-rebuild/release").Path
if(Test-Path -LiteralPath $Destination){throw 'Choose a fresh directory'}
New-Item -ItemType Directory -Path $Destination | Out-Null
function Copy-YukiFile($from,$to){
    $parent=Split-Path $to
    if(!(Test-Path -LiteralPath $parent)){New-Item -ItemType Directory -Path $parent | Out-Null}
    Copy-Item -LiteralPath $from -Destination $to
    if((Get-FileHash -LiteralPath $from).Hash -ne (Get-FileHash -LiteralPath $to).Hash){throw $to}
}
Copy-YukiFile "$out/LumeLite.exe" "$Destination/Yuki.exe"
foreach($stem in 'Glass.dll','IconHost.exe','MinimizeHost32.exe','MinimizeHost64.exe'){
    Copy-YukiFile "$out/Lume$stem" "$Destination/Yuki$stem"
}
foreach($bits in 32,64){
    Copy-YukiFile "$out/LumeMinimizeHook$bits.dll" "$Destination/LumeMinimizeHook$bits.dll"
}
$task="$out/taskbar-runtime"
foreach($name in 'settings.json','SHA256SUMS.txt'){
    Copy-YukiFile "$task/$name" "$Destination/taskbar-runtime/$name"
}
foreach($arch in 'x64','arm64'){
    foreach($file in Get-ChildItem "$task/$arch" -File -Recurse){
        $relative=$file.FullName.Substring($task.Length+1).Replace('LumeTaskbarCore.exe','YukiTaskbarCore.exe')
        Copy-YukiFile $file.FullName "$Destination/taskbar-runtime/$relative"
    }
}
foreach($asset in 'water.png','stand.png','sleep.png','off-work.png','qq.png','wechat.png','preview.png'){
    Copy-YukiFile "$src/ui/assets/notifications/$asset" "$Destination/ui/assets/notifications/$asset"
}
foreach($font in 'Allura.otf','Anurati.otf','Futurist Fixed-width.ttf','GeosansLight.ttf','Quicksand.otf','Ruthligos.ttf'){
    Copy-YukiFile "$src/ui/assets/fonts/$font" "$Destination/ui/assets/fonts/$font"
}
