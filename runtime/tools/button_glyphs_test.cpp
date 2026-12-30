// The game's button pictures replaced by the player's (runtime/src/button_glyphs.cpp), and nothing else; only synthetic guest data.
#include "runtime.h"
#include "button_glyphs.h"
#include "button_prompts.h"
#include "savestate.h"
#include "cemu_shim.h"
#include "gx2_texture_regs.h"
#include <cassert>
#ifdef _WIN32
#include <windows.h>
#else
#include <sys/mman.h>
#endif
extern "C" void hook_02B8BAF8(Cpu*);
constexpr uint32_t resource=0x11000000,name=resource+0x1000,pool=resource+0x10000,image=resource+0x20000;
void log_msg(const char*,...){}
namespace mem {uint32_t host_alloc(uint32_t n,uint32_t a){static uint32_t p=kHostStart;const uint32_t q=(p+a-1)&~(a-1);p=q+n;return q;}}
extern "C" void f_02B8BAF8_orig(Cpu* c){c->r[3]=resource;}
extern "C" void f_02B8BB88_orig(Cpu*){}
extern "C" void f_02BA6218_orig(Cpu*){}
extern "C" void f_02BDC0B0_orig(Cpu*){}
extern "C" void f_02BE6F60_orig(Cpu*){}
extern "C" void f_02BE78C4_orig(Cpu*){}
void map(uint32_t start,uint32_t size){
#ifdef _WIN32
    assert(VirtualAlloc(mem::ptr(start),size,MEM_RESERVE|MEM_COMMIT,PAGE_READWRITE)==mem::ptr(start));
#else
    assert(mmap(mem::ptr(start),size,PROT_READ|PROT_WRITE,MAP_PRIVATE|MAP_ANONYMOUS,-1,0)==mem::ptr(start));
#endif
}
using Words=std::array<uint32_t,7>;
static Words bound(uint32_t at,uint32_t w,uint32_t h,Latte::E_HWFMT format=Latte::E_HWFMT::HWFMT_8_8_8_8){  // as the game binds a picture
    Words r{};
    r[0]=uint32_t(Latte::E_DIM::DIM_2D)|uint32_t(Latte::E_HWTILEMODE::TM_LINEAR_ALIGNED)<<3|(64/8-1)<<8|(w-1)<<19;
    r[1]=(h-1)|uint32_t(format)<<26;r[2]=at>>8;r[4]=0x00010203;r[6]=2u<<30;
    return r;
}
static uint32_t shown(const Words& words,Words* all=nullptr){  // the address of what is shown for it
    Words own{};const uint32_t* w=button_glyphs::texture_words(words.data(),own);
    if(all)memcpy(all->data(),w,28);
    return w[2]<<8;
}
static void set(input_map::Mapping& m,input_map::Mapping::Prompts p){m.prompts=p;input_map::set_current(m,false);button_glyphs::refresh(1);}
int main(){
    using P=input_map::Mapping::Prompts;
    map(0x10120000,65536);map(0x10280000,65536);map(resource,0x40000);map(mem::kHostStart,1<<20);
    st32(0x1012CABC,pool);st32(0x1028595C+8,0xC0000040);st32(0x1028995C+8,7);
    auto* t=reinterpret_cast<GX2::GX2Texture*>(mem::ptr(pool+7*168));
    t->surface.dim=Latte::E_DIM::DIM_2D;t->surface.width=16;t->surface.height=16;t->surface.depth=1;t->surface.numLevels=1;
    t->surface.format=Latte::E_GX2SURFFMT::R8_G8_B8_A8_UNORM;t->surface.tileMode=Latte::E_GX2TILEMODE::TM_LINEAR_SPECIAL;
    t->surface.imagePtr=image;t->surface.imageSize=1024;t->surface.pitch=16;t->compSel=0x00010203;
    memset(mem::ptr(image),0x77,1024);const std::vector<uint8_t> original(mem::ptr(image),mem::ptr(image)+1024);
    st16(resource+2,88);st16(resource+4,88);st32(resource+28,0xC0000040-resource);strcpy((char*)mem::ptr(name),"tr_b_btn_00.bti");
    Cpu c{};c.r[4]=name;hook_02B8BAF8(&c);
    auto m=input_map::Mapping::defaults();const Words button=bound(image,16,16);

    set(m,P::kOriginal);assert(shown(button)==image);
    set(m,P::kXbox);Words now;const uint32_t mine=shown(button,&now);
    assert(mine>=mem::kHostStart&&(mine&2047)==0&&!memcmp(mem::ptr(image),original.data(),1024));  // the game's memory is left alone
    assert((now[0]>>19)+1==16&&(now[1]&0x1FFF)+1==16&&now[1]>>26==0x1A&&(now[4]>>16&0xFFF)==(0u|1u<<3|2u<<6|3u<<9)&&now[6]==button[6]);
    button_glyphs::refresh(1);assert(shown(button)==mine);  // made once

    // THE FAULT (enormous B's where items should be, one over the blue rupee): the button's memory is given to another picture
    // while the button's resource is still listed. The address is the same; what is there is not.
    memset(mem::ptr(image),0x31,1024);
    assert(shown(button)==image);                                   // the same size and format: the contents tell
    button_glyphs::refresh(1);assert(shown(button)==image);         // and it does not become "the button's picture"
    memcpy(mem::ptr(image),original.data(),1024);
    assert(shown(bound(image,64,64))==image&&shown(bound(image,16,32))==image);         // another size at the address
    assert(shown(bound(image,16,16,Latte::E_HWFMT::HWFMT_BC3))==image);                // another format
    assert(shown(bound(image+0x100,16,16))==image+0x100&&shown(bound(image+0x100000,16,16))==image+0x100000);
    assert(shown(button)==mine);                                    // the button is back: replaced again
    // the button's texture entry now belongs to a picture elsewhere, with other contents: not taken for the button
    memset(mem::ptr(image+0x1000),0x52,1024);t->surface.imagePtr=image+0x1000;button_glyphs::refresh(1);
    assert(shown(bound(image+0x1000,16,16))==image+0x1000&&shown(button)==image);
    t->surface.imagePtr=image;button_glyphs::refresh(1);assert(shown(button)==mine);
    // the resource's memory went to something else: nothing at the old address is replaced, even with the old bytes
    const uint32_t header=ld32(resource);st32(resource,0x12345678);button_glyphs::refresh(1);assert(shown(button)==image);
    st32(resource,header);button_glyphs::refresh(1);assert(shown(button)==mine);
    // the resource is loaded again as a picture that is no button's
    strcpy((char*)mem::ptr(name),"im_rupee.bti");c.r[4]=name;st32(resource,0x11112222);hook_02B8BAF8(&c);button_glyphs::refresh(1);assert(shown(button)==image);
    strcpy((char*)mem::ptr(name),"tr_b_btn_00.bti");c.r[4]=name;st32(resource,header);hook_02B8BAF8(&c);button_glyphs::refresh(1);assert(shown(button)==mine);

    // the player's bindings and choice of style
    m.pad[input_map::kB]=input_map::kPadX;set(m,P::kXbox);const uint32_t x=shown(button);
    assert(x!=mine&&memcmp(mem::ptr(x),mem::ptr(mine),64*16*4));
    set(m,P::kPlayStation);const uint32_t square=shown(button);assert(square!=x&&square!=image);
    set(m,P::kNintendo);assert(shown(button)!=square&&shown(button)!=image);
    m.pad[input_map::kB]=input_map::Mapping::defaults().pad[input_map::kB];set(m,P::kXbox);assert(shown(button)==mine);  // made once
    button_glyphs::refresh(2);shown(button,&now);assert((now[0]>>19)+1==32&&(now[1]&0x1FFF)+1==32);  // sharp at 2x
    // a label no picture can be made for without the game's font: the game's own button, not a wrong one
    m.keys[input_map::kB]={input_map::kNoKey,input_map::key_from_id("Space")};set(m,P::kKeyboard);assert(shown(button)==image);
    set(m,P::kOriginal);assert(shown(button)==image&&!memcmp(original.data(),mem::ptr(image),1024));
    assert(t->surface.width==16&&t->surface.height==16&&t->surface.imagePtr==image);

    // THE FAULT (old and new buttons side by side after a save state): the game loads no button again after a state, so the list of
    // its button pictures has to come with it.
    m=input_map::Mapping::defaults();set(m,P::kXbox);assert(shown(button)==mine);
    ss::Writer state;button_glyphs::ss_save(state);
    strcpy((char*)mem::ptr(name),"im_rupee.bti");c.r[4]=name;hook_02B8BAF8(&c);button_glyphs::refresh(1);assert(shown(button)==image);  // forgotten here
    ss::Reader none(nullptr,0);button_glyphs::ss_load(none);button_glyphs::refresh(1);assert(shown(button)==image);  // a state without the list
    ss::Reader cut(state.b.data(),state.b.size()-1);button_glyphs::ss_load(cut);button_glyphs::refresh(1);assert(shown(button)==image);
    ss::Reader back(state.b.data(),state.b.size());button_glyphs::ss_load(back);assert(back.ok&&back.at_end());
    button_glyphs::refresh(1);assert(shown(button)==mine);
    memset(mem::ptr(image),0x31,1024);button_glyphs::ss_load(back=ss::Reader(state.b.data(),state.b.size()));button_glyphs::refresh(1);
    assert(shown(button)==image);  // and a picture that is not the button's is still left alone
    puts("button_glyphs_test: buttons replaced, reused memory left alone, bindings, styles, scale and Original restoration passed");
}
