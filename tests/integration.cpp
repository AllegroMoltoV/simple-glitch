// SPDX-License-Identifier: GPL-2.0-or-later
// Loaded only in an isolated OBS instance by tests/launch.py.
#include <obs-module.h>
#include <util/platform.h>
#include <obs-frontend-api.h>
#include <QApplication>
#include <QDockWidget>
#include <QMainWindow>
#include <QComboBox>
#include <QCheckBox>
#include <QSlider>
#include <QDialog>
#include <QPushButton>
#include <QTimer>
#include <QDir>
#include <QFile>
#include <QLineEdit>
#include <QLabel>
#include <QElapsedTimer>
#include <QImage>
#include <QMessageBox>
#include <atomic>
#include <mutex>
#include <cmath>
#include <cstring>
#include "../src/filters.hpp"
OBS_DECLARE_MODULE()
static QString mode,folder;
static QMainWindow *win;
static QWidget *dock;
static QDockWidget *panel;
static QFile result;
static std::mutex m;
static std::atomic<int> countV{}, countA{};
static bool groupTest;
static bool fail=false;
static std::atomic<int> testIndex{-1};
static std::atomic<int> frames[12]{};
static void line(QByteArray b){
    std::lock_guard<std::mutex> lock(m);result.write(b+"\n");result.flush();
}
static bool check(bool ok,const char *what){
    if(!ok)fail=true;
    line(QByteArray(ok?"ok ":"FAIL ")+what);return ok;
}
static void video(void*,video_data *f){
    uint32_t h=2166136261u;
    for(int y=0;y<360;y+=3)
        for(int x=0;x<640;x+=3) h=16777619u*(h^f->data[0][y*f->linesize[0]+x]);
    line("v "+QByteArray::number(qulonglong(f->timestamp))+" "+QByteArray::number(h));
    int k=testIndex.load();
    if(k>=0 && k<12){
        int n=frames[k]++;
        if(n%3==0){
            QImage img(f->data[0],640,360,int(f->linesize[0]),QImage::Format_Grayscale8);
            img.scaled(320,180).save(folder+"/fx"+QString::number(k)+"-"+QString::number(n)+".png");
        }
        if(n==0)line("begin "+QByteArray::number(k));
    }
    countV++;
}
static void audio(void*,size_t,audio_data *a){
    const float *buf=reinterpret_cast<float*>(a->data[0]);
    if(groupTest)line("block "+QByteArray::number(qulonglong(a->timestamp))+(std::abs(buf[0])<0.01f?" silent":" live"));
    static bool silent=true;
    for(uint32_t i=0;i<a->frames;i++){
        bool b=std::abs(buf[i])<0.01f;
        if(b!=silent)line("a "+QByteArray::number(qulonglong(a->timestamp+uint64_t(i)*1000000000/48000))+(b?" silent":" live"));
        silent=b;
    }
    countA++;
}
static void finish(){
    line(fail?"FAIL":"PASS");
    QTimer::singleShot(100,win,[]{win->close();});
}
static int filters(const char *name){
    auto s=obs_get_source_by_name(name);
    if(!s)return -1;
    int n=0;
    obs_source_enum_filters(s,[](obs_source_t*,obs_source_t *f,void *p){
        if(strstr(obs_source_get_id(f),"simple_glitch")) ++*static_cast<int*>(p);
    },&n);
    obs_source_release(s);return n;
}
// Report the scheduled clock independently of the captured edges. The two
// filters share a schedule, but OBS may retime a media source after filtering.
static void traceSchedule(){
    auto *source=obs_get_source_by_name("Pattern");
    if(!source)return;
    obs_source_enum_filters(source,[](obs_source_t*,obs_source_t *f,void*){
        if(strcmp(obs_source_get_id(f),sg::videoId))return;
        auto *d=obs_source_get_settings(f);
        sg::Config c;
        c.start=obs_data_get_int(d,"start");
        c.rate=int(obs_data_get_int(d,"rate"));
        c.regularity=int(obs_data_get_int(d,"regularity"));
        c.seed=uint32_t(obs_data_get_int(d,"seed"));
        obs_data_release(d);
        const int64_t end=os_gettime_ns();
        if(!c.start || c.rate<0 || c.rate>100 || c.regularity!=100)return;
        for(int64_t t=c.start;t<=end;t=sg::event(c,t).next)
            line("scheduled "+QByteArray::number(qlonglong(t)));
    },nullptr);
    obs_source_release(source);
}
template<class T> static T* find(const char *name){
    auto *v=dock->findChild<T*>(name);
    if(!v)line(QByteArray("FAIL missing ")+name);
    return v;
}
static void selectFx(int mask,bool accept=true){
    QTimer::singleShot(80,win,[mask,accept]{
        auto dialog=qobject_cast<QDialog*>(QApplication::activeModalWidget());
        if(!check(dialog!=nullptr,"settings dialog"))return;
        for(int i=0;i<11;i++){
            auto c=dialog->findChild<QCheckBox*>("sgFx"+QString::number(i));
            if(c)c->setChecked(mask&(1<<i));else check(false,"checkbox");
        }
        dialog->findChild<QLineEdit*>("sgName")->setText(accept?"Studio FX":"Discard");
        dialog->grab().save(folder+"/settings.png");
        if(accept)dialog->accept();else dialog->reject();
    });
    find<QPushButton>("sgSettings")->click();
}
static void phase(const char *label){
    line("phase "+QByteArray::number(qulonglong(os_gettime_ns()))+" "+label);
}
static void endGroup(){
    obs_remove_raw_video_callback(video,nullptr);
    obs_remove_raw_audio_callback(0,audio,nullptr);
    obs_frontend_save();
    finish();
}
static void detachVideo(obs_sceneitem_t *group,bool disable){
    if(!check(group!=nullptr,"group present"))return;
    auto *source=obs_sceneitem_get_source(group);
    obs_source_t *filter=nullptr;
    obs_source_enum_filters(source,[](obs_source_t*,obs_source_t *f,void *ptr){
        if(!strcmp(obs_source_get_id(f),sg::videoId))
            *static_cast<obs_source_t**>(ptr)=obs_source_get_ref(f);
    },&filter);
    if(!check(filter!=nullptr,"video filter present"))return;
    if(disable)obs_source_set_enabled(filter,false);
    else obs_source_filter_remove(source,filter);
    obs_source_release(filter);
}
static void groupStep(int step){
    auto *first=obs_get_source_by_name("Studio");
    auto *second=obs_get_source_by_name("Studio 2");
    auto *scene=obs_scene_from_source(second);
    auto *v=find<QComboBox>("sgVideo");
    auto *a=find<QComboBox>("sgAudio");
    auto *toggle=find<QCheckBox>("sgEnable");
    auto *group=obs_scene_find_source(scene,"Z Group");
    auto *pattern=obs_scene_find_source(obs_scene_from_source(first),"Pattern");
    bool done=false;
    if(mode=="off_restore"){
        if(step==0){
            check(!toggle->isChecked() && filters("Reference")==0,"manual detach persisted");
            phase("off moving live");
        }else if(step==1){
            v->setCurrentIndex(v->findText("Z Group"));
            toggle->click();
            phase("reenabled freeze gate");
        }else if(step==2){
            detachVideo(group,true);
            phase("disabled moving live");
        }else{
            check(!toggle->isChecked() && filters("Reference")==0,"manual disable stops pair");
            done=true;
        }
    }else if(mode=="group_restore"){
        switch(step){
        case 0:
            check(group && v->currentText()=="Z Group" && filters("Z Group")==1,"group restored");
            phase("restored freeze gate");break;
        case 1:
            if(group)obs_sceneitem_group_ungroup(group);
            phase("ungrouped moving live");break;
        case 2:{
            auto *item=obs_scene_find_source(scene,"Pattern");
            check(item && obs_scene_insert_group(scene,"Z Group",&item,1),"recreate group");
            phase("recreated moving live");break;
        }
        case 3:
            check(v->currentText()!="Z Group","missing group not retargeted");
            v->setCurrentIndex(v->findText("Z Group"));
            phase("reselected freeze gate");break;
        case 4:
            detachVideo(group,false);
            phase("detached moving live");break;
        case 5:
            find<QSlider>("sgRate")->setValue(70);
            check(!toggle->isChecked() && filters("Reference")==0,"manual detach stops pair");
            phase("edited moving live");break;
        default:done=true;
        }
    }else{
        switch(step){
        case 0:{
            auto *item=obs_scene_find_source(scene,"Pattern");
            check(item && obs_scene_insert_group(scene,"Z Group",&item,1),"create group");
            break;
        }
        case 1:
            check(v->findText("Z Group")>0 && a->findText("Z Group")<0 && v->findText("Studio")<0,"video groups only");
            v->setCurrentIndex(v->findText("Z Group"));
            check(filters("Pattern")==0 && filters("Z Group")==1,"group owns filter");
            phase("direct moving live");break;
        case 2:
            obs_frontend_set_preview_program_mode(true);
            obs_frontend_set_current_preview_scene(second);
            phase("preview moving live");break;
        case 3:{
            auto *preview=obs_frontend_get_current_preview_scene();
            check(preview==second,"preview selected");obs_source_release(preview);
            obs_frontend_set_preview_program_mode(false);
            obs_frontend_set_current_scene(second);
            phase("group freeze gate");break;
        }
        case 4:
            if(group)obs_sceneitem_set_visible(group,false);
            phase("hidden-group hidden live");break;
        case 5:
            if(group)obs_sceneitem_set_visible(group,true);
            phase("shown-group freeze gate");break;
        case 6:
            obs_frontend_set_current_scene(first);
            phase("return moving live");break;
        case 7:
            v->setCurrentIndex(v->findText("Pattern"));
            phase("input freeze gate");break;
        case 8:
            obs_sceneitem_set_visible(pattern,false);
            phase("hidden-input hidden live");break;
        case 9:
            selectFx(256);
            phase("hidden-no-visual hidden live");break;
        case 10:
            obs_sceneitem_set_visible(pattern,true);
            phase("shown-no-visual moving gate");break;
        case 11:
            v->setCurrentIndex(0);
            phase("audio-only moving gate");break;
        case 12:
            selectFx(258);
            v->setCurrentIndex(v->findText("Z Group"));
            obs_frontend_set_current_scene(second);
            phase("before-save freeze gate");break;
        default:done=true;
        }
    }
    obs_source_release(first);obs_source_release(second);
    if(done||fail)return endGroup();
    QTimer::singleShot(2600,Qt::PreciseTimer,win,[step]{groupStep(step+1);});
}
static void captureOutput(){
    video_scale_info vi{};vi.width=640;vi.height=360;vi.format=VIDEO_FORMAT_NV12;
    vi.range=VIDEO_RANGE_PARTIAL;vi.colorspace=VIDEO_CS_709;
    obs_add_raw_video_callback(&vi,video,nullptr);
    audio_convert_info ai{48000,AUDIO_FORMAT_FLOAT_PLANAR,SPEAKERS_STEREO,false};
    obs_add_raw_audio_callback(0,&ai,audio,nullptr);
}
static void run(){
    win=static_cast<QMainWindow*>(obs_frontend_get_main_window());
    dock=win->findChild<QWidget*>("sgDock");
    panel=win->findChild<QDockWidget*>("SimpleGlitchDock");
    if(!check(dock&&panel,"dock loaded"))return finish();
    panel->setFloating(false);win->addDockWidget(Qt::RightDockWidgetArea,panel);panel->show();panel->raise();
    if(mode=="restore"){
        check(dock->findChildren<QWidget*>("sgCard").size()==2,"sets restored");
        auto v=find<QComboBox>("sgVideo");
        check(v && v->currentText()=="Pattern","source restored");
        check(filters("Pattern")==1&&filters("Reference")==1,"no duplicate filters");
        return finish();
    }
    if(groupTest && mode!="group"){
        if(!check(dock->findChildren<QWidget*>("sgCard").size()==1,"one set restored"))return finish();
        captureOutput();
        return groupStep(0);
    }
    find<QPushButton>("sgAdd")->click();
    auto v=find<QComboBox>("sgVideo"),a=find<QComboBox>("sgAudio");
    auto toggle=find<QCheckBox>("sgEnable");
    if(!check(v&&a&&toggle&&v->findText("Pattern")>0 && a->findText("Reference")>0,"inputs"))return finish();
    v->setCurrentIndex(v->findText("Pattern"));
    check(filters("Pattern")==1,"video only");
    v->setCurrentIndex(0);
    a->setCurrentIndex(a->findText(mode=="single"?"Pattern":"Reference"));
    check(filters("Pattern")+filters("Reference")==1,"audio only");
    v->setCurrentIndex(v->findText("Pattern"));
    check(filters("Pattern")+filters("Reference")==2,"linked");
    toggle->click();check(filters("Pattern")+filters("Reference")==0,"stop");
    toggle->click();
    find<QSlider>("sgRate")->setValue(68);
    find<QSlider>("sgRegularity")->setValue(100);
    selectFx(0,false);
    check(toggle->accessibleName()!="Discard","cancel");
    selectFx(0);
    check(filters("Pattern")+filters("Reference")==0,"all off");
    selectFx(258);
    check(toggle->accessibleName()=="Studio FX","rename");
    if(mode=="run"){
        find<QPushButton>("sgAdd")->click();
        auto boxes=dock->findChildren<QComboBox*>("sgVideo");
        check(boxes.size()==2 && !(boxes.last()->model()->flags(boxes.last()->model()->index(v->currentIndex(),0))&Qt::ItemIsEnabled),"duplicate blocked");
        auto *scene=obs_get_source_by_name("Studio 2");
        if(scene){obs_frontend_set_current_scene(scene);obs_source_release(scene);}
        panel->hide();
        check(filters("Pattern")==1,"scene change");
        panel->show();panel->raise();
    }
    if(mode=="baseline")toggle->click();
    if(mode=="all"){
        find<QSlider>("sgRate")->setValue(96);
        for(int i=0;i<12;i++){
            QTimer::singleShot(100+i*1450,win,[i]{
                testIndex=-1;
                int mask=i<11?(1<<i):2047;
                selectFx(mask);
                check(filters("Pattern")==int(i<7||i==11),"video assignment");
                check(filters("Reference")==int(i>=7),"audio assignment");
                testIndex=i;
            });
        }
    }
    if(mode=="baseline"||mode=="sync"){
        obs_frontend_recording_start();
        auto cpu=os_cpu_usage_info_start();
        auto skipped=obs_get_lagged_frames();
        QTimer::singleShot(6100,win,[cpu,skipped]{
            check(obs_frontend_recording_active(),"recording");
            line("cpu "+QByteArray::number(os_cpu_usage_info_query(cpu))+" lagged "+QByteArray::number(obs_get_lagged_frames()-skipped));
            os_cpu_usage_info_destroy(cpu);
            obs_frontend_recording_stop();
        });
    }
    captureOutput();
    if(groupTest)return groupStep(0);
    QTimer::singleShot(750,win,[]{
        dock->grab().save(folder+"/dock.png");
        if(mode=="run"){
            auto *scene=obs_get_source_by_name("Studio");
            if(scene){obs_frontend_set_current_scene(scene);obs_source_release(scene);}
        }
    });
    QTimer::singleShot(mode=="all"?18300:7500,win,[]{
        obs_remove_raw_video_callback(video,nullptr);
        obs_remove_raw_audio_callback(0,audio,nullptr);
        if(mode=="sync"||mode=="single"||mode=="offset")traceSchedule();
        check(countV>45 && countA>60,"raw output");
        check(filters("Pattern")+filters("Reference")==((mode=="baseline")?0:2),"filter count");
        if(mode=="all"){
            for(int i=0;i<12;i++)check(frames[i]>10,"rendered");
            auto *source=obs_get_source_by_name("Pattern");
            if(source){
                obs_source_set_name(source,"Renamed");
                obs_source_release(source);
            }
            QTimer::singleShot(1100,win,[]{
                auto *vbox=find<QComboBox>("sgVideo");
                check(vbox->currentText()=="Renamed","rename source");
                auto *s=obs_get_source_by_name("Renamed");
                if(s){obs_source_set_name(s,"Removed");obs_source_remove(s);obs_source_release(s);}
                QTimer::singleShot(1100,win,[]{
                    auto *v2=find<QComboBox>("sgVideo");
                    check(v2->currentText()!="Renamed","source removed");
                    auto *other=obs_get_source_by_name("Reference");
                    if(other){obs_source_set_name(other,"Renamed");obs_source_release(other);}
                    QTimer::singleShot(1100,win,[]{
                        check(find<QComboBox>("sgVideo")->currentText()!="Renamed","missing UUID not retargeted");
                        auto *t=find<QCheckBox>("sgEnable");
                        for(int n=0;n<10;n++) t->click();
                        check(filters("Renamed")==1,"rapid on/off");
                        QTimer::singleShot(60,win,[]{
                            auto *dialog=QApplication::activeModalWidget();
                            if(!dialog){line("FAIL missing settings");return;}
                            QTimer::singleShot(60,win,[]{
                                auto *msg=qobject_cast<QMessageBox*>(QApplication::activeModalWidget());
                                if(msg)msg->button(QMessageBox::Yes)->click();
                                else line("FAIL missing confirmation");
                            });
                            dialog->findChild<QPushButton*>("sgDelete")->click();
                        });
                        find<QPushButton>("sgSettings")->click();
                        check(filters("Renamed")==0,"removed set");
                        finish();
                    });
                });
            });
            return;
        }
        obs_frontend_save();finish();
    });
}
static void frontend(obs_frontend_event ev,void*){
    if(ev==OBS_FRONTEND_EVENT_FINISHED_LOADING)QTimer::singleShot(1200,qApp,run);
    if(ev==OBS_FRONTEND_EVENT_EXIT)obs_frontend_remove_event_callback(frontend,nullptr);
}
bool obs_module_load(){
    mode=qEnvironmentVariable("SG_RUN");folder=qEnvironmentVariable("SG_OUT");
    groupTest=mode.startsWith("group")||mode=="off_restore";
    if(mode.isEmpty()||mode=="demo"||folder.isEmpty())return false;
    result.setFileName(folder+"/"+mode+".txt");
    if(!result.open(QIODevice::WriteOnly|QIODevice::Truncate))return false;
    obs_frontend_add_event_callback(frontend,nullptr);return true;
}
