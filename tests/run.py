"""Exercise actual strip logic against mock UI services and ARM view layouts."""
from pathlib import Path
import subprocess
import tempfile

src = (Path(__file__).resolve().parents[1] / "main.c").read_text()
assert "RV_SCREEN_DIALOG" not in src and "RV_MENU_NOW_PLAYING_CONTEXT" not in src
def part(start, end):
    return src[src.index(start):src.index(end)]
code = r'''
#include <assert.h>
#include <stdint.h>
#include <string.h>
#define RV_FIELD(b,o,t) (*(t*)((uint8_t*)(b)+(o)))
#define RV_METHOD(b,m,t) m
enum { OptionBarView_segment_count=0xa8, OptionBarView_segments=0xac,
       OptionBarSegment_bytes=12, OptionBarSegment_string=4,
       OptionBarView_selected=0x124, Resource_BMap=0x424d6170,
       View_property=0x44, Service_Preferences=0x6000 };
#define ActionSupportQuery 0xdeadbeef
static uint32_t barbuf[128], iconbuf[128], value, result;
static int self, show[3], commits, resets, forwarded;
static int rv_setting_get_int(int h, int k){return show[k];}
static void *PreferencesService_Get(void){return &value;}
static unsigned Preferences_get_method(void *p,unsigned k,unsigned s){
    assert(p==&value && k==0x605e && s==0x6000);return value;
}
static void Preferences_set_method(void *p,unsigned k,unsigned s,unsigned v){
    Preferences_get_method(p,k,s); value=v;
}
static void reset(void *view){ resets++; }
static uint32_t rv_hook_next(const void *next,...){forwarded++;return result;}
''' + part("enum { RepeatKey","static const struct rv_setting") + part("enum {\n    Slider", "/* Same active-layout") + r'''
static void *slider(void){return barbuf;}
static void *find_view(uint32_t id){assert(id==Icon);return iconbuf;}
static void restart_idle(uint32_t c){assert(c);}
static void finish_shuffle(uint32_t c){assert(c);commits++;}
static void BitmapView_InvalidateBitmap(void *icon){assert(icon==iconbuf);}
static void OptionBarView_SetSelected(void *b,unsigned i){assert(i<3);INDEX(b)=i;}
''' + part("static int matches","static const struct rv_hook").replace("uint32_t name","uintptr_t name").replace("uint32_t address","uintptr_t address").replace("uint32_t controller","uintptr_t controller").replace("RV_METHOD(view, 0x138, reset_fn)","reset") + r'''
int main(void){
    uintptr_t select=(uintptr_t)"HandleSelectShuffleSlider";
    uintptr_t wheel=(uintptr_t)"HandleWheelShuffleSlider";
    RV_FIELD(barbuf,0xa8,uint32_t)=3;
    RV_FIELD(iconbuf,0x40,uint32_t)=Resource_BMap;
    RV_FIELD(iconbuf,0x44,uint32_t)=ShuffleImage;
    for(int s=0;s<2;s++)for(int r=0;r<2;r++)
    for(unsigned sh=0;sh<3;sh++)for(unsigned old=0;old<3;old++)
    for(unsigned target=0;target<3;target++){
        show[1]=s;show[2]=r;value=0x605f+old;commits=resets=0;
        display(barbuf,ShuffleLabels,sh);
        enter_shuffle(1,0,NULL);
        assert(resets==(!s&&!r));
        if(!s&&!r)continue;
        result=sh;slider_ready((uintptr_t)barbuf,NULL);
        assert(matches(barbuf,s?ShuffleLabels:RepeatLabels));
        if(s)action(1,select,0,NULL);
        assert(commits==(s&&r));
        if(!r){assert(matches(barbuf,ShuffleLabels));continue;}
        assert(matches(barbuf,RepeatLabels)&&INDEX(barbuf)==old);
        assert(RV_FIELD(iconbuf,0x44,uint32_t)==RepeatImage);
        action(1,select,ActionSupportQuery,NULL);
        action(1,(uintptr_t)"HandlePushContextualMenu",0,NULL);
        assert(matches(barbuf,RepeatLabels));
        INDEX(barbuf)=target;
        int before=forwarded;
        action(1,wheel,0,NULL);
        assert(value==0x605f+target && forwarded==before);
        action(1,select,0,NULL);
        assert(matches(barbuf,ShuffleLabels)&&INDEX(barbuf)==sh);
        assert(RV_FIELD(iconbuf,0x44,uint32_t)==ShuffleImage);
    }
    display(barbuf,RepeatLabels,2);
    result=1;slider_ready((uintptr_t)barbuf,NULL);
    assert(matches(barbuf,ShuffleLabels)&&INDEX(barbuf)==1);
    LABEL(barbuf,1)=0;
    assert(!begin_repeat(barbuf,1));
}
'''
with tempfile.TemporaryDirectory() as directory:
    exe = Path(directory) / "test"
    subprocess.run(["cc", "-x", "c", "-", "-o", exe], input=code, text=True, check=True)
    subprocess.run([exe], check=True)
print("PASS: 108 mode/visibility combinations, timeout recovery and unknown layout")
