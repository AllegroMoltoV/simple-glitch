// SPDX-License-Identifier: GPL-2.0-or-later
#include "filters.hpp"
#include <obs-frontend-api.h>
#include <util/platform.h>
#include <QApplication>
#include <QCheckBox>
#include <QComboBox>
#include <QDialog>
#include <QDialogButtonBox>
#include <QDockWidget>
#include <QFormLayout>
#include <QGroupBox>
#include <QJsonArray>
#include <QJsonDocument>
#include <QJsonObject>
#include <QLabel>
#include <QLineEdit>
#include <QMessageBox>
#include <QPointer>
#include <QPushButton>
#include <QScrollArea>
#include <QSlider>
#include <QStandardItemModel>
#include <QTimer>
#include <QUuid>
#include <QVBoxLayout>
#include <QStyle>
#include <cstring>
#include <map>
#include <set>

OBS_DECLARE_MODULE()
OBS_MODULE_USE_DEFAULT_LOCALE("simple-glitch","en-US")
MODULE_EXPORT const char *obs_module_description(void){return "Simple Glitch — synchronized video and audio effects";}

namespace sg {
static QString trS(const char *k){return QString::fromUtf8(obs_module_text(k));}
static QString uuid(){return QUuid::createUuid().toString(QUuid::WithoutBraces);}
struct Set {
    QString id=uuid(),name,source[2];
    bool enabled=true;
    Config conf;
    int64_t revision=0;
    bool attached[2]{};
    void touch(){
        revision=os_gettime_ns();
        if(!conf.start) conf.start=revision+120*ms;
        conf.seed=QUuid(id).data1;
    }
    QJsonObject json()const{
        return {{"id",id},{"name",name},{"video",source[0]},{"audio",source[1]},
                {"enabled",enabled},{"rate",conf.rate},{"regularity",conf.regularity},{"mask",conf.mask}};
    }
    void load(QJsonObject o){
        id=o["id"].toString(id);name=o["name"].toString();
        enabled=o["enabled"].toBool(true);
        source[0]=o["video"].toString();source[1]=o["audio"].toString();
        conf.rate=std::clamp(o["rate"].toInt(35),0,100);
        conf.regularity=std::clamp(o["regularity"].toInt(40),0,100);
        conf.mask=o["mask"].toInt(All)&All;
        touch();
    }
};
struct Input {
    QString id,name;
    uint32_t flags;
    bool operator==(const Input &a) const {return id==a.id && name==a.name && flags==a.flags;}
};
using Inputs=std::vector<Input>;
static bool collect(void *ptr,obs_source_t *s){
    const bool group=obs_source_is_group(s);
    if(obs_source_removed(s)||(!group && obs_source_get_type(s)!=OBS_SOURCE_TYPE_INPUT)) return true;
    auto flags=group?OBS_SOURCE_VIDEO:obs_source_get_output_flags(s);
    if(flags&(OBS_SOURCE_VIDEO|OBS_SOURCE_AUDIO))
        static_cast<Inputs*>(ptr)->push_back({obs_source_get_uuid(s),obs_source_get_name(s),flags});
    return true;
}
static const char *kind(int n){return n?audioId:videoId;}
static int allowed(int n){return n?Sound:Visual;}
static void listOwned(obs_source_t*,obs_source_t *f,void *ptr){
    auto id=obs_source_get_id(f);
    if(!strcmp(id,videoId)||!strcmp(id,audioId))
        static_cast<std::vector<obs_source_t*>*>(ptr)->push_back(obs_source_get_ref(f));
}
static void configure(obs_source_t *source,Set &s,int n,obs_source_t *filter){
    obs_data_t *d=obs_data_create();
    obs_data_set_string(d,"set",s.id.toUtf8().constData());
    obs_data_set_int(d,"rate",s.conf.rate);
    obs_data_set_int(d,"regularity",s.conf.regularity);
    obs_data_set_int(d,"seed",s.conf.seed);
    obs_data_set_int(d,"mask",s.conf.mask);
    obs_data_set_int(d,"start",s.conf.start);
    obs_data_set_int(d,"revision",s.revision);
    if(n==1) obs_data_set_string(d,"video_uuid",s.source[0].toUtf8().constData());
    if(filter) obs_source_update(filter,d);
    else{
        QByteArray name="Simple Glitch · "+trS(n?"Audio":"Video").toUtf8();
        filter=obs_source_create(kind(n),name.constData(),d,nullptr);
        if(filter){
            if(n==1) obs_source_update(filter,d);
            obs_source_filter_add(source,filter);
            s.attached[n]=obs_filter_get_parent(filter)==source;
            obs_source_release(filter);
        }
    }
    obs_data_release(d);
}
class Dock;
class Card:public QFrame {
public:
    Dock *dock;
    Set s;
    QComboBox *choice[2];
    QLabel *status,*help;
    QCheckBox *toggle;
    QPushButton *gear;
    Card(Dock *parent,Set model);
    void populate();
    void refresh();
    void edit();
};
class Dock:public QWidget {
public:
    Inputs inputs;
    std::vector<Card*> cards;
    QVBoxLayout *items;
    QLabel *empty;
    bool ready=false,busy=false;
    QTimer timer;
    Dock(){
        setObjectName("sgDock");
        auto box=new QVBoxLayout(this);
        box->setContentsMargins(6,6,6,6);
        auto header=new QHBoxLayout;
        auto icon=new QLabel;
        char *path=obs_module_file("icon.svg");
        if(path) icon->setPixmap(QIcon(QString::fromUtf8(path)).pixmap(24,24));
        bfree(path);
        header->addWidget(icon);
        auto add=new QPushButton("+  "+trS("Add"));
        add->setObjectName("sgAdd");
        header->addWidget(add,1);
        box->addLayout(header);
        auto scroll=new QScrollArea;
        scroll->setWidgetResizable(true);
        scroll->setFrameShape(QFrame::NoFrame);
        auto inside=new QWidget;
        items=new QVBoxLayout(inside);
        items->setContentsMargins(1,1,1,1);
        empty=new QLabel(trS("Empty"));empty->setWordWrap(true);
        items->addWidget(empty);items->addStretch();
        scroll->setWidget(inside);
        box->addWidget(scroll);
        connect(add,&QPushButton::clicked,this,[this,scroll]{
            Set s;int number=1;
            do{s.name=trS("Set")+" "+QString::number(number++);}
            while(std::any_of(cards.begin(),cards.end(),[&](Card *c){return c->s.name==s.name;}));
            s.touch();auto c=insert(s);sync(true);obs_frontend_save();
            QTimer::singleShot(0,c,[scroll,c]{scroll->ensureWidgetVisible(c);});
        });
        connect(&timer,&QTimer::timeout,this,[this]{sync(false);});
        timer.start(750);
    }
    Card *insert(Set s){
        auto *c=new Card(this,s);cards.push_back(c);
        items->insertWidget(items->count()-1,c);
        empty->hide();return c;
    }
    void clear(){
        ready=false;
        for(auto c:cards){items->removeWidget(c);c->hide();c->deleteLater();}
        cards.clear();inputs.clear();empty->show();
    }
    void remove(Card *c){
        cards.erase(std::remove(cards.begin(),cards.end(),c),cards.end());
        items->removeWidget(c);c->hide();c->deleteLater();
        empty->setVisible(cards.empty());sync(true);obs_frontend_save();
    }
    bool used(const QString &id,int n,Card *except){
        for(auto *c:cards) if(c!=except && c->s.source[n]==id) return true;
        return false;
    }
    void sync(bool rebuild){
        if(!ready||busy)return;
        busy=true;
        Inputs list;
        obs_enum_sources(collect,&list);
        std::sort(list.begin(),list.end(),[](auto &a,auto &b){return a.name<b.name;});
        const bool changed=list!=inputs;
        if(changed){inputs=list;rebuild=true;}
        bool detached=false;
        // Enumerate first. Never modify the OBS filter chain from its locked callback.
        for(const auto &i:inputs){
            auto source=obs_get_source_by_uuid(i.id.toUtf8().constData());
            if(!source)continue;
            std::vector<obs_source_t*> filters;
            obs_source_enum_filters(source,listOwned,&filters);
            for(int n=0;n<2;n++){
                Set *owner=nullptr;
                for(auto *c:cards) if(c->s.source[n]==i.id){owner=&c->s;break;}
                bool want=owner && owner->enabled && (owner->conf.mask&allowed(n));
                bool found=false,disabled=false;
                for(auto f:filters){
                    if(strcmp(obs_source_get_id(f),kind(n)))continue;
                    auto d=obs_source_get_settings(f);
                    if(want && !found && !disabled && owner->id==obs_data_get_string(d,"set")){
                        found=obs_source_enabled(f);
                        disabled=!found;
                        if(disabled)obs_source_filter_remove(source,f);
                        else if(!owner->attached[n] || owner->revision!=obs_data_get_int(d,"revision")
                                || (n==1 && changed && !owner->source[0].isEmpty()))
                            configure(source,*owner,n,f);
                    }else obs_source_filter_remove(source,f);
                    obs_data_release(d);
                }
                if(want && !found && (disabled || owner->attached[n])){
                    // Losing the video filter must never implicitly select audio-only mode.
                    if(n==0 && !owner->source[1].isEmpty())owner->enabled=false;
                    detached=true;
                    owner->source[n].clear();want=false;rebuild=true;
                }
                if(owner) owner->attached[n]=want&&found;
                if(want&&!found) configure(source,*owner,n,nullptr);
            }
            for(auto *f:filters) obs_source_release(f);
            obs_source_release(source);
        }
        for(auto *c:cards){if(rebuild)c->populate();c->refresh();}
        busy=false;
        if(detached){
            // The audio source may already have been visited in this pass.
            sync(false);
            obs_frontend_save();
        }
    }
};
Card::Card(Dock *parent,Set model):dock(parent),s(model){
    setObjectName("sgCard");
    setFrameShape(QFrame::StyledPanel);
    auto outer=new QVBoxLayout(this);
    outer->setContentsMargins(7,7,7,7);
    auto top=new QHBoxLayout;
    toggle=new QCheckBox;toggle->setSizePolicy(QSizePolicy::Ignored,QSizePolicy::Fixed);toggle->setChecked(s.enabled);toggle->setObjectName("sgEnable");
    status=new QLabel;
    gear=new QPushButton(trS("Settings"));
    gear->setObjectName("sgSettings");gear->setToolTip(trS("Settings"));
    gear->setAccessibleName(trS("Settings")); gear->setMinimumWidth(58);
    top->addWidget(toggle,1);top->addWidget(status);top->addWidget(gear);outer->addLayout(top);
    auto grid=new QGridLayout;
    grid->setColumnStretch(1,1);
    outer->addLayout(grid);
    for(int n=0;n<2;n++){
        auto b=choice[n]=new QComboBox;
        b->setObjectName(n?"sgAudio":"sgVideo");
        b->setSizeAdjustPolicy(QComboBox::AdjustToMinimumContentsLengthWithIcon);
        b->setMinimumContentsLength(5);
        b->setSizePolicy(QSizePolicy::Ignored,QSizePolicy::Fixed);
        auto label=new QLabel(trS(n?"Audio":"Video"));
        label->setBuddy(b);b->setAccessibleName(label->text());
        grid->addWidget(label,n,0);grid->addWidget(b,n,1);
        connect(b,&QComboBox::currentIndexChanged,this,[this,n,b](int k){
            if(k<0||!dock->ready)return;
            s.source[n]=b->currentData().toString();s.attached[n]=false;
            s.touch();dock->sync(true);obs_frontend_save();
        });
    }
    auto timing=new QGridLayout;
    timing->setColumnStretch(1,1);
    outer->addLayout(timing);
    for(int n=0;n<2;n++){
        auto slider=new QSlider(Qt::Horizontal);
        slider->setRange(0,100);
        slider->setValue(n?s.conf.regularity:s.conf.rate);
        slider->setToolTip(trS(n?"Timing":"Rate"));
        slider->setObjectName(n?"sgRegularity":"sgRate");
        auto title=new QLabel(trS(n?"Regularity":"Frequency"));
        title->setBuddy(slider);slider->setAccessibleName(title->text());
        slider->setAccessibleDescription(slider->toolTip());
        auto left=new QLabel(trS(n?"Random":"Less"));
        auto right=new QLabel(trS(n?"Even":"More"));
        timing->addWidget(title,2*n,0,1,3);
        timing->addWidget(left,2*n+1,0,Qt::AlignLeft);
        timing->addWidget(slider,2*n+1,1);
        timing->addWidget(right,2*n+1,2,Qt::AlignRight);
        connect(slider,&QSlider::valueChanged,this,[this,n](int x){
            (n?s.conf.regularity:s.conf.rate)=x;
            s.touch();dock->sync(false);obs_frontend_save();
        });
    }
    help=new QLabel;help->setWordWrap(true);outer->addWidget(help);
    connect(toggle,&QCheckBox::toggled,this,[this](bool on){
        s.enabled=on;s.conf.start=0;s.touch();dock->sync(false);obs_frontend_save();
    });
    connect(gear,&QPushButton::clicked,this,[this]{edit();});
}
void Card::populate(){
    for(int n=0;n<2;n++){
        auto *b=choice[n];
        QSignalBlocker lock(b);b->clear();b->addItem(trS("None"),QString());
        for(auto &i:dock->inputs){
            if(!(i.flags&(n?OBS_SOURCE_AUDIO:OBS_SOURCE_VIDEO)))continue;
            bool taken=dock->used(i.id,n,this);
            b->addItem(i.name+(taken?" · "+trS("Used"):""),i.id);
            auto *m=qobject_cast<QStandardItemModel*>(b->model());
            if(taken&&m)m->item(b->count()-1)->setEnabled(false);
        }
        int index=b->findData(s.source[n]);
        if(index<0 && !s.source[n].isEmpty()){
            b->addItem(trS("Missing"),s.source[n]);index=b->count()-1;
        }
        b->setCurrentIndex(std::max(index,0));b->setToolTip(b->currentText());
    }
}
void Card::refresh(){
    QSignalBlocker lock(toggle);
    toggle->setChecked(s.enabled);
    toggle->setToolTip(s.name);toggle->setAccessibleName(s.name);
    toggle->setText(toggle->fontMetrics().elidedText(s.name,Qt::ElideRight,std::max(65,toggle->width()-27)));
    bool live=false,missing=false;
    for(int n=0;n<2;n++){
        if(s.source[n].isEmpty())continue;
        bool present=std::any_of(dock->inputs.begin(),dock->inputs.end(),[&](auto &i){return i.id==s.source[n];});
        missing|=!present;live|=present&&s.attached[n];
    }
    status->setText(trS(!s.enabled?"Off":live?"On":"Idle"));
    QString hint;
    if(missing)hint=trS("Missing");
    else if(!live&&s.enabled) hint=trS(s.source[0].isEmpty()&&s.source[1].isEmpty()?"Hint":"NoEffects");
    help->setText(hint);help->setVisible(!hint.isEmpty());
}
void Card::edit(){
    QDialog d(dock);d.setWindowTitle(trS("Title")+" · "+trS("Settings"));
    QPointer<Card> guard(this);
    auto outer=new QVBoxLayout(&d);
    auto form=new QFormLayout;
    auto name=new QLineEdit(s.name);name->setMaxLength(50);name->setObjectName("sgName");
    form->addRow(trS("Name"),name);outer->addLayout(form);
    outer->addWidget(new QLabel(trS("Choose")));
    auto lists=new QHBoxLayout;
    outer->addLayout(lists);
    const char *keys[]={"Stutter","Freeze","Reverse","Shift","Block","RGB","Poster","Stutter","Gate","Reverse","Crush"};
    QCheckBox *checks[11];
    for(int n=0;n<2;n++){
        auto g=new QGroupBox(trS(n?"AudioFX":"VideoFX"));
        auto column=new QVBoxLayout(g);
        for(int k=n?7:0;k<(n?11:7);k++){
            auto *box=checks[k]=new QCheckBox(trS(keys[k]));
            box->setObjectName("sgFx"+QString::number(k));
            box->setChecked(s.conf.mask&(1<<k));column->addWidget(box);
        }
        column->addStretch();lists->addWidget(g);
    }
    auto buttons=new QDialogButtonBox;
    auto del=new QPushButton(trS("Remove"));
    auto foot=new QHBoxLayout;
    foot->addWidget(del);foot->addStretch();foot->addSpacing(20);foot->addWidget(buttons);
    del->setObjectName("sgDelete");
    buttons->addButton(trS("Cancel"),QDialogButtonBox::RejectRole);
    auto ok=buttons->addButton(trS("Apply"),QDialogButtonBox::AcceptRole);
    ok->setDefault(true);outer->addLayout(foot);
    connect(del,&QPushButton::clicked,&d,[&d]{
        if(QMessageBox::question(&d,trS("Remove"),trS("Delete"),QMessageBox::Yes|QMessageBox::No,QMessageBox::No)==QMessageBox::Yes)d.done(2);
    });
    connect(buttons,&QDialogButtonBox::accepted,&d,&QDialog::accept);
    connect(buttons,&QDialogButtonBox::rejected,&d,&QDialog::reject);
    int result=d.exec();
    if(!guard)return;
    if(result==2){dock->remove(this);return;}
    if(result!=QDialog::Accepted)return;
    if(!name->text().trimmed().isEmpty())s.name=name->text().trimmed();
    s.conf.mask=0;
    for(int i=0;i<11;i++)if(checks[i]->isChecked())s.conf.mask|=1<<i;
    s.touch();dock->sync(false);obs_frontend_save();
}
static QPointer<Dock> ui;
static void save(obs_data_t *data,bool saving,void*){
    if(!ui)return;
    if(saving){
        if(!ui->ready)return;
        QJsonArray values;
        for(auto *c:ui->cards)values.append(c->s.json());
        obs_data_set_string(data,"simple-glitch",QJsonDocument(values).toJson(QJsonDocument::Compact).constData());
    }else{
        ui->clear();
        auto values=QJsonDocument::fromJson(obs_data_get_string(data,"simple-glitch")).array();
        for(auto o:values){Set s;s.load(o.toObject());ui->insert(s);}
        ui->ready=true;ui->sync(true);
    }
}
static void frontend(obs_frontend_event ev,void*){
    if(!ui)return;
    if(ev==OBS_FRONTEND_EVENT_SCENE_COLLECTION_CLEANUP)ui->clear();
    if(ev==OBS_FRONTEND_EVENT_FINISHED_LOADING || ev==OBS_FRONTEND_EVENT_SCENE_COLLECTION_CHANGED){
        ui->ready=true;ui->sync(true);
    }
    if(ev==OBS_FRONTEND_EVENT_EXIT){
        ui->ready=false;ui->timer.stop();
        obs_frontend_remove_save_callback(save,nullptr);
        obs_frontend_remove_event_callback(frontend,nullptr);
    }
}
}
bool obs_module_load(){
    sg::registerFilters();
    if(!qobject_cast<QApplication*>(QCoreApplication::instance()))return true;
    auto *widget=new sg::Dock;
    if(!obs_frontend_add_dock_by_id("SimpleGlitchDock",obs_module_text("Title"),widget)){delete widget;return false;}
    sg::ui=widget;
    obs_frontend_add_save_callback(sg::save,nullptr);
    obs_frontend_add_event_callback(sg::frontend,nullptr);
    return true;
}
