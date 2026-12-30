// TP HD USA Rev 2 J2D button pictures. Cached GX2 display lists keep image addresses, so a picture is replaced where the renderer
// binds it (texture_words): with one of our own (glyph_art.h) in its own size and format, the game's memory left alone.
// An address alone does not tell a button's picture: the game loads others (items, rupees, faces) into memory that buttons have
// left. A picture is replaced only while its memory holds, byte for byte, the button's picture of the size and format bound.
#include "button_glyphs.h"
#include "button_prompts.h"
#include "glyph_art.h"
#include "prompt_art.h"
#include "prompt_resources.h"
#include "runtime.h"
#include "savestate.h"
#include "cemu_shim.h"
#include "gx2_texture_regs.h"
#include <array>
#include <map>
#include <mutex>
#include <cstring>
#include <atomic>
#include <set>

extern "C" {
void f_02B8BAF8_orig(Cpu*);void f_02B8BB88_orig(Cpu*);void f_02BA6218_orig(Cpu*);
void f_02BDC0B0_orig(Cpu*);void f_02BE6F60_orig(Cpu*);void f_02BE78C4_orig(Cpu*);
}
namespace {
struct Resource {std::string name;std::array<uint8_t,32> header;bool fresh=true;};  // fresh: loaded since the last look
struct Picture {uint32_t image=0,pitch=0,w=0,h=0;};
struct Sheet {
    uint32_t image=0,texture=0,w=0,h=0,format=0;
    std::string name,applied;
    std::vector<uint8_t> bytes;  // the button's own picture, as the game has it in memory
    Picture shown;               // image 0: nothing to show in its place
};
std::mutex mutex;
std::map<uint32_t,Resource> resources;                      // by the resource's address
std::map<uint32_t,Sheet> sheets;                            // the same
std::map<uint32_t,uint32_t> by_image;                       // a picture's address: its resource's
std::map<std::string,std::vector<std::vector<uint8_t>>> known;  // what each button's picture was when it was loaded
std::map<std::string,Picture> variants;
prompt_art::Font font;
uint32_t font_at=0;                                         // where the game had it
std::atomic<bool> any{false};
size_t made_bytes=0;
bool tracing(){static const bool on=getenv("TPHD_GLYPH_TRACE")!=nullptr;return on;}
uint32_t image_base(const GX2Surface& surface) {
    const uint32_t image=surface.imagePtr;
    return Latte::TM_IsMacroTiled(surface.tileMode)?image&~0x700u:image;
}
void forget(uint32_t p){
    const auto it=sheets.find(p);if(it==sheets.end())return;
    if(const auto b=by_image.find(it->second.image);b!=by_image.end()&&b->second==p)by_image.erase(b);
    sheets.erase(it);any.store(!by_image.empty(),std::memory_order_release);
}

// a caption the button letters do not have ("Enter"), in the game's own font, over a picture made without a mark
void write_caption(std::vector<uint8_t>& rgba,int w,int h,const prompt_art::Mask& text,float fill_x,float fill_y,bool plate,uint8_t ink){
    const float scale=std::min(w*fill_x/(text.width+2),h*fill_y/(text.height+2));
    for(int y=0;y<h;++y)for(int x=0;x<w;++x){
        const float a=std::clamp(text.sample((x+.5f-w*.5f)/scale+text.width*.5f-.5f,(y+.5f-h*.5f)/scale+text.height*.5f-.5f)/255,0.f,1.f);
        auto* p=&rgba[(size_t(y)*w+x)*4];
        if(!plate){p[0]=p[1]=p[2]=255;p[3]=uint8_t(std::lround(a*255));continue;}
        for(int n=0;n<3;++n)p[n]=uint8_t(std::lround(p[n]+(ink-p[n])*a));
    }
}
std::vector<uint8_t> render(const button_prompts::Prompt& prompt,const button_prompts::ResourceRule& rule,int w,int h){
    using namespace input_map;using button_prompts::HudBadge;using button_prompts::Style;using glyph_art::Mark;using glyph_art::Shape;
    glyph_art::Look look;
    const int in=prompt.input;
    const bool pad=prompt.style!=Style::Keyboard,face=pad&&in>=kPadA&&in<=kPadY;
    look.dimmed=rule.dimmed;look.light=prompt.style==Style::Nintendo;look.text=prompt.caption;
    look.shape=!pad?Shape::Key:in==kPadLB||in==kPadRB?Shape::Bumper:in==kPadLT||in==kPadRT?Shape::Trigger:Shape::Round;
    if(face&&prompt.style==Style::Xbox)look.ink=glyph_art::kXbox[in-kPadA];
    if(face&&prompt.style==Style::PlayStation)look.ink=glyph_art::kPlayStation[in-kPadA],look.mark=Mark(int(Mark::Cross)+in-kPadA);
    if(pad&&in==kPadMenu)look.mark=Mark::Menu;
    if(pad&&in==kPadOptions&&prompt.style!=Style::PlayStation)look.mark=Mark::View;
    if(pad&&prompt.style==Style::Nintendo&&(in==kPadMenu||in==kPadOptions))look.mark=Mark::Text,look.text=in==kPadMenu?"+":"-";
    for(const auto& [caption,mark]:{std::pair{"Up",Mark::Up},{"Down",Mark::Down},{"Left",Mark::Left},{"Right",Mark::Right}})
        if(prompt.caption==caption)look.mark=mark;
    const bool plate=rule.framed;
    // the native HD button pictures' own margins; the long, low shoulder buttons are in square ones too
    float fx=1,fy=1;
    if(plate){
        fx=.92f,fy=.92f;
        if(rule.badge==HudBadge::Face)fx=.81f,fy=.83f;
        if(rule.badge==HudBadge::Bumper||rule.badge==HudBadge::Trigger)fx=.99f,fy=.83f;
        if(rule.badge==HudBadge::Shoulder)fx=w*10>h*18?.80f:.72f,fy=w*10>h*18?.74f:.57f;  // a shadow all round
        else if(look.shape==Shape::Bumper)fy=std::min(fy,.60f);
        if(look.shape==Shape::Round)fx=fy=std::min(fx,fy);
    }else look.ink={1,1,1},look.dimmed=false;  // a letter alone: the game colours it
    const bool own=look.mark!=Mark::Text||glyph_art::drawable(look.text);
    prompt_art::Mask text;
    if(!own){
        text=font.caption(prompt.caption);if(text.pixels.empty())return {};
        look.mark=Mark::None;
    }
    auto rgba=glyph_art::draw(look,w,h,fx,fy,plate);
    if(!own&&!rgba.empty())write_caption(rgba,w,h,text,plate?fx*.8f:.96f,plate?fy*.5f:.9f,plate,look.light?34:look.dimmed?132:240);
    if(!plate)for(size_t i=0;i<rgba.size();i+=4)rgba[i]=rgba[i+1]=rgba[i+2]=rgba[i+3];  // an intensity picture, as the game's
    return rgba;
}
std::string name_at(uint32_t p){std::string s;if(p)for(int n=0;n<255;++n){char c=ld8(p+n);if(!c)break;s+=c;}return s;}
uint32_t native_texture(uint32_t image){
    for(uint32_t slot=(image>>5)&4095,n=0;n<4096;++n,slot=(slot+1)&4095){
        const auto key=ld32(0x1028595C+slot*4);if(!key)break;
        if(key==(image&~31u)){const auto h=ld32(0x1028995C+slot*4),pool=ld32(0x1012CABC);return h<4095&&pool?pool+h*168:0;}
    }
    return 0;
}
void loaded(uint32_t p,const std::string& name){
    if(!p)return;std::lock_guard lock(mutex);
    if(auto old=resources.find(p);old!=resources.end()&&(old->second.name!=name||memcmp(old->second.header.data(),mem::ptr(p),32)))forget(p);
    if(name=="rodan_b_24_22.bfn"&&!font.ready()&&ld32(p)==0x464F4E54){
        const auto size=ld32(p+8);if(size>=32&&size<=8*1024*1024&&uint64_t(p)+size<=mem::kMem2End)font.load({mem::ptr(p),size}),font_at=p;
    }
    if(button_prompts::resource_rule(name).action<0){resources.erase(p);return;}
    Resource r{name,{}};memcpy(r.header.data(),mem::ptr(p),32);resources.insert_or_assign(p,std::move(r));
}
// Is what the memory holds now this button's picture? What was there when the button was loaded is remembered by its name; at
// any later time, the same must be there.
bool genuine(const std::string& name,const std::vector<uint8_t>& bytes,bool fresh){
    auto& list=known[name];
    for(const auto& k:list)if(k==bytes)return true;
    if(!list.empty()&&(!fresh||list.size()>=8))return false;
    list.push_back(bytes);return true;
}
}
namespace button_glyphs {
const uint32_t* texture_words(const uint32_t* w,std::array<uint32_t,7>& own){
    if(!any.load(std::memory_order_acquire))return w;
    Latte::LATTE_SQ_TEX_RESOURCE_WORD0_N w0;Latte::LATTE_SQ_TEX_RESOURCE_WORD1_N w1;
    memcpy(&w0,&w[0],4);memcpy(&w1,&w[1],4);
    uint32_t image=w[2]<<8;if(Latte::TM_IsMacroTiled(w0.get_TILE_MODE()))image&=~0x700u;
    std::lock_guard lock(mutex);
    const auto b=by_image.find(image);if(b==by_image.end())return w;
    const Sheet& s=sheets.at(b->second);
    const bool same=s.shown.image&&w0.get_DIM()==Latte::E_DIM::DIM_2D&&uint32_t(w0.get_WIDTH())+1==s.w&&uint32_t(w1.get_HEIGHT())+1==s.h&&
        uint32_t(w1.get_DATA_FORMAT())==s.format&&!memcmp(mem::ptr(image),s.bytes.data(),s.bytes.size());
    if(tracing()){
        static std::set<std::pair<std::string,bool>> logged;
        if(logged.size()<256&&logged.emplace(s.name,same).second)
            LOG("[glyph] %s %08X %ux%u: %s",s.name.c_str(),image,uint32_t(w0.get_WIDTH())+1,uint32_t(w1.get_HEIGHT())+1,same?"replaced":"another picture is here now, left alone");
    }
    if(!same)return w;
    const uint32_t dim=uint32_t(Latte::E_DIM::DIM_2D),tile=uint32_t(Latte::E_HWTILEMODE::TM_LINEAR_ALIGNED);
    own[0]=dim|tile<<3|(s.shown.pitch/8-1)<<8|(s.shown.w-1)<<19;
    own[1]=(s.shown.h-1)|uint32_t(Latte::E_HWFMT::HWFMT_8_8_8_8)<<26;
    own[2]=s.shown.image>>8;own[3]=0;
    own[4]=(w[4]&0x0800u)|0u<<16|1u<<19|2u<<22|3u<<25;  // unsigned, as large as it is, red green blue alpha
    own[5]=0;own[6]=w[6];
    return own.data();
}
void refresh(float scale){
    std::lock_guard lock(mutex);const auto m=input_map::current();const auto family=button_prompts::active_device().family;
    if(button_prompts::style(m,family)==button_prompts::Style::Original){
        if(tracing()&&!sheets.empty())LOG("[glyph] the game's own buttons again (%zu)",sheets.size());
        sheets.clear();by_image.clear();any.store(false,std::memory_order_release);
        return;
    }
    const int k=std::clamp(int(std::ceil(scale-.01f)),1,4);  // the game's pictures are made for 1080 lines
    for(auto& [p,r]:resources){
        if(memcmp(mem::ptr(p),r.header.data(),32)){forget(p);continue;}  // its memory went to something else
        const uint32_t offset=ld32(p+28),texture=native_texture(p+(offset?offset:32));if(!texture){forget(p);continue;}
        const auto& t=*reinterpret_cast<const GX2::GX2Texture*>(mem::ptr(texture));
        const auto& s=t.surface;const uint32_t image=image_base(s),size=s.imageSize,w=s.width,h=s.height,format=uint32_t(s.format.value())&63;
        if(!image||!size||size>1024*1024||w<1||h<1||w>512||h>512||s.depth!=1||s.numLevels!=1||uint64_t(image)+size>mem::kMem2End){forget(p);continue;}
        auto it=sheets.find(p);
        if(it!=sheets.end()&&(it->second.image!=image||it->second.texture!=texture||it->second.w!=w||it->second.h!=h||it->second.format!=format||it->second.bytes.size()!=size)){forget(p);it=sheets.end();}
        if(it==sheets.end()){
            std::vector<uint8_t> bytes(mem::ptr(image),mem::ptr(image)+size);
            const bool ok=genuine(r.name,bytes,r.fresh);r.fresh=false;
            if(!ok)continue;
            Sheet sheet;sheet.image=image;sheet.texture=texture;sheet.w=w;sheet.h=h;sheet.format=format;sheet.name=r.name;sheet.bytes=std::move(bytes);
            it=sheets.emplace(p,std::move(sheet)).first;by_image[image]=p;any.store(true,std::memory_order_release);
        }
        auto& sheet=it->second;
        const auto rule=button_prompts::resource_rule(r.name);const auto prompt=button_prompts::resolve(m,family,rule.action);
        const std::string key=std::to_string(int(prompt.style))+":"+std::to_string(prompt.input)+":"+prompt.caption+(rule.framed?":icon:":":letter:")+
            std::to_string(int(rule.badge))+(rule.dimmed?":dim:":":")+std::to_string(w)+"x"+std::to_string(h)+"x"+std::to_string(k)+(font.ready()?":f":"");
        if(sheet.applied==key)continue;
        auto variant=variants.find(key);
        if(variant==variants.end()){
            Picture made;made.w=std::min(w*k,1024u);made.h=std::min(h*k,1024u);made.pitch=(made.w+63)&~63u;
            const size_t bytes=size_t(made.pitch)*made.h*4;
            const auto rgba=made_bytes+bytes<=32u<<20?render(prompt,rule,made.w,made.h):std::vector<uint8_t>{};
            if(!rgba.empty()){
                made.image=mem::host_alloc(bytes,2048);made_bytes+=bytes;
                for(uint32_t y=0;y<made.h;++y)memcpy(mem::ptr(made.image)+size_t(y)*made.pitch*4,rgba.data()+size_t(y)*made.w*4,made.w*4);
                variant=variants.emplace(key,made).first;
            }
        }
        sheet.shown=variant==variants.end()?Picture{}:variant->second;  // the game's own, rather than a button that is not the player's
        if(tracing())LOG("[glyph] %s: %s, %ux%u format %X at %08X",r.name.c_str(),prompt.caption.c_str(),w,h,format,image);
        sheet.applied=key;
    }
}
void ss_save(ss::Writer& w){
    std::lock_guard lock(mutex);
    w.u32(font_at);w.u32(uint32_t(resources.size()));
    for(const auto& [p,r]:resources){w.u32(p);w.str(r.name);w.bytes(r.header.data(),32);w.u8(r.fresh);}
    w.u32(uint32_t(known.size()));
    for(const auto& [name,list]:known){
        w.str(name);w.u32(uint32_t(list.size()));
        for(const auto& k:list){w.u32(uint32_t(k.size()));w.bytes(k.data(),k.size());}
    }
}
void ss_load(ss::Reader& r){
    if(r.at_end())return;
    const uint32_t font_was=r.u32();std::map<uint32_t,Resource> had;std::map<std::string,std::vector<std::vector<uint8_t>>> pictures;
    for(uint32_t n=r.u32();n&&r.ok;--n){
        const uint32_t p=r.u32();Resource one{r.str(),{}};r.bytes(one.header.data(),32);one.fresh=r.u8()!=0;had.emplace(p,std::move(one));
    }
    for(uint32_t n=r.u32();n&&r.ok;--n){
        auto& list=pictures[r.str()];
        for(uint32_t k=r.u32();k&&r.ok;--k){
            const uint32_t size=r.u32();if(size>1024*1024){r.ok=false;break;}
            list.emplace_back(size);r.bytes(list.back().data(),size);
        }
    }
    if(!r.ok)return;
    std::lock_guard lock(mutex);
    sheets.clear();by_image.clear();any.store(false,std::memory_order_release);
    resources=std::move(had);
    for(auto& [name,list]:pictures)for(auto& k:list){auto& mine=known[name];if(std::find(mine.begin(),mine.end(),k)==mine.end())mine.push_back(std::move(k));}
    if(!font.ready()&&font_was&&font_was<mem::kMem2End-32&&ld32(font_was)==0x464F4E54){
        const auto size=ld32(font_was+8);
        if(size>=32&&size<=8*1024*1024&&uint64_t(font_was)+size<=mem::kMem2End&&font.load({mem::ptr(font_was),size}))font_at=font_was;
    }
}
}
extern "C" void hook_02B8BAF8(Cpu* c){const auto n=name_at(c->r[4]);f_02B8BAF8_orig(c);loaded(c->r[3],n);}
extern "C" void hook_02B8BB88(Cpu* c){const auto n=name_at(c->r[5]);f_02B8BB88_orig(c);loaded(c->r[3],n);}
extern "C" void hook_02BA6218(Cpu* c){const auto type=ld8(c->r[3]);const auto n=type>=2&&type<=4?name_at(c->r[3]+2):std::string{};f_02BA6218_orig(c);if(!n.empty())loaded(c->r[3],n);}
// Legacy hook entries retained for generator compatibility; HD binding uses its native table.
extern "C" void hook_02BDC0B0(Cpu* c){f_02BDC0B0_orig(c);}
extern "C" void hook_02BE6F60(Cpu* c){f_02BE6F60_orig(c);}
extern "C" void hook_02BE78C4(Cpu* c){f_02BE78C4_orig(c);}
