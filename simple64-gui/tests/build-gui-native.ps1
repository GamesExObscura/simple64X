param([string]$Toolchain="C:/msys64/mingw64",[string]$SourceRoot="$PSScriptRoot/..",[string]$Build="$PSScriptRoot/build-gui",[string]$CompilerPrefix="$Toolchain/bin",[string]$QtTools="$Toolchain/share/qt6/bin")
$ErrorActionPreference='Stop'
$SourceRoot=(Resolve-Path $SourceRoot).Path
New-Item -ItemType Directory -Path $Build -Force | Out-Null
$Build=(Resolve-Path $Build).Path

$prefix=(Resolve-Path $CompilerPrefix).Path.Replace('\','/')+'/'
$tools=$QtTools
$env:PATH="$toolchain/bin;C:/Windows/System32;C:/Windows"
$env:TMP=$Build;$env:TEMP=$Build
& "$tools/uic.exe" "$SourceRoot/mainwindow.ui" -o "$Build/ui_mainwindow.h"
if($LASTEXITCODE){throw 'UIC failed'}
$includes=@("-I$SourceRoot","-I$Build","-I$SourceRoot/../mupen64plus-core/src/api","-I$toolchain/include/SDL2","-I$toolchain/include/qt6")
foreach($module in 'Core','Gui','Widgets','Network','WebSockets'){$includes+="-I$toolchain/include/qt6/Qt$module"}
$defines=@('-DQT_NO_DEBUG','-DQT_DISABLE_DEPRECATED_BEFORE=0x0602ff','-DNETPLAY_VER=17','-DNETPLAY_AUTH_CODE="0"','-DNOMINMAX','-DWIN32')
$cppFlags=@("-B$prefix",'-std=gnu++17','-Ofast','-march=x86-64-v3')+$defines+$includes
$cFlags=@("-B$prefix",'-Ofast','-march=x86-64-v3')+$includes
$block=[regex]::Match((Get-Content "$SourceRoot/CMakeLists.txt" -Raw),'qt_add_executable\(simple64-gui([\s\S]*?)\)').Groups[1].Value
$units=@([regex]::Matches($block,'[\w/]+\.(cpp|c)\b') | ForEach-Object Value)
$units+='osal/osal_dynamiclib_win32.c'
$mocSources=@()
foreach($header in Get-ChildItem $SourceRoot -Recurse -Filter '*.h'){
    if((Get-Content $header.FullName -Raw) -match '\bQ_OBJECT\b'){
        $generated=Join-Path $Build ('moc_'+$header.BaseName+'.cpp')
        & "$tools/moc.exe" @includes @defines $header.FullName -o $generated
        if($LASTEXITCODE){throw "MOC failed: $($header.Name)"}
        $mocSources+=$generated
    }
}
$objects=@()
foreach($unit in $units){
    $object=Join-Path $Build ($unit.Replace('/','_')+'.o')
    $objects+=$object
    Write-Output "Compiling $unit"
    if($unit.EndsWith('.cpp')){& "$toolchain/bin/g++.exe" @cppFlags -c "$SourceRoot/$unit" -o $object}
    else{& "$toolchain/bin/gcc.exe" @cFlags -c "$SourceRoot/$unit" -o $object}
    if($LASTEXITCODE){throw "GUI compile failed: $unit"}
}
foreach($unit in $mocSources){
    $object=$unit+'.o';$objects+=$object
    & "$toolchain/bin/g++.exe" @cppFlags -c $unit -o $object
    if($LASTEXITCODE){throw "MOC compile failed: $unit"}
}
if([IO.Path]::GetFullPath("$toolchain/bin/windres.exe") -ne [IO.Path]::GetFullPath($prefix+'windres.exe')){Copy-Item "$toolchain/bin/windres.exe" ($prefix+'windres.exe') -Force}
$rc=Join-Path $Build 'icon.o'
& ($prefix+'windres.exe') --preprocessor "$toolchain/bin/gcc.exe" --preprocessor-arg=-E --preprocessor-arg=-xc --preprocessor-arg=-DRC_INVOKED --preprocessor-arg="-B$prefix" --include-dir "$SourceRoot/icons" -i "$SourceRoot/icons/icon.rc" -o $rc -O coff
if($LASTEXITCODE){throw 'Icon resource compilation failed'}
$objects+=$rc
& "$toolchain/bin/g++.exe" "-B$prefix" -Ofast -march=x86-64-v3 -mwindows @objects "-L$toolchain/lib" -lmingw32 -lQt6EntryPoint -lQt6Widgets -lQt6WebSockets -lQt6Network -lQt6Gui -lQt6Core -lSDL2 -lwinhttp -lws2_32 -o "$Build/simple64X.exe"
if($LASTEXITCODE){throw 'GUI link failed'}
Write-Output "Built $Build/simple64X.exe"
