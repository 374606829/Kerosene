param([string]$Directory = (Join-Path $PSScriptRoot '../../.build-workspace/f5-0142-deps'))
$ErrorActionPreference = 'Stop'
New-Item -ItemType Directory -Force -Path $Directory | Out-Null
function Expand-PinnedRelease([string]$Name, [string]$Uri, [string]$Digest) {
    $archive = Join-Path $Directory "$Name.zip"
    if (!(Test-Path -LiteralPath $archive)) {
        $partial = "$archive.$([Guid]::NewGuid().ToString('N')).tmp"
        Invoke-WebRequest -UseBasicParsing -Uri $Uri -OutFile $partial
        if ((Get-FileHash -LiteralPath $partial -Algorithm SHA256).Hash -ne $Digest) {throw "Unexpected hash for $Uri"}
        Move-Item -LiteralPath $partial -Destination $archive
    }
    if ((Get-FileHash -LiteralPath $archive -Algorithm SHA256).Hash -ne $Digest) {throw "Unexpected hash for $archive"}
    Expand-Archive -LiteralPath $archive -DestinationPath (Join-Path $Directory $Name) -Force
}
Expand-PinnedRelease audio 'https://github.com/cursey/safetyhook/releases/download/v0.7.0/safetyhook-amalgamated-zydis.zip' '505d4c07ec1c5b94a17f3906ca86afbe1264e738d8becaa244866694c6200c2c'
Expand-PinnedRelease release 'https://github.com/ACDevkit/Kerosene/releases/download/v0.14.2-alpha/Kerosene-0.14.2-alpha-victory-darner.zip' '795374e9c9d84b3a0470026432a3198b2f6694ad4a0e81983f935cd711bd38cf'
