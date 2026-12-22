"""Install built artifacts into the separate VODKA-Local portable copy."""
import hashlib, json, os, shutil, subprocess
from pathlib import Path
kit=Path(__file__).resolve().parent
root=kit.parent
dest=root/'tools/VODKA-Local'
build=kit/'build'
assets=kit/'vendor/host-files'
src=kit/'src'
world=src/'workspaces/ultraman-world'
trainer=src/'NativeTrainer'
story=src/'StoryMods/NoSurrender'
runner=root/'.build-workspace/vodka-target/release/vodka.exe'
def digest(path):
    with path.open('rb') as f: return hashlib.file_digest(f,'sha256').hexdigest()
def put(old,new,once=False):
    if once and new.exists(): return
    new.parent.mkdir(exist_ok=True,parents=True)
    if new.is_file() and digest(old)==digest(new):return
    temp=new.with_name(new.name+'.install')
    shutil.copyfile(old,temp)
    if digest(temp)!=digest(old):raise RuntimeError(f'copy failed: {new}')
    # Never move a working host out of its slot when replacement is blocked.
    os.replace(temp,new)
def write(file,text,once=False):
    if once and file.exists():return
    file.parent.mkdir(parents=True,exist_ok=True)
    temp=file.with_name(file.name+'.install')
    temp.write_text(text,encoding='utf-8')
    os.replace(temp,file)
def artifacts():
    return {
        'gta6-mod-sdk.dll':build/'trainer/host/Release/gta6-mod-sdk.dll',
        'shvi_core.dll':build/'script-host/Release/shvi_core.dll',
        'CheatMenuMod.dll':build/'trainer/Release/CheatMenuMod.dll',
        'TrainerWorld.asi':build/'trainer/Release/TrainerWorld.asi',
        'WorldAppearance.dll':build/'world/runtime/Release/WorldAppearance.dll',
        'UfeWorldModel.asi':build/'world/runtime/Release/UfeWorldModel.asi',
        'Encounter.dll':build/'world/Release/Encounter.dll',
        'NoSurrender.asi':build/'story/Release/NoSurrender.asi'
    }
