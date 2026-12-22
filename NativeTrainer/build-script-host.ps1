param([string]$Source,[string]$Dependencies)
$ErrorActionPreference='Stop'
$rev='505c54aa90cecba32b4bcf3b325e5c89a20ca0d6'
$base=Join-Path (Split-Path $PSScriptRoot) '.build-workspace/trainer-script-host'
$src=Join-Path $base 'src'
[IO.Directory]::CreateDirectory($src) | Out-Null
if($Source){
    & git -C $Source archive --format=zip "--output=$base/source.zip" $rev
    if($LASTEXITCODE){throw "ScriptHook VI checkout must contain $rev"}
}else{
    $zip=Join-Path $base 'source.zip'
    if(!(Test-Path -LiteralPath $zip) -or (Get-FileHash -LiteralPath $zip).Hash -ne 'B2059351D14608C0491F29AA8D129108AA90243EB4FC3AC545BC61CC2ED1477D'){
        throw "Pass -Source with a modpapi/scripthook-vi checkout containing $rev."
    }
}
Expand-Archive -LiteralPath "$base/source.zip" -DestinationPath $src -Force
$patch=Join-Path $PSScriptRoot 'shvi-owner.patch'
Push-Location $src
try {
    foreach($file in @($patch,(Join-Path $PSScriptRoot 'shvi-hotel.patch'),(Join-Path $PSScriptRoot 'shvi-witch.patch'),(Join-Path $PSScriptRoot 'shvi-scene.patch'))){
        & git apply --recount --unidiff-zero --ignore-space-change $file
        if($LASTEXITCODE){throw "Script host patch did not apply: $file"}
    }
    foreach($file in 'scene_replay.inl','scene_replay.inc'){
        Copy-Item -LiteralPath (Join-Path $PSScriptRoot $file) -Destination (Join-Path $src "src/games/gta6/$file") -Force
    }
}
finally {Pop-Location}
$cmake=(Get-Command cmake -ErrorAction SilentlyContinue).Source
if(!$cmake){
    $vswhere=Join-Path ${env:ProgramFiles(x86)} 'Microsoft Visual Studio/Installer/vswhere.exe'
    $vs=& $vswhere -latest -products '*' -property installationPath
    $cmake=Join-Path $vs 'Common7/IDE/CommonExtensions/Microsoft/CMake/CMake/bin/cmake.exe'
}
$argsList=@('-S',$src,'-B',"$base/build",'-A','x64','-DSHVI_PLATFORM=win64')
if($Dependencies){foreach($name in 'imgui','minhook','zydis','zycore'){$argsList+=("-DFETCHCONTENT_SOURCE_DIR_"+$name.ToUpper()+"="+(Join-Path $Dependencies "$name-src"))}}
& $cmake @argsList
if($LASTEXITCODE){throw 'Script host configuration failed.'}
& $cmake --build "$base/build" --config Release --target shvi_core --parallel 8
if($LASTEXITCODE){throw 'Script host build failed.'}
Copy-Item "$base/build/Release/shvi_core.dll" "$PSScriptRoot/package/mods/shvi_core.dll" -Force
