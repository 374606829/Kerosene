param([Parameter(Mandatory)][string]$StoryLog,[string]$Catalog=(Join-Path $PSScriptRoot '../models.tsv'))
$ErrorActionPreference='Stop'
$types=@('ped','animal','vehicle','object')
$passed=@{}
foreach($line in [IO.File]::ReadLines((Resolve-Path -LiteralPath $StoryLog).Path)){
    if($line -match '^\[INFO\] QA sample PASS ([0-3]) ([0-9A-Fa-f]{16})$'){
        $key='0x'+$Matches[2].ToUpperInvariant()
        $passed[$key]=$types[[int]$Matches[1]]
    }
}
if(!$passed.Count){throw 'The log contains no completed creation and deletion checks.'}
$path=(Resolve-Path -LiteralPath $Catalog).Path
$lines=[IO.File]::ReadAllLines($path)
$seen=@{}
for($i=0;$i -lt $lines.Length;$i++){
    if(!$lines[$i] -or $lines[$i].StartsWith('#')){continue}
    $row=$lines[$i].Split([char]9)
    if($row.Count -lt 3){throw "Malformed catalog line $($i+1)"}
    $key=$row[1]
    if(!$passed.ContainsKey($key)){continue}
    if($passed[$key] -ne $row[0]){throw "Model kind disagrees with the game for $key"}
    $seen[$key]=$true
    $label=if($row.Count -ge 4){$row[3]}else{''}
    $lines[$i]=(@($row[0],$key,$row[2],$label,'verified') -join [char]9)
}
if($seen.Count -ne $passed.Count){throw 'Some tested models are missing from this catalog.'}
[IO.File]::WriteAllLines($path,$lines,[Text.UTF8Encoding]::new($false))
foreach($type in $types){
    $n=@($passed.Keys|Where-Object {$passed[$_] -eq $type}).Count
    Write-Output "$type $n"
}
