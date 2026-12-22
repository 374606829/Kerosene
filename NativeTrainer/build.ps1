param([string]$BuildDirectory, [string]$ImGuiSource, [string]$MinHookSource, [switch]$StoryProbe, [switch]$WithGiant,
      [string]$PackageDirectory, [string]$KeroseneSource, [string]$ViceHookRuntime)
$ErrorActionPreference='Stop'
$root=$PSScriptRoot
if(!$BuildDirectory){$BuildDirectory=Join-Path (Split-Path $root) '.build-workspace/native-trainer'}
if(!$PackageDirectory){$PackageDirectory=Join-Path $root 'package'}
if(!$KeroseneSource){$KeroseneSource=Join-Path (Split-Path $root) '.build-workspace/kerosene-latest'}
$deps=Join-Path (Split-Path $root) '.build-workspace/f5-0142-deps'
if(!$ViceHookRuntime){$ViceHookRuntime=Join-Path $deps 'release/mods/ViceHook.dll'}
if(!(Test-Path -LiteralPath "$KeroseneSource/src/main.cpp")){throw 'Supply the Kerosene v0.14.2-alpha checkout with -KeroseneSource.'}
if(!(Test-Path -LiteralPath $ViceHookRuntime) -or !(Test-Path -LiteralPath "$deps/audio/safetyhook.hpp")){
    & "$root/kerosene/get-deps.ps1" -Directory $deps
}
$cmake=(Get-Command cmake -ErrorAction SilentlyContinue).Source
if(!$cmake){
    $vswhere=Join-Path ${env:ProgramFiles(x86)} 'Microsoft Visual Studio/Installer/vswhere.exe'
    $vs=& $vswhere -latest -products '*' -property installationPath
    $cmake=Join-Path $vs 'Common7/IDE/CommonExtensions/Microsoft/CMake/CMake/bin/cmake.exe'
}
$arguments=@('-S',$root,'-B',$BuildDirectory,'-A','x64','-DGTA6_MOD_SDK_DEPLOY=OFF','-DBUILD_TESTING=OFF','-DLEONIDA_BUILD_KEROSENE=ON',"-DF5_DEPS=$deps")
$arguments+="-DKEROSENE_SOURCE=$KeroseneSource"
$arguments+="-DVICEHOOK_RUNTIME=$ViceHookRuntime"
if($ImGuiSource){$arguments+="-DFETCHCONTENT_SOURCE_DIR_IMGUI=$ImGuiSource"}
if($MinHookSource){$arguments+="-DFETCHCONTENT_SOURCE_DIR_MINHOOK=$MinHookSource"}
& $cmake @arguments
if($LASTEXITCODE){throw 'CMake configuration failed.'}
& $cmake --build $BuildDirectory --config Release --parallel 8
if($LASTEXITCODE){throw 'Trainer build failed.'}
if($StoryProbe){
    & $cmake --build $BuildDirectory --config Release --target TrainerStoryProbe TrainerKillLockProbe
    if($LASTEXITCODE){throw 'Story probe build failed.'}
}
& $cmake --install $BuildDirectory --config Release --component Trainer --prefix $PackageDirectory
if($LASTEXITCODE){throw 'Trainer staging failed.'}
if($WithGiant){
    $repo=Split-Path $root
    $giantBuild=Join-Path $repo '.build-workspace/trainer-giant-compat'
    & $cmake -S "$repo/GiantModSDK" -B $giantBuild -A x64
    if($LASTEXITCODE){throw 'Giant runtime configuration failed.'}
    & $cmake --build $giantBuild --config Release --target UfeWorldModel
    if($LASTEXITCODE){throw 'Giant runtime build failed.'}
    Copy-Item -LiteralPath "$giantBuild/Release/UfeWorldModel.asi" -Destination "$PackageDirectory/shvi/plugins/UfeWorldModel.asi" -Force
}
