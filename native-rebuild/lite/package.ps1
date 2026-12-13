param([Parameter(Mandatory=$true)][string]$Destination)
$ErrorActionPreference='Stop'
$src=(Resolve-Path "$PSScriptRoot\..").Path
$out=(Resolve-Path "$src\..\build-artifacts\native-rebuild\release").Path
$sdk=(Resolve-Path "$src\..\build-artifacts\dependencies\webview2-1.0.2903.40\package").Path
if(Test-Path -LiteralPath $Destination){throw "Choose a fresh output directory"}
New-Item -ItemType Directory -Path $Destination | Out-Null
foreach($name in @('LumeLite.exe','LumeGlass.dll','LumeGlass.NOTICE','LumeIconHost.exe','LumeMinimizeHook32.dll','LumeMinimizeHook64.dll','LumeMinimizeHost32.exe','LumeMinimizeHost64.exe','LumeMinimize.NOTICE.md','LumeMinimize.SOURCES.md','taskbar-runtime')){
  Copy-Item -LiteralPath "$out\$name" -Destination $Destination -Recurse
}
Copy-Item -LiteralPath "$src\..\LICENSE","$src\..\THIRD-PARTY.md","$src\licenses","$PSScriptRoot\使用说明.txt" -Destination $Destination -Recurse
foreach($i in 'LICENSE.txt','NOTICE.txt'){Copy-Item -LiteralPath "$sdk\$i" -Destination "$Destination\WebView2-$i"}
Copy-Item -LiteralPath "$src\platform\windows\widget_ui\LICENSE" -Destination "$Destination\WidgetUI-LICENSE.txt"
Copy-Item -LiteralPath "$src\platform\windows\widget_ui\SOURCES.md" -Destination "$Destination\WidgetUI-SOURCES.md"
$noticePath=Join-Path $Destination 'ui\assets\notifications'
New-Item -Path $noticePath -ItemType Directory -Force|Out-Null
foreach($asset in 'water.png','stand.png','sleep.png','off-work.png','qq.png','wechat.png','preview.png','SOURCES.md'){
 Copy-Item -LiteralPath "$src\ui\assets\notifications\$asset" -Destination $noticePath
}
$fontFiles=@('Allura.otf','Anurati.otf','Futurist Fixed-width.ttf','GeosansLight.ttf','Quicksand.otf','Ruthligos.ttf')
$fontPath=Join-Path $Destination 'ui\assets\fonts'
New-Item -Path $fontPath -ItemType Directory -Force | Out-Null
foreach($font in $fontFiles){
 $from=Join-Path "$src\ui\assets\fonts" $font
 $to=Join-Path $fontPath $font
 if(!(Test-Path -LiteralPath $to)){Copy-Item -LiteralPath $from -Destination $to}
 if((Get-FileHash -LiteralPath $to).Hash -ne (Get-FileHash -LiteralPath $from).Hash){throw "Invalid clock font $font"}
}
if((Get-FileHash "$Destination\LumeLite.exe").Hash -ne (Get-FileHash "$out\LumeLite.exe").Hash){throw 'verification failed'}
Get-ChildItem $Destination -Recurse -File | Measure-Object Length -Sum | Format-List Count,Sum
