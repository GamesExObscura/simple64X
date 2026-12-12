param([string]$Toolchain="C:/msys64/mingw64", [string]$Source="$PSScriptRoot/../../mupen64plus-core", [string]$Build="$PSScriptRoot/build", [bool]$Probe=$true, [string]$Optimization="-Ofast", [string]$CompilerPrefix="$Toolchain/bin")
$ErrorActionPreference = 'Stop'
$compiler = (Join-Path $Toolchain 'bin/gcc.exe')
$toolPrefix = ($CompilerPrefix.TrimEnd('/','\') + '/').Replace('\','/')
$env:PATH = "$Toolchain/bin;C:/Windows/System32;C:/Windows"
$env:TMP = $PSScriptRoot
$env:TEMP = $PSScriptRoot
New-Item -ItemType Directory -Path $Build -Force | Out-Null
$Source = (Resolve-Path $Source).Path
$Build = (Resolve-Path $Build).Path
$cmake = Get-Content -LiteralPath "$Source\CMakeLists.txt" -Raw
$sourceBlock = [regex]::Match($cmake,'add_library\(mupen64plus SHARED([\s\S]*?)\)').Groups[1].Value
$sources = @([regex]::Matches($sourceBlock,'[\w/]+\.c') | ForEach-Object { $_.Value })
$sources += 'src/osal/dynamiclib_win32.c','src/osal/files_win32.c'
$flags = @("-B$toolPrefix",'-std=gnu17',$Optimization,'-march=x86-64-v3','-DM64P_PARALLEL','-DM64P_NETPLAY','-DNO_ASM','-Dmupen64plus_EXPORTS',"-I$Source\src", "-I$Source\subprojects\md5", "-I$Source\subprojects\xxhash", "-I$Source\subprojects\minizip", "-I$Source\subprojects\xdelta","-I$Toolchain/include/SDL2","-I$Toolchain/include",'-Dmain=SDL_main')
$signature=[string]::Join(' ', $flags)
$stamp=Join-Path $Build 'build-flags.txt'
$rebuild=!(Test-Path $stamp) -or (Get-Content -LiteralPath $stamp -Raw).Trim() -ne $signature
$newestHeader=(Get-ChildItem "$Source\src" -Recurse -File | Where-Object Extension -In '.h','.def' | Sort-Object LastWriteTime -Descending | Select-Object -First 1).LastWriteTime
$objects = @()
foreach ($sourceFile in $sources) {
    $object = Join-Path $Build ($sourceFile.Replace('/','_')+'.o')
    $objects += $object
    if ($rebuild -or !(Test-Path $object) -or (Get-Item "$Source\$sourceFile").LastWriteTime -gt (Get-Item $object).LastWriteTime -or $newestHeader -gt (Get-Item $object).LastWriteTime) {
        Write-Output "Compiling $sourceFile"
        & $compiler @flags -c "$Source\$sourceFile" -o $object
        if ($LASTEXITCODE) { throw "Compile failed: $sourceFile ($LASTEXITCODE)" }
    }
}
$libs = @("-L$Toolchain/lib",'-lSDL2','-lSDL2_net','-lz','-lpng16','-lws2_32','-lole32','-luuid')
& $compiler ('-B'+$toolPrefix) -shared -static-libgcc @objects @libs -o "$Build\libmupen64plus.dll"
if ($LASTEXITCODE) { throw "Link failed ($LASTEXITCODE)" }
Set-Content -LiteralPath $stamp -Value $signature
if ($Probe) {
    & $compiler @flags -Umain "$PSScriptRoot\core-probe.c" @objects @libs '-Wl,--stack,8388608' -o "$Build\core-probe.exe"
    if ($LASTEXITCODE) { throw "Probe link failed ($LASTEXITCODE)" }
    foreach ($runtimeDll in Get-ChildItem "$Toolchain/bin" -Filter '*.dll') {
        $runtimeTarget=Join-Path $Build $runtimeDll.Name
        if (!(Test-Path -LiteralPath $runtimeTarget)) {
            Copy-Item -LiteralPath $runtimeDll.FullName -Destination $runtimeTarget
        }
    }
}
Write-Output "Built $Build\libmupen64plus.dll"

& $compiler ("-B"+$toolPrefix) -O2 -shared "-I$Source/src/api" "$PSScriptRoot/headless-video.c" -o "$Build/headless-video.dll"
if($LASTEXITCODE){throw "Headless plugin build failed"}
& $compiler ("-B"+$toolPrefix) -O2 "-I$Source/src" "$PSScriptRoot/legacy-state-check.c" '-Wl,--stack,8388608' -o "$Build/legacy-state-check.exe"
if($LASTEXITCODE){throw "Compatibility helper build failed"}
& $compiler ("-B"+$toolPrefix) -O2 "$PSScriptRoot/rdp-parser-check.c" -o "$Build/rdp-parser-check.exe"
if($LASTEXITCODE){throw "RDP framing check build failed"}
& $compiler @flags -Umain "$PSScriptRoot/rsp-interrupt-check.c" @objects @libs '-Wl,--stack,8388608' -o "$Build/rsp-interrupt-check.exe"
if($LASTEXITCODE){throw "RSP interrupt check build failed"}
