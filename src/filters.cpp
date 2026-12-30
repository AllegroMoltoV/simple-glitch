// SPDX-License-Identifier: GPL-2.0-or-later
#include "filters.hpp"
#include <util/platform.h>
#include <graphics/vec4.h>
#include <memory>
#include <atomic>
#include <cstring>
namespace sg {
struct FilterConfig:Config {
    bool linked=false;
    std::shared_ptr<obs_weak_source_t> video;
    bool audible() const {
        if(!linked)return true;
        if(!video)return false;
        auto source=obs_weak_source_get_source(video.get());
        if(!source)return false;
        bool active=!obs_source_removed(source) && obs_source_active(source);
        obs_source_release(source);
        return active;
    }
};
struct Filter {
    obs_source_t *self;
    std::shared_ptr<const FilterConfig> cfg,previous;
    Audio audio;
    int64_t correction=0, lastStamp=0, lastFrame=0;
    gs_effect_t *shader=nullptr;
    static constexpr int depth=8;
    gs_texrender_t *frames[depth]{};
    int head=-1, count=0;
    uint32_t w=0,h=0;
    void clear(){
        for(auto &f:frames) { if(f) gs_texrender_destroy(f); f=nullptr; }
        head=-1; count=0; lastFrame=0;
    }
};
static void update(void *ptr,obs_data_t *s)
{
    auto f=static_cast<Filter*>(ptr);
    FilterConfig c;
    const char *uuid=obs_data_get_string(s,"video_uuid");
    if(*uuid){
        c.linked=true;
        if(auto source=obs_get_source_by_uuid(uuid)){
            c.video.reset(obs_source_get_weak_source(source),obs_weak_source_release);
            obs_source_release(source);
        }
    }
    c.mask=int(obs_data_get_int(s,"mask"))&All;
    c.start=obs_data_get_int(s,"start");
    c.seed=uint32_t(obs_data_get_int(s,"seed"));
    c.rate=std::clamp(int(obs_data_get_int(s,"rate")),0,100);
    c.regularity=std::clamp(int(obs_data_get_int(s,"regularity")),0,100);
    if(!c.start) c.mask=0;
    std::atomic_store(&f->cfg,std::make_shared<const FilterConfig>(c));
}
static void *create(obs_data_t *s,obs_source_t *self)
{
    auto *f=new Filter;
    f->self=self;
    if(!strcmp(obs_source_get_id(self),videoId)){
        update(f,s);
        char *path=obs_module_file("effects/glitch.effect");
        obs_enter_graphics();
        if(path) f->shader=gs_effect_create_from_file(path,nullptr);
        obs_leave_graphics();
        bfree(path);
        if(!f->shader) blog(LOG_ERROR,"[simple-glitch] Failed to load glitch.effect");
    }else{
        // Saved filters can load before the scene collection and its targets.
        f->cfg=std::make_shared<const FilterConfig>();
        auto *a=obs_get_audio();
        if(a) f->audio.prepare(int(audio_output_get_sample_rate(a)),int(audio_output_get_channels(a)));
    }
    return f;
}
static void destroy(void *p){
    auto f=static_cast<Filter*>(p);
    if(f->shader){
        obs_enter_graphics();
        f->clear();
        gs_effect_destroy(f->shader);
        obs_leave_graphics();
    }
    delete f;
}
static obs_audio_data *process(void *p,obs_audio_data *a)
{
    auto &f=*static_cast<Filter*>(p);
    auto c=std::atomic_load(&f.cfg);
    auto parent=obs_filter_get_parent(f.self);
    if(!parent) return a;
    const int64_t now=os_gettime_ns(), stamp=a->timestamp;
    // OBS applies source sync after this callback. Keep device-local clocks anchored across blocks.
    if(std::abs(stamp-now)<2000*ms) f.correction=0;
    else if(!f.lastStamp || stamp<f.lastStamp || stamp-f.lastStamp>500*ms) f.correction=now-stamp;
    f.lastStamp=stamp;
    if(!c->start || !c->audible()){
        f.audio.reset();
        return a;
    }
    if(f.previous!=c){
        if(!f.previous || f.previous->video!=c->video)f.audio.reset();
        f.previous=c;
    }
    float *planes[MAX_AV_PLANES]{};
    for(int i=0;i<MAX_AV_PLANES;i++) planes[i]=reinterpret_cast<float*>(a->data[i]);
    f.audio.run(planes,int(a->frames),stamp+f.correction+obs_source_get_sync_offset(parent),*c);
    return a;
}
static bool capture(Filter &f,obs_source_t *target,int64_t time){
    auto w=obs_source_get_base_width(target),h=obs_source_get_base_height(target);
    if(!w || !h) return false;
    if(w!=f.w || h!=f.h || time-f.lastFrame>250*ms || time<f.lastFrame){
        f.clear(); f.w=w; f.h=h;
    }
    if(time==f.lastFrame && f.count) return true;
    int slot=(f.head+1)%Filter::depth;
    auto &r=f.frames[slot];
    if(!r) r=gs_texrender_create(GS_RGBA,GS_ZS_NONE);
    if(!r) return false;
    gs_texrender_reset(r);
    if(!gs_texrender_begin(r,w,h)) return false;
    gs_blend_state_push();
    gs_blend_function(GS_BLEND_ONE,GS_BLEND_ZERO);
    vec4 zero{};
    gs_clear(GS_CLEAR_COLOR,&zero,0,0);
    gs_ortho(0.f,float(w),0.f,float(h),-100.f,100.f);
    if(target==obs_filter_get_parent(f.self) && !(obs_source_get_output_flags(target)&(OBS_SOURCE_ASYNC|OBS_SOURCE_CUSTOM_DRAW)))
        obs_source_default_render(target);
    else obs_source_video_render(target);
    gs_blend_state_pop();
    gs_texrender_end(r);
    f.head=slot;
    f.count=std::min(f.count+1,Filter::depth);
    f.lastFrame=time;
    return true;
}
static void render(void *p,gs_effect_t*){
    auto &f=*static_cast<Filter*>(p);
    auto c=std::atomic_load(&f.cfg);
    auto *target=obs_filter_get_target(f.self);
    int64_t time=obs_get_video_frame_time();
    if(!target || !f.shader || !(c->mask&Visual) ){
        f.clear(); obs_source_skip_video_filter(f.self);return;
    }
    Event e=event(*c,time);
    int fx=time<e.end ? e.effects&Visual:0;
    if(!fx && !(c->mask&7)){
        if(f.count) f.clear();
        obs_source_skip_video_filter(f.self);return;
    }
    // Preserve the previous frames throughout an event even at high refresh rates.
    bool history=(fx&7) && f.count && time-f.lastFrame<250*ms &&
        f.w==obs_source_get_base_width(target) && f.h==obs_source_get_base_height(target);
    if(!history && !capture(f,target,time)){
        f.clear();obs_source_skip_video_filter(f.self);return;
    }
    int delay=0;
    if(history){
        auto frameNs=std::max<uint64_t>(video_output_get_frame_time(obs_get_video()),1);
        int step=int((time-e.begin)/frameNs);
        if(fx&Stutter) delay=std::min(2,f.count-1)-step%std::min(3,f.count);
        if(fx&Reverse) delay=std::min(step,f.count-1);
    }
    auto *tex=gs_texrender_get_texture(f.frames[(f.head+Filter::depth-delay)%Filter::depth]);
    auto *s=f.shader;
    auto set=[&](const char *name,float n){gs_effect_set_float(gs_effect_get_param_by_name(s,name),n);};
    set("shift",(fx&Shift)?0.16f:0.f);
    set("blocks",(fx&Block)?0.19f:0.f);
    set("split",(fx&RGB)?0.014f:0.f);
    set("levels",(fx&Poster)?5.f:0.f);
    set("seed",float(e.random%991)+float(time/(60*ms)%83));
    gs_effect_set_texture(gs_effect_get_param_by_name(s,"image"),tex);
    while(gs_effect_loop(s,"Draw")) gs_draw_sprite(tex,0,f.w,f.h);
}
void registerFilters(){
    obs_source_info v{};
    v.id=videoId;v.type=OBS_SOURCE_TYPE_FILTER;
    v.output_flags=OBS_SOURCE_VIDEO|OBS_SOURCE_CAP_DISABLED;
    v.get_name=[](void*){return "Simple Glitch · Video";};
    v.create=create;v.destroy=destroy;v.update=update;v.video_render=render;
    obs_register_source(&v);
    obs_source_info a{};
    a.id=audioId;a.type=OBS_SOURCE_TYPE_FILTER;
    a.output_flags=OBS_SOURCE_AUDIO|OBS_SOURCE_CAP_DISABLED;
    a.get_name=[](void*){return "Simple Glitch · Audio";};
    a.create=create;a.destroy=destroy;a.update=update;a.filter_audio=process;
    obs_register_source(&a);
}
}
