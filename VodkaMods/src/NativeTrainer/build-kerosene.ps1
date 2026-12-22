# Refresh the community data and build Native plus the F5 runtime.
param([string]$Source,[string]$PackageDirectory,[string]$ImGuiSource,[string]$MinHookSource,[string]$BuildDirectory)
$ErrorActionPreference='Stop'
$buildRoot=Join-Path (Split-Path $PSScriptRoot -Parent) '.build-workspace/f5-1217'
if(!$Source){$Source=Join-Path (Split-Path $PSScriptRoot -Parent) '.build-workspace/kerosene-latest'}
if(!$ImGuiSource){$ImGuiSource=Join-Path $buildRoot 'imgui'}
if(!$MinHookSource){$MinHookSource=Join-Path $buildRoot 'minhook'}
if(!$PackageDirectory){$PackageDirectory=Join-Path $PSScriptRoot 'package'}
if(!$BuildDirectory){$BuildDirectory=Join-Path $buildRoot 'native-build'}
python -X utf8 (Join-Path $PSScriptRoot 'tools/import_community.py') $Source
if($LASTEXITCODE){throw 'Community catalog import failed.'}
& (Join-Path $PSScriptRoot 'build.ps1') -BuildDirectory $BuildDirectory -ImGuiSource $ImGuiSource -MinHookSource $MinHookSource -PackageDirectory $PackageDirectory -KeroseneSource $Source
