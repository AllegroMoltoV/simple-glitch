"""Run only with a dedicated portable archive or an isolated disposable Linux environment."""
import os, pathlib, sys, subprocess as sp, json, uuid
P=pathlib.Path
root,out,mode=P(sys.argv[1]).resolve(),P(sys.argv[2]).resolve(),sys.argv[3]
win=os.name=="nt"
demo=mode=="demo"
assert mode in ("demo","run","restore","sync","single","offset","baseline","all","group","group_restore","off_restore")
if win:
    binary=root/"bin/64bit/obs64.exe"
    assert binary.exists() and (root/"portable_mode").exists()
    config=root/"config/obs-studio"
else:
    binary=P("/usr/local/bin/obs")
    assert str(root).startswith("/tmp/")
    os.environ["XDG_CONFIG_HOME"]=str(root/"config")
    config=root/"config/obs-studio"
name="GlitchDemo" if demo else "GlitchQA"
profile=config/"basic/profiles"/name
scenes=config/"basic/scenes"
for d in (profile,scenes,out,config/"plugin_config/obs-websocket"):d.mkdir(parents=True,exist_ok=True)
def write(path,value):
    path.write_text(value if isinstance(value,str) else json.dumps(value,ensure_ascii=False),encoding="utf8")
write(config/"global.ini","[General]\nEnableAutoUpdates=false\n"+("[Locations]\nConfiguration=../../config\nSceneCollections=../../config\nProfiles=../../config\nPluginManagerSettings=../../config\n" if win else ""))
write(config/"plugin_config/obs-websocket/config.json",{"server_enabled":False})
if mode not in ("restore","group_restore","off_restore"):
    write(config/"user.ini",f"""[General]
Language=ja-JP
FirstRun=true
ConfirmOnExit=false
[Basic]
Profile={name}
ProfileDir={name}
SceneCollection={name}
SceneCollectionFile={name}.json
ConfigOnNewProfile=false
[BasicWindow]
PreviewEnabled=true
WarnBeforeStartingStream=true
""")
    width,height=(1280,720) if demo else (640,360)
    if demo:
        layout=(root/"layout.ini").read_text(encoding="utf8")
        with (config/"user.ini").open("a",encoding="utf8") as f:
            f.write(layout)
    write(profile/"basic.ini",f"""[General]
Name={name}
[Audio]
SampleRate=48000
ChannelSetup=Stereo
[Video]
BaseCX={width}
BaseCY={height}
OutputCX={width}
OutputCY={height}
FPSType=0
FPSCommon=30
[SimpleOutput]
FilePath={out.as_posix()}
RecFormat2=mkv
RecQuality=Small
RecEncoder=x264
""")
    def src(label,kind,settings):
        return dict(name=label,id=kind,versioned_id=kind,uuid=str(uuid.uuid4()),settings=settings)
    def media(label,path):
        return src(label,"ffmpeg_source",dict(local_file=path.as_posix(),is_local_file=True,looping=True,restart_on_activate=False,close_when_inactive=False,hw_decode=False))
    def item(s,i):
        return dict(name=s["name"],source_uuid=s["uuid"],id=i,visible=True,align=5,pos=dict(x=0.,y=0.),scale=dict(x=1.,y=1.))
    if demo:
        assert (root/"Motion.mp4").is_file()
        vid=media("ナイトドライブ",root/"Motion.mp4")
        inputs=[vid]
    else:
        # A constant numerical reference on the test track makes gate edges measurable.
        for stem in ["Pattern","Reference"]:
            file=root/(stem+".mkv")
            if not file.exists():
                args=[os.getenv("SG_FFMPEG","ffmpeg"),"-v","error","-f","lavfi","-i","testsrc2=s=640x360:r=30" if stem=="Pattern" else "color=black:s=16x16:r=30","-f","lavfi","-i","aevalsrc=0.0625:s=48000","-t","12","-c:a","pcm_s16le","-c:v","ffv1",str(file)]
                sp.run(args,check=True)
        vid=media("Pattern",root/"Pattern.mkv")
        aud=media("Reference",root/"Reference.mkv")
        inputs=[aud,vid]
        single=mode=="single"
        vid["muted"]=not single
        aud["muted"]=single
        if mode=="offset":aud["sync"]=100000000
    scene=src("Studio","scene",dict(items=[item(s,i+1) for i,s in enumerate(inputs)],id_counter=len(inputs)))
    shared=inputs if mode=="group" else [vid]
    second=src("Studio 2","scene",dict(items=[item(s,i+1) for i,s in enumerate(shared)],id_counter=len(shared)))
    data=dict(name=name,current_scene="Studio",current_program_scene="Studio",sources=inputs+[scene,second],
              scene_order=[{"name":"Studio"},{"name":"Studio 2"}],modules={})
    if demo:
        data["modules"]["simple-glitch"]=json.dumps([dict(id=str(uuid.uuid4()),name="ドライブ",video=vid["uuid"],audio="",rate=64,regularity=55,mask=2047,enabled=True)])
    write(scenes/(name+".json"),data)
args=[str(binary),"--multi","--disable-updater","--disable-shutdown-check","--profile",name,"--collection",name]
if win: args+=["--portable"]
env=dict(os.environ,SG_RUN=mode,SG_OUT=str(out))
log=out/(mode+".log")
with log.open("wb") as f:
    p=sp.Popen(args,cwd=binary.parent,env=env,stdout=f,stderr=f,stdin=sp.DEVNULL)
    print("OBS PID",p.pid,flush=True)
    if not demo:
        try: code=p.wait(timeout=65)
        except sp.TimeoutExpired:
            p.terminate()
            raise
        assert code==0,code
        lines=(out/(mode+".txt")).read_text()
        print(lines[-300:])
        assert "PASS" in lines and "FAIL" not in lines
        if mode.startswith("group") or mode=="off_restore":
            # Sample only the settled part of each scene, after fades and OBS buffering.
            rows=[line.split() for line in lines.splitlines()]
            for _,start,label,picture,sound in (r for r in rows if r[0]=="phase"):
                def inside(t):
                    return 1000000000 <= int(t)-int(start) < 2350000000
                images=[r[2] for r in rows if r[0]=="v" and inside(r[1])]
                blocks=[r[2] for r in rows if r[0]=="block" and inside(r[1])]
                frozen=any(len(set(images[i:i+4]))==1 for i in range(len(images)-3))
                print(label,len(set(images)),set(blocks),frozen)
                assert len(images)>15 and len(blocks)>20 and "live" in blocks,label
                assert ("silent" in blocks)==(sound=="gate"),label
                if picture=="hidden":
                    assert len(set(images))==1,label
                else:
                    assert len(set(images))>5 and frozen==(picture=="freeze"),label
