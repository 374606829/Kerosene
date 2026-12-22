param([switch]$Install,[switch]$Offline,[switch]$Verify)
$ErrorActionPreference='Stop'
$kit=$PSScriptRoot
$root=Split-Path -Parent $kit
function Invoke-BuildStep([string]$Program,[string[]]$Parameters){
    & $Program @Parameters
    if($LASTEXITCODE -ne 0){throw "$Program exited with $LASTEXITCODE"}
}
function Build-NativePart([string]$Folder,[string]$Source,[string[]]$Targets,[string[]]$Options){
    $output="$kit/build/$Folder"
    Invoke-BuildStep cmake (@('-S',"$kit/src/$Source",'-B',$output,'-A','x64')+$Options)
    Invoke-BuildStep cmake (@('--build',$output,'--config','Release','--target')+$Targets+@('--parallel','1','--','/nr:false'))
}
Push-Location $root
$prev=$env:CARGO_TARGET_DIR
try{
    $mh="-DFETCHCONTENT_SOURCE_DIR_MINHOOK=$kit/vendor/minhook-src"
    Build-NativePart 'script-host' 'ScriptHookVI' @('shvi_core') @('-DSHVI_PLATFORM=win64',$mh,
        "-DFETCHCONTENT_SOURCE_DIR_IMGUI=$kit/vendor/shvi-imgui-src",
        "-DFETCHCONTENT_SOURCE_DIR_ZYDIS=$kit/vendor/zydis-src","-DFETCHCONTENT_SOURCE_DIR_ZYCORE=$kit/vendor/zycore-src")
    Build-NativePart 'trainer' 'NativeTrainer' @('victory_mod_host','CheatMenuMod','TrainerWorld','TrainerMenuChecks') @(
        '-DGTA6_MOD_SDK_DEPLOY=OFF','-DBUILD_TESTING=ON',$mh,"-DFETCHCONTENT_SOURCE_DIR_IMGUI=$kit/vendor/imgui-src")
    Invoke-BuildStep ctest @('--test-dir',"$kit/build/trainer",'-C','Release','-R','^f5_navigation$','--output-on-failure')
    Build-NativePart 'world' 'GiantModSDK/src/encounter' @('UfeWorldModel','WorldAppearance','Encounter') @()
    Build-NativePart 'story' 'StoryMods/NoSurrender' @('NoSurrender') @('-DBUILD_TESTING=OFF')
    $env:CARGO_TARGET_DIR="$root\.build-workspace\vodka-target"
    Push-Location "$root\tools\vodka-source-v0.9.0-rc.4"
    try{
        $cargoOptions=@('+1.98.1','build','--release','--locked','-p','larp','--bin','vodka','--jobs','8')
        if($Offline){$cargoOptions+='--offline'}
        Invoke-BuildStep cargo $cargoOptions
    }finally{Pop-Location}
    Invoke-BuildStep "$env:WINDIR\Microsoft.NET\Framework64\v4.0.30319\csc.exe" @('/nologo','/target:winexe','/platform:x64','/optimize+','/codepage:65001','/r:System.Windows.Forms.dll','/r:System.Drawing.dll','/r:System.Web.Extensions.dll',"/out:$kit\build\VodkaMods.exe","$kit\Launcher.cs")
    if($Install){
        if(Get-Process -Name vodka,vodka-launcher,VodkaMods -ErrorAction SilentlyContinue){throw 'Close VODKA and the mod selector before installing.'}
        Invoke-BuildStep python @('-X','utf8','-B',"$kit\deploy.py")
        Invoke-BuildStep cmd.exe @('/d','/c','vodka.bat --check')
    }
    if($Verify){
        Build-NativePart 'world-checks' 'GiantModSDK' @('KeybindChecks','WorkspaceCheck') @("-DMOD_RUNTIME_SDK=$kit/src/ModRuntime")
        Invoke-BuildStep cmd.exe @('/d','/c','VodkaMods\compile-check.cmd')
        Invoke-BuildStep python @('-X','utf8','-B',"$kit\verify.py")
    }
}finally{
    $env:CARGO_TARGET_DIR=$prev
    Pop-Location
}
