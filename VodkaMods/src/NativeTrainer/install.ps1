param([string]$GameDirectory,[string]$ProfileDirectory,[switch]$SharedWorld,[string]$PackageDirectory,[switch]$UpdateMenuHost,[switch]$PrivateWorld,[switch]$KeepScriptHost)
$ErrorActionPreference='Stop'
$workspace=Split-Path -Parent $PSScriptRoot
if(!$GameDirectory){$GameDirectory=Join-Path $workspace 'GTA6.Xbox.v1.0.2.1-CYBERLEEK'}
if(!$ProfileDirectory){$ProfileDirectory=if($env:VICTORY_HOME){$env:VICTORY_HOME}else{Join-Path $env:LOCALAPPDATA 'victory'}}
$payload=(Resolve-Path -LiteralPath $(if($PackageDirectory){$PackageDirectory}else{Join-Path $PSScriptRoot 'package'})).Path
if(!(Test-Path -LiteralPath "$GameDirectory/game_scarlett_master.exe")){throw 'Cannot locate the target game.'}
if(!(Test-Path -LiteralPath "$ProfileDirectory/mods/shvi_core.dll")){throw 'The existing ScriptHook VI host is required.'}
if($PrivateWorld -and $SharedWorld){throw 'Use either the private or shared world module.'}
$worldRoot=if($PrivateWorld){$ProfileDirectory}else{$GameDirectory}
$files=@('mods/gta6-mod-sdk/CheatMenuMod.dll','mods/gta6-mod-sdk/models.tsv','mods/gta6-mod-sdk/event_highlights.tsv','mods/gta6-mod-sdk/ViceMenu-LICENSE.txt','mods/gta6-mod-sdk/Kerosene-LICENSE.txt','mods/gta6-mod-sdk/COMMUNITY.md','mods/gta6-mod-sdk/LICENSE')
$community=Join-Path $payload 'mods/LeonidaF5'
foreach($required in 'Kerosene.asi','ViceHook.dll','Kerosene/locales/zh-CN.ini','licenses/ViceHook-LICENSE.txt','licenses/ViceHook-NOTICE.md'){
    if(!(Test-Path -LiteralPath (Join-Path $community $required) -PathType Leaf)){throw "Missing LeonidaF5/$required"}
}
foreach($asset in Get-ChildItem -LiteralPath $community -File -Recurse){
    $files+=$asset.FullName.Substring($payload.Length+1).Replace('\','/')
}
if($SharedWorld){
    $rel='shvi/plugins/TrainerWorld.asi'
    if((Get-FileHash -LiteralPath (Join-Path $payload $rel)).Hash -ne (Get-FileHash -LiteralPath (Join-Path $GameDirectory $rel)).Hash){
        throw 'Install the matching TrainerWorld module in the shared game directory first.'
    }
    if($UpdateMenuHost){$files+='mods/gta6-mod-sdk.dll'}
    elseif(!(Test-Path -LiteralPath "$ProfileDirectory/mods/gta6-mod-sdk.dll")){throw 'The existing menu host is required.'}
}else{
    $files+=@('mods/gta6-mod-sdk.dll','shvi/plugins/TrainerWorld.asi')
    if(!$KeepScriptHost){$files+='mods/shvi_core.dll'}
}
$worldTarget=Join-Path $GameDirectory 'shvi/plugins/UfeWorldModel.asi'
$worldSource=Join-Path $payload 'shvi/plugins/UfeWorldModel.asi'
if(!$PrivateWorld -and !$SharedWorld -and (Test-Path -LiteralPath $worldTarget) -and (Test-Path -LiteralPath $worldSource)){
    if((Get-Item -LiteralPath $worldTarget).LastWriteTimeUtc -le (Get-Item -LiteralPath $worldSource).LastWriteTimeUtc){
        $files+='shvi/plugins/UfeWorldModel.asi'
    }else{Write-Output 'Keeping the newer installed UFE runtime.'}
}
$changes=@()
foreach($rel in $files){
    $source=Join-Path $payload $rel
    $target=Join-Path $(if($rel.StartsWith('mods/')){$ProfileDirectory}else{$worldRoot}) $rel
    $hash=(Get-FileHash -LiteralPath $source).Hash
    if((Test-Path -LiteralPath $target) -and ((Get-FileHash -LiteralPath $target).Hash -eq $hash)){continue}
    $changes+=@{Rel=$rel; Source=$source; Target=$target; Hash=$hash; Had=(Test-Path -LiteralPath $target)}
}
if(!$changes.Count){Write-Output 'F5 trainer is up to date.';return}
# A partial build can leave older DLLs next to a new TrainerWorld. Compare the
# stable shortcut IDs and host exports before changing any files. Read the PE
# files as data so checking the host never starts its initialization thread.
$worldCapabilities=@{
    'mods/gta6-mod-sdk/CheatMenuMod.dll'=@(
        'world.disarm','world.jam','world.heavy','world.speed','world.map_reveal','world.homes','world.building_access','world.anytime_combat','world.riot','world.factions'
    )
    'mods/gta6-mod-sdk.dll'=@('trainer_riot_contact','trainer_publish_heroes','trainer_shared_god_active','trainer_share_god_mode','trainer_native_hero_wheel','trainer_watch_hero_wheel','trainer_hero_wheel_frame')
    'shvi/plugins/TrainerWorld.asi'=@('trainer_request_hero_wheel')
}
foreach($item in $changes){
    if(!$item.Had -or !$worldCapabilities.ContainsKey($item.Rel)){continue}
    $installed=[Text.Encoding]::ASCII.GetString([IO.File]::ReadAllBytes((Get-Item -LiteralPath $item.Target).FullName))
    $incoming=[Text.Encoding]::ASCII.GetString([IO.File]::ReadAllBytes($item.Source))
    $lost=@($worldCapabilities[$item.Rel] | Where-Object {
        $installed.Contains($_+[char]0) -and !$incoming.Contains($_+[char]0)
    })
    if($lost.Count){
        throw "Refusing to downgrade $($item.Rel). Missing: $($lost -join ', '). Rebuild CheatMenuMod, victory_mod_host and TrainerWorld together before staging."
    }
}
$backup=Join-Path $workspace ('backups/native-trainer-'+(Get-Date -Format 'yyyyMMdd-HHmmss-fff'))
$done=@()
try{
    [IO.Directory]::CreateDirectory($backup) | Out-Null
    $manifest=@($changes | ForEach-Object { [pscustomobject]@{File=$_.Rel;Destination=$_.Target;PreviouslyExisted=$_.Had;InstalledSHA256=$_.Hash} })
    ConvertTo-Json -InputObject $manifest | Set-Content -LiteralPath (Join-Path $backup 'files.json') -Encoding UTF8
    foreach($item in $changes){
        $copy=Join-Path $backup $item.Rel
        if($item.Had){
            [IO.Directory]::CreateDirectory((Split-Path -Parent $copy)) | Out-Null
            Copy-Item -LiteralPath $item.Target -Destination $copy
        }
    }
    foreach($item in $changes){
        [IO.Directory]::CreateDirectory((Split-Path -Parent $item.Target)) | Out-Null
        $tmp=$item.Target+'.'+[Guid]::NewGuid().ToString('N')+'.tmp'
        try {
            Copy-Item -LiteralPath $item.Source -Destination $tmp
            if((Get-FileHash -LiteralPath $tmp).Hash -ne $item.Hash){throw "Copy mismatch: $tmp"}
            if($item.Had){
                $previous=$tmp+'.previous'
                [IO.File]::Replace($tmp,$item.Target,$previous)
                [IO.File]::Delete($previous)
            }else{[IO.File]::Move($tmp,$item.Target)}
        }finally{if([IO.File]::Exists($tmp)){[IO.File]::Delete($tmp)}}
        $done+=@($item)
    }
}catch{
    [array]::Reverse($done)
    foreach($item in $done){
        if($item.Had){Copy-Item -LiteralPath (Join-Path $backup $item.Rel) -Destination $item.Target -Force}
        else{[IO.File]::Delete($item.Target)}
    }
    throw
}
Write-Output "Installed $($changes.Count) trainer files. Backup: $backup"
