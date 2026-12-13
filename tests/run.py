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
       OptionBarView_selected=0x124, Resource_BMap=0x424d6170, Resource_Draw=0x44726177, Interface_OptionBar=0x9080,
       View_property=0x44, Service_Preferences=0x6000 };
#define RES_NowPlaying_Classic_Repeat_Image 0x0dad0869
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
''' + part("enum { RepeatKey","static const struct rv_setting") + part("enum {\n    Strip", "/* Same active-layout") + r'''
static void *slider(void){return barbuf;}
static uint32_t manager[64], layer[64], root[64], strip[64];
static int missing, other, fail_timer;
static uint32_t now, bitmap[64], context[64];
enum {View_bounds=0x80,BitmapView_context=0x15c,Bitmap_bounds=0x98,OptionBarView_width_total=0xd0};
static void Clock_ReadMicroseconds(uint32_t *out){*out=now;}
static void View_SetBounds(void *v,const int32_t *r,int redraw){
    assert(redraw); memcpy((char*)v+View_bounds,r,16);
}
static void BitmapView_LoadBitmap(void *v){assert(v==iconbuf);}
static struct rv_timer { int active; } timer;
static struct rv_timer *rv_timer_start(int h,int ms,int repeat,void (*f)(void*),void *a){
    assert(ms==15 && !repeat && !timer.active);
    if(fail_timer)return NULL;
    timer.active=1;return &timer;
}
static void rv_timer_stop(int h,struct rv_timer *t){assert(t==&timer && t->active);t->active=0;}
static void *find_view(uint32_t id){assert(id==Icon);return NULL;}
static void *UI_GetLayoutManager(void){return manager;}
static void *UI_ResolveTemplateView(void *m,unsigned id,void *out){
    assert(m==manager && id==Strip);return missing?NULL:strip;
}
static void *View_FindViewById(void *v,unsigned id){
    assert(v==strip);return id==Icon?iconbuf:barbuf;
}
static void *Object_GetInterface(void *v,unsigned id){
    assert(id==Interface_OptionBar);return other?NULL:v;
}
static void restart_idle(uint32_t c){assert(c);}
static void finish_shuffle(uint32_t c){assert(c);commits++;}
static void BitmapView_InvalidateBitmap(void *icon){assert(icon==iconbuf);}
static void OptionBarView_SetSelected(void *b,unsigned i){assert(i<3);INDEX(b)=i;}
''' + part("static int matches","static const struct rv_hook").replace("uint32_t name","uintptr_t name").replace("uint32_t address","uintptr_t address").replace("uint32_t controller","uintptr_t controller").replace("RV_METHOD(view, 0x138, reset_fn)","reset") + r'''
int main(void){
    uintptr_t select=(uintptr_t)"HandleSelectShuffleSlider";
    uintptr_t wheel=(uintptr_t)"HandleWheelShuffleSlider";
    RV_FIELD(barbuf,0xa8,uint32_t)=3;
    BOUNDS(barbuf)=(Rect){6,62,36,258};
    BOUNDS(iconbuf)=(Rect){2,12,28,40};
    RV_FIELD(iconbuf,BitmapView_context,void *)=context;
    RV_FIELD(context,0x1c,void *)=bitmap;
    RV_FIELD(bitmap,Bitmap_bounds,Rect)=(Rect){0,0,12,18};
    RV_FIELD(barbuf,0xd0,int32_t)=70;RV_FIELD(barbuf,0xd4,int32_t)=32;
    for(int format=0;format<2;format++){
    RV_FIELD(iconbuf,0x40,uint32_t)=format?Resource_BMap:Resource_Draw;
    RV_FIELD(iconbuf,0x44,uint32_t)=ShuffleImage;
    for(int s=0;s<2;s++)for(int r=0;r<2;r++)
    for(unsigned sh=0;sh<3;sh++)for(unsigned old=0;old<3;old++)
    for(unsigned target=0;target<3;target++){
        show[1]=s;show[2]=r;value=0x605f+old;commits=resets=0;now=UINT32_MAX-90000;
        display(barbuf,ShuffleLabels,sh,0);
        enter_shuffle(1,0,NULL);
        assert(resets==(!s&&!r));
        if(!s&&!r)continue;
        result=sh;slider_ready((uintptr_t)barbuf,NULL);
        assert(matches(barbuf,s?ShuffleLabels:RepeatLabels));
        if(s)action(1,select,0,NULL);
        assert(commits==(s&&r));
        if(!r){assert(matches(barbuf,ShuffleLabels)&&!timer.active);continue;}
        assert(BOUNDS(barbuf).left==(s?312:62));
        int previous=BOUNDS(barbuf).left, visible=0, steps=0;
        while(timer.active){
            timer.active=0; now+=15000; frame(NULL);
            Rect b=BOUNDS(barbuf),i=BOUNDS(iconbuf);
            assert(b.left<=previous && b.left>=62 && b.right-b.left==196);
            assert(i.right==b.left-10 && i.top+i.bottom==b.top+b.bottom);
            if(b.left>62 && b.left<320) visible++;
            if(s && steps==8) assert(b.left>=186 && b.left<=189);
            previous=b.left;
            assert(++steps<=18);
        }
        assert(BOUNDS(barbuf).left==62 && steps==(s?18:0));
        assert(s?visible>=12:!visible);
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
        assert(BOUNDS(iconbuf).top==2 && BOUNDS(iconbuf).left==12);
        assert(RV_FIELD(iconbuf,0x44,uint32_t)==ShuffleImage);
    }
    }
    /* A late first callback used to jump directly to the final frame. */
    display(barbuf,RepeatLabels,2,1);
    int prior=312;
    for(int n=0;n<12;n++){
        assert(timer.active);
        timer.active=0;now+=n?45000:310000;frame(NULL);
        Rect b=BOUNDS(barbuf);
        assert(b.left<prior && prior-b.left<=28);
        assert(BOUNDS(iconbuf).right==b.left-10);
        prior=b.left;
    }
    assert(!timer.active && prior==62);
    display(barbuf,ShuffleLabels,0,0);
    /* Stock 27px frame, 19x15 Classic Repeat, and varying label widths. */
    BOUNDS(barbuf)=(Rect){4,65,31,275};
    RV_FIELD(bitmap,Bitmap_bounds,Rect)=(Rect){0,0,15,19};
    for(int width=36;width<=180;width+=12){
        RV_FIELD(barbuf,0xd0,int32_t)=width;
        for(int k=0;k<3;k++){
            display(barbuf,RepeatLabels,k,0);
            Rect icon=BOUNDS(iconbuf);
            assert(!timer.active && icon.right==55 && icon.left==36);
            assert(icon.top==10 && icon.bottom==25);
            display(barbuf,ShuffleLabels,k,0);
            assert(BOUNDS(iconbuf).left==12 && BOUNDS(iconbuf).top==2);
        }
    }
    BOUNDS(barbuf)=(Rect){6,62,36,258};
    fail_timer=1;
    display(barbuf,RepeatLabels,2,1);
    assert(!timer.active && BOUNDS(barbuf).left==62);
    fail_timer=0;
    display(barbuf,RepeatLabels,2,1);
    assert(timer.active);
    action(1,select,0,NULL);
    assert(!timer.active && BOUNDS(barbuf).left==62 && BOUNDS(iconbuf).left==12);
    display(barbuf,RepeatLabels,2,0);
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
print("PASS: 216 format/mode/visibility combinations, frame positions, delayed callbacks, variable-width alignment, interrupted animation, timeout recovery and unknown layout")