def install():
    if os.name!='nt': raise RuntimeError('Windows x64 required')
    subprocess.run(['powershell.exe','-NoProfile','-Command',
        "if(Get-Process -Name 'vodka','vodka-launcher','VodkaMods','Offline' -ErrorAction SilentlyContinue){exit 1} else {exit 0}"],check=True)
    a=artifacts()
    cfg=dest/'launcher-config.json'
    for file in [*a.values(),build/'VodkaMods.exe',runner,kit/'title/game_scarlett_master.exe',
                 dest/'bindings.ini',dest/'vodka-launcher.exe',dest/'vodka-portable.txt',dest/'SDL3.dll',
                 assets/'1794606036.json',assets/'overlay.off',kit/'title/JackMount.dll']:
        if not file.is_file():raise FileNotFoundError(file)
    settings=json.loads(cfg.read_text(encoding='utf-8-sig')) if cfg.exists() else {'paths':{},'launch':{}}
    choice=kit/'selection.txt'
    mask=choice.read_text(encoding='utf-8-sig').strip() if choice.exists() else '3'
    mask=int(mask) if mask in list('01234567') else 3
    game=kit/'title' if mask & 2 else root/'GTA6.Xbox.v1.0.2.1-CYBERLEEK'
    settings['paths'].update(gameDir=str(game),larpExe=str(dest/'vodka.exe'),
        bindings=str(dest/'bindings.ini'),cacheDir=str(dest/'cache'),dataDir=str(dest/'data'),
        modsDir=str(dest/'mods'))
    settings['launch']['disableNativeMods']=mask==0
    engine=runner.read_bytes()
    if b'VODKA local: profile=' not in engine:raise RuntimeError('Missing local VODKA integration')
    for symbol in (b'vodka_camera_mouse_total',b'vodka_camera_mouse_gain'):
        if symbol not in engine or symbol not in a['Encounter.dll'].read_bytes():
            raise RuntimeError('Mismatched VODKA camera interface')
    if b'shvi_vehicle_scene_replay' not in a['shvi_core.dll'].read_bytes():raise RuntimeError('Missing scene replay')
    # Windows forbids opening mapped executables for writing. This also catches
    # a running game that is invisible to a restricted process list.
    for image in (dest/'vodka.exe', dest/'vodka-launcher.exe', kit/'VodkaMods.exe',
                  *(dest/'hosts').rglob('*.dll'), *(dest/'hosts').rglob('*.asi'),
                  world/'bin/Encounter.dll',story/'bin/NoSurrender.asi'):
        if image.exists():
            with image.open('r+b'):
                pass
    for sub in ('D3D12','dlss','fsr','shader-replace'):
        if not (dest/sub).is_dir():raise FileNotFoundError(dest/sub)
    for sub in ('hosts','logs','mods','cache','data'):
        (dest/sub).mkdir(exist_ok=True,parents=True)
    # User settings and saves are owned by the portable runtime, never seeded
    # from other launchers. The trainer creates its own settings on first save.
    for mode in ('trainer','world','combined'):
        home=dest/'hosts'/mode
        sdk=home/'mods/gta6-mod-sdk'
        shvi=home/'shvi'
        plugins=shvi/'plugins'
        for name in ('gta6-mod-sdk.dll','shvi_core.dll'):put(a[name],home/'mods'/name)
        put(assets/'1794606036.json',shvi/'natives/1794606036.json')
        put(assets/'overlay.off',shvi/'overlay.off')
        write(sdk/'external-window.txt','Use an independent overlay for compatibility with frame generation.\n')
        if mode!='world':
            put(a['TrainerWorld.asi'],plugins/'TrainerWorld.asi')
            put(a['CheatMenuMod.dll'],sdk/'CheatMenuMod.dll')
            runtime=trainer/'package/mods/LeonidaF5'
            for asset in runtime.rglob('*'):
                if asset.is_file():put(asset,home/'mods/LeonidaF5'/asset.relative_to(runtime))
            for file in ['models.tsv','event_highlights.tsv','Kerosene-LICENSE.txt','ViceMenu-LICENSE.txt','COMMUNITY.md']:
                put(trainer/file,sdk/file)
            put(trainer/'host/LICENSE',sdk/'LICENSE')
        if mode!='trainer':
            put(a['UfeWorldModel.asi'],plugins/'UfeWorldModel.asi')
            put(a['WorldAppearance.dll'],sdk/'WorldAppearance.dll')
            for f in assets.glob('local.*.glb'):put(f,sdk/f.name)
            write(plugins/'active-workspace.txt',os.path.relpath(world,plugins)+'\n')
    # The standalone SDK CMake install also stages files from this source package.
    package=trainer/'package'
    for name in ('gta6-mod-sdk.dll','shvi_core.dll'):
        put(a[name],package/'mods'/name)
    put(a['CheatMenuMod.dll'],package/'mods/gta6-mod-sdk/CheatMenuMod.dll')
    for name in ('TrainerWorld.asi','UfeWorldModel.asi'):
        put(a[name],package/'shvi/plugins'/name)
    put(a['NoSurrender.asi'],story/'bin/NoSurrender.asi')
    put(a['Encounter.dll'],world/'bin/Encounter.dll')
    put(runner,dest/'vodka.exe')
    put(build/'VodkaMods.exe',kit/'VodkaMods.exe')
    write(cfg,json.dumps(settings,ensure_ascii=False,indent=2))
    files=[kit/'VodkaMods.exe',root/'vodka.bat',dest/'vodka.exe',dest/'vodka-launcher.exe',
           world/'bin/Encounter.dll',story/'bin/NoSurrender.asi',kit/'title/JackMount.dll']
    files.extend(sorted(p for p in (dest/'hosts').rglob('*') if p.suffix in ('.asi','.dll','.json')))
    files.extend(sorted(p for p in package.rglob('*') if p.suffix in ('.asi','.dll')))
    write(kit/'installed.sha256',''.join(digest(f)+'  '+f.relative_to(root).as_posix()+'\n' for f in files))
    print('Installed and hashed',len(files),'artifacts in',dest)
if __name__=='__main__':install()
