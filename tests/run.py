"""Exercise actual strip logic against mock UI services and ARM view layouts."""
from pathlib import Path
import struct
import subprocess
import tempfile
import tomllib

root = Path(__file__).resolve().parents[1]
src = (root / "main.c").read_text()
assert "RV_SCREEN_DIALOG" not in src and "RV_MENU_NOW_PLAYING_CONTEXT" not in src
manifest = tomllib.loads((root / "manifest.toml").read_text())
assert [s["name"] for s in manifest["site"]] == [
    "after_scrub", "skip_slider", "slider_ready", "draw_slider"
]
assert "GotoChapterArt" not in src and "GotoExtraInfo" not in src
icon = next(a for a in manifest["asset"] if a["name"] == "settings-playback-controls")
assert icon["kind"] == "icon" and f'RV_BITMAP("{icon["name"]}")' in src
png = (root / icon["file"]).read_bytes()
assert png.startswith(b"\x89PNG\r\n\x1a\n") and struct.unpack_from(">IIBB", png, 16) == (78, 121, 8, 0)

def part(start, end):
    return src[src.index(start):src.index(end)]

logic = part("static int matches", "static const struct rv_hook")
for arg in ("name", "address", "controller", "argument", "clip"):
    logic = logic.replace("uint32_t " + arg, "uintptr_t " + arg)
# The model field occupies four bytes even when host pointers are wider.
logic = logic.replace(
    "RV_FIELD(bar, segment + OptionBarSegment_model, void *)",
    "(void *)(uintptr_t)RV_FIELD(bar, segment + OptionBarSegment_model, uint32_t)",
)
code = r'''
#include <assert.h>
#include <stdint.h>
#include <string.h>
#define RV_FIELD(b,o,t) (*(t*)((uint8_t*)(b)+(o)))
#define RV_METHOD(b,m,t) m
enum { OptionBarView_segment_count=0xa8, OptionBarView_segments=0xac,
       OptionBarView_selected_label_color=0x1d0, OptionBarView_selection_dirty=0x120,
       OptionBarSegment_bytes=12, OptionBarSegment_model=0, OptionBarSegment_string=4,
       Resource_String=0x53747220, View_constraints=0x50, GraphicsContext_bitmap=0x1c,
       View_parent=0x34, View_window=0x3c,
       OptionBarView_selected=0x124, Resource_BMap=0x424d6170, Resource_Draw=0x44726177, Interface_OptionBar=0x9080,
       View_property=0x44, Service_Preferences=0x6000 };
#define RES_NowPlaying_Classic_Repeat_Image 0x0dad0869
#define ActionSupportQuery 0xdeadbeef
static uint32_t barbuf[128], iconbuf[128], value, result;
static int self, show[5]={0,1,1,1,1}, commits, forwarded;
static int rv_setting_get_int(int h, int k){assert(k>0 && k<5);return show[k];}
static void *PreferencesService_Get(void){return &value;}
static unsigned Preferences_get_method(void *p,unsigned k,unsigned s){
    assert(p==&value && k==0x605e && s==0x6000);return value;
}
static void Preferences_set_method(void *p,unsigned k,unsigned s,unsigned v){
    Preferences_get_method(p,k,s); value=v;
}
static uintptr_t last_arg;
static const char *dispatched;
static uint32_t rv_hook_next(const void *next,uintptr_t a,uintptr_t b,...){
    forwarded++;last_arg=b;return result;
}
static int NowPlaying_DispatchAction(void *controller,const char *name,unsigned arg){
    assert((uintptr_t)controller==1 && !arg && !dispatched);
    dispatched=name;return 1;
}
static void View_DrawClipped(void *,void *,const int32_t *);
''' + part("enum { RepeatKey","static const struct rv_setting") + part("enum {\n    Strip", "/* Same active-layout") + r'''
static int inactive;
static void *slider(void){return inactive ? NULL : barbuf;}
static uint32_t manager[64], layer[64], root[64], strip[64];
static int missing, other, fail_timer;
static uint32_t now, bitmap[64], context[64];
enum {View_bounds=0x80,BitmapView_context=0x15c,Bitmap_bounds=0x98,OptionBarView_width_total=0xd0};
static int widths[3]={21,28,21}, border, unavailable;
static const int32_t bar_edges[12]={
    0,0x80000002,6, 0,0x80000002,62, 0,0x80000008,30, 0,0x80000004,196
};
static const int32_t shuffle_edges[12]={
    Slider,0x80000110,4, 0,0x80000024,25, 0,0x80000028,19, Slider,0x80000210,-10
};
static void View_SetEdgeConstraints(void *v,const int32_t *edges,int relayout){
    assert((v==barbuf || v==iconbuf) && !relayout);
    memcpy((char*)v+View_constraints, edges, 48);
}
static void View_GetLocalContentRect(void *v,int32_t *out){
    assert(v==barbuf);
    const int32_t *b=(const int32_t*)((char*)v+View_bounds);
    out[0]=out[1]=0;
    out[2]=b[2]-b[0]-2*border;out[3]=b[3]-b[1]-2*border;
}
static void *ResourceService_GetResource(void *model,unsigned type,unsigned id){
    unsigned i=id-RepeatLabels;
    assert(i<3 && (uintptr_t)model==100+i && type==Resource_String);
    return unavailable ? NULL : &widths[i];
}
static int GraphicsContext_MeasureUtf8(void *ctx,const char *text){
    assert(ctx==(char*)barbuf+0xd8);
    return *(const int*)text;
}
static void Clock_ReadMicroseconds(uint32_t *out){*out=now;}
/* Each shared-window update covers both children, before and after moving.
 * Separate windows require individual redraws clipped to each child. */
static int paints, pending, old_bounds[2][4], individual[2];
static void covered(const int32_t *r,const int32_t *b){
    assert(r[0]<=b[0] && r[1]<=b[1] && r[2]>=b[2] && r[3]>=b[3]);
}
static void View_InvalidateRect(void *v,const int32_t *r){
    if(v==strip){
        assert(pending==3);
        for(int i=0;i<2;i++){
            covered(r,old_bounds[i]);
            covered(r,(int32_t*)((char*)(i?iconbuf:barbuf)+View_bounds));
        }
        pending=0;
        paints++;
        return;
    }
    int i=v==iconbuf;
    assert(i || v==barbuf);
    assert(!memcmp((char*)v+View_bounds,r,16));
    if(individual[i]==2){ individual[i]=0; paints++; }
    else { assert(!individual[i]); individual[i]=1; }
}
static void View_SetBounds(void *v,const int32_t *r,int redraw){
    int i=v==iconbuf;
    assert((i || v==barbuf) && !redraw);
    if(individual[i]==1)individual[i]=2;
    else {
        assert(!(pending & (1<<i)));
        memcpy(old_bounds[i],(char*)v+View_bounds,16);
        pending|=1<<i;
    }
    memcpy((char*)v+View_bounds,r,16);
}
static void BitmapView_LoadBitmap(void *v){assert(v==iconbuf);}
static struct rv_timer { int active; } timer;
static struct rv_timer *rv_timer_start(int h,int ms,int repeat,void (*f)(void*),void *a){
    assert(ms==10 && repeat && !timer.active);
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
static int changed, returned;
static int finish_shuffle(uint32_t c){assert(c);commits++;return changed;}
static void return_to_playback(uint32_t c){assert(c==1);returned++;}
static void BitmapView_InvalidateBitmap(void *icon){assert(icon==iconbuf);}
static void OptionBarView_SetSelected(void *b,unsigned i){
    assert(i<3);
    if(timer.active && LABEL(b,0)==RepeatLabels){
        int left=RV_FIELD(b,View_bounds+4,int32_t);
        assert(left==382 || left==297);
        assert(RV_FIELD(b,View_constraints+20,int32_t)==left);
    }
    INDEX(b)=i;
}
''' + logic + r'''
static int outgoing_draws;
static unsigned old_index;
static void View_DrawClipped(void *v,void *arg,const int32_t *clip){
    assert(v!=barbuf && matches(v,ShuffleLabels) && INDEX(v)==old_index);
    assert(BOUNDS(v).left==BOUNDS(barbuf).left-320 && BOUNDS(v).right>0);
    assert(BOUNDS(v).top==BOUNDS(barbuf).top && (uintptr_t)arg==2 && (uintptr_t)clip==3);
    assert(RV_FIELD(v,OptionBarView_selection_dirty,uint8_t));
    assert(!RV_FIELD(v,OptionBarAnimating,uint8_t));
    INDEX(v)=99;
    outgoing_draws++;
}
static void check_slide(unsigned index){
    int offset=BOUNDS(barbuf).left-62;
    int before=forwarded;
    outgoing_draws=0;
    draw_slider((uintptr_t)barbuf,2,3,NULL);
    assert(outgoing_draws==(timer.active && BOUNDS(barbuf).right>320));
    assert(forwarded==before+1 && last_arg==2);
    assert(matches(barbuf,RepeatLabels) && INDEX(barbuf)==index);
    if(offset>280){
        assert(BOUNDS(iconbuf).left==12+offset-320);
        assert(RV_FIELD(iconbuf,View_property,uint32_t)==ShuffleImage);
    }else assert(RV_FIELD(iconbuf,View_property,uint32_t)==RepeatImage);
}
static void check_settings(void){
    assert(ShowShuffle==1 && ShowRepeat==2);
    const char *genius="HandleSelectGenius";
    for(int mask=0;mask<16;mask++){
        for(int k=1;k<=4;k++)show[k]=(mask>>(k-1))&1;
        for(int native=0;native<2;native++){
            const char *event=native?"GotoGeniusLayout":"GotoRatingLayout";
            int before=forwarded;
            dispatched=NULL;
            after_scrub(1,&event,NULL);
            if(native && show[ShowGenius]){
                assert(!dispatched && forwarded==before+1 && last_arg==(uintptr_t)&event);
                action(1,(uintptr_t)genius,0,NULL);
                assert(!strcmp((const char *)last_arg,show[ShowRatings]?genius:"HandleSelectRating"));
            }else if(!show[ShowRatings]){
                assert(dispatched && !strcmp(dispatched,"HandleSelectRating") && forwarded==before);
            }else if(native){
                assert(dispatched && !strcmp(dispatched,genius) && forwarded==before);
            }else assert(!dispatched && forwarded==before+1 && last_arg==(uintptr_t)&event);
            for(result=0;result<2;result++)
                assert(skip_slider(1,NULL)==(result || (!show[ShowShuffle]&&!show[ShowRepeat])));
        }
        const char *video="GotoBrightnessVideoLayout";
        dispatched=NULL;
        after_scrub(1,&video,NULL);
        assert(!dispatched && last_arg==(uintptr_t)&video);
        action(1,(uintptr_t)genius,ActionSupportQuery,NULL);
        assert(last_arg==(uintptr_t)genius);
        const char *hold="HandlePushContextualMenu";
        action(1,(uintptr_t)hold,0,NULL);
        assert(last_arg==(uintptr_t)hold);
        const char *wheel="HandleWheelGenius";
        action(1,(uintptr_t)wheel,0,NULL);
        assert(last_arg==(uintptr_t)wheel);
        const char *stock[]={"HandleSelectChapterArt","HandleSelectExtraInfo"};
        for(int i=0;i<2;i++){
            int before=forwarded;
            action(1,(uintptr_t)stock[i],0,NULL);
            assert(!dispatched && forwarded==before+1 && last_arg==(uintptr_t)stock[i]);
        }
    }
}
static void check_alignment(int inset, int w, int h){
    Rect b=BOUNDS(barbuf), i=BOUNDS(iconbuf);
    assert(i.right==b.left+inset-12 && i.right-i.left==w && i.bottom-i.top==h);
    int error=(i.top+i.bottom)-(2*(b.top+border)+27);
    assert(error==0 || error==-1);
    /* Repeat must stay in place if the OS re-resolves the sibling links. */
    int32_t e[12];memcpy(e,(char*)iconbuf+View_constraints,sizeof e);
    assert(e[0]==Slider && e[9]==Slider);
    assert(b.top+e[2]==i.top && b.left+e[11]==i.right && e[5]==w && e[8]==h);
}
static void tick(uint32_t us){
    assert(timer.active);
    now+=us;
    frame(NULL);
}
int main(void){
    check_settings();
    uintptr_t select=(uintptr_t)"HandleSelectShuffleSlider";
    uintptr_t wheel=(uintptr_t)"HandleWheelShuffleSlider";
    barbuf[0]=OptionBarVtable;
    RV_FIELD(barbuf,0xa8,uint32_t)=3;
    RV_FIELD(barbuf,View_parent,void*)=strip;
    RV_FIELD(iconbuf,View_parent,void*)=strip;
    View_SetEdgeConstraints(barbuf,bar_edges,0);
    BOUNDS(barbuf)=(Rect){6,62,36,258};
    BOUNDS(iconbuf)=(Rect){2,12,28,40};
    RV_FIELD(iconbuf,BitmapView_context,void *)=context;
    RV_FIELD(context,0x1c,void *)=bitmap;
    RV_FIELD(bitmap,Bitmap_bounds,Rect)=(Rect){0,0,12,18};
    View_SetEdgeConstraints(iconbuf,shuffle_edges,0);
    for(unsigned i=0;i<3;i++)
        RV_FIELD(barbuf,OptionBarView_segments+i*OptionBarSegment_bytes,uint32_t)=100+i;
    /* Leave Shuffle measurements in the cache until after the first frame. */
    RV_FIELD(barbuf,0xd0,int32_t)=150;RV_FIELD(barbuf,0xd4,int32_t)=15;
    for(int format=0;format<2;format++){
    RV_FIELD(iconbuf,0x40,uint32_t)=format?Resource_BMap:Resource_Draw;
    RV_FIELD(iconbuf,0x44,uint32_t)=ShuffleImage;
    for(int s=0;s<2;s++)for(int r=0;r<2;r++)
    for(unsigned sh=0;sh<3;sh++)for(unsigned old=0;old<3;old++)
    for(unsigned target=0;target<3;target++){
        show[1]=s;show[2]=r;value=0x605f+old;commits=0;now=UINT32_MAX-90000;
        old_index=sh;
        display(barbuf,ShuffleLabels,sh,0);
        result=0;assert(skip_slider(1,NULL)==(!s&&!r));
        if(!s&&!r)continue;
        result=sh;slider_ready((uintptr_t)barbuf,NULL);
        assert(matches(barbuf,s?ShuffleLabels:RepeatLabels));
        if(s)action(1,select,0,NULL);
        assert(commits==(s&&r));
        if(!r){assert(matches(barbuf,ShuffleLabels)&&!timer.active);continue;}
        assert(BOUNDS(barbuf).left==(s?382:62));
        if(s){
            /* The outgoing copy and icon start at the exact stock coordinates. */
            assert(BOUNDS(barbuf).left-320==62 && BOUNDS(iconbuf).left==12);
            tick(0);
            assert(BOUNDS(barbuf).left-320==62 && BOUNDS(iconbuf).left==12);
        }
        check_slide(old);
        if(!s)check_alignment(15,18,12);
        int previous=BOUNDS(barbuf).left, last_distance=28, steps=0;
        uint32_t start=now;
        while(timer.active){
            int before=paints;
            tick(10000);
            assert(paints==before+1 && !pending);
            Rect b=BOUNDS(barbuf);
            int distance=previous-b.left;
            assert(distance>0 && distance<=last_distance+1 && b.left>=62 && b.right-b.left==196);
            check_slide(old);
            if(!motion.shuffle_icon)check_alignment(15,18,12);
            assert(RV_FIELD(barbuf,View_constraints+20,int32_t)==b.left);
            if(timer.active)assert(b.left>62);
            if(now-start==120000)assert(b.left==135);
            if(now-start==220000)assert(b.left==63 && timer.active);
            previous=b.left;
            last_distance=distance;
            assert(++steps<=23);
        }
        assert(BOUNDS(barbuf).left==62 && steps==(s?23:0));
        assert(now-start==(s?230000:0));
        assert(!memcmp((char*)barbuf+View_constraints,bar_edges,sizeof bar_edges));
        assert(matches(barbuf,RepeatLabels)&&INDEX(barbuf)==old);
        assert(RV_FIELD(iconbuf,0x44,uint32_t)==RepeatImage);
        action(1,select,ActionSupportQuery,NULL);
        action(1,(uintptr_t)"HandlePushContextualMenu",0,NULL);
        assert(matches(barbuf,RepeatLabels));
        int paints_before=paints;
        INDEX(barbuf)=target;
        int before=forwarded;
        action(1,wheel,0,NULL);
        assert(value==0x605f+target && forwarded==before);
        assert(!timer.active && paints==paints_before);
        action(1,(uintptr_t)"HandleMenuKey",0,NULL);
        assert(forwarded==before+1 && !timer.active);
        action(1,select,0,NULL);
        assert(!returned && forwarded==before+2 && last_arg==select);
        assert(matches(barbuf,ShuffleLabels)&&INDEX(barbuf)==sh);
        assert(BOUNDS(iconbuf).top==2 && BOUNDS(iconbuf).left==12);
        assert(!memcmp((char*)iconbuf+View_constraints,shuffle_edges,sizeof shuffle_edges));
        assert(RV_FIELD(iconbuf,0x44,uint32_t)==ShuffleImage);
    }
    }
    /* Apple's commit flag is consumed once, when the shared bar becomes
     * Repeat. Do not let a second check reopen the normal fallback pages. */
    for(int timeout=0;timeout<2;timeout++){
        changed=1;returned=0;
        display(barbuf,ShuffleLabels,1,0);
        action(1,select,0,NULL);
        assert(matches(barbuf,RepeatLabels) && !returned);
        changed=0;
        if(timeout){
            result=1;
            slider_ready((uintptr_t)barbuf,NULL);
            assert(matches(barbuf,ShuffleLabels) && !motion.committed_controller);
            action(1,select,0,NULL);
        }
        int count=forwarded;
        action(1,select,0,NULL);
        assert(returned==!timeout && forwarded==count+timeout);
        assert(!motion.committed_controller && matches(barbuf,ShuffleLabels));
    }
    /* A 15 ms refresh reaches the final pixel at 225 ms. */
    display(barbuf,ShuffleLabels,1,0);
    display(barbuf,RepeatLabels,2,1);
    for(int i=0;i<14;i++)tick(15000);
    assert(timer.active && BOUNDS(barbuf).left==64);
    tick(15000);
    assert(!timer.active && BOUNDS(barbuf).left==62);
    assert(!memcmp((char*)barbuf+View_constraints,bar_edges,sizeof bar_edges));
    /* The first movement is on the timer, with at least six updates.
     * A stalled first callback should not cause the second to snap home. */
    for(int stall=0;stall<2;stall++){
        display(barbuf,ShuffleLabels,1,0);
        display(barbuf,RepeatLabels,2,1);
        int prior=BOUNDS(barbuf).left;
        assert(prior==382 && BOUNDS(iconbuf).left==12);
        for(int n=0;n<6;n++){
            tick(stall && !n ? 310000 : 45000);
            assert(timer.active==(n<5));
            int left=BOUNDS(barbuf).left;
            assert(left<prior && prior-left<=102);
            assert(RV_FIELD(barbuf,View_constraints+20,int32_t)==left);
            check_alignment(15,18,12);
            prior=left;
        }
        assert(prior==62);
    }
    /* Wheel input on the first Repeat frame must not change the
     * outgoing Shuffle selection. A second Select can end either phase. */
    for(int steps=0;steps<=5;steps++){
        old_index=1;
        display(barbuf,ShuffleLabels,old_index,0);
        value=RepeatOff;
        action(1,select,0,NULL);
        assert(timer.active && motion.paired && motion.shuffle_icon);
        INDEX(barbuf)=2;
        action(1,wheel,0,NULL);
        assert(value==RepeatOff+2);
        for(int n=0;n<steps;n++)tick(10000);
        check_slide(2);
        outgoing_draws=0;
        draw_slider((uintptr_t)root,2,3,NULL);
        assert(!outgoing_draws);
        action(1,select,0,NULL);
        assert(!timer.active && !motion.paired && !motion.shuffle_icon);
        assert(matches(barbuf,ShuffleLabels) && INDEX(barbuf)==1);
        assert(BOUNDS(iconbuf).left==12 && BOUNDS(barbuf).left==62);
        assert(!memcmp((char*)iconbuf+View_constraints,shuffle_edges,sizeof shuffle_edges));
        assert(RV_FIELD(iconbuf,View_property,uint32_t)==ShuffleImage);
    }
    /* Reuse the same timer, skip duplicate positions, and cancel on exit. */
    display(barbuf,RepeatLabels,2,1);
    fail_timer=1;
    int before=paints;
    tick(0);
    assert(paints==before);
    tick(15000);
    tick(195000);
    assert(timer.active && motion.paired && BOUNDS(barbuf).left==247);
    check_alignment(15,18,12);
    fail_timer=0;
    display(barbuf,ShuffleLabels,0,0);
    assert(!timer.active && !memcmp((char*)barbuf+View_constraints,bar_edges,sizeof bar_edges));
    RV_FIELD(iconbuf,View_window,uint32_t)=1;
    display(barbuf,RepeatLabels,2,1);
    before=paints;
    tick(15000);
    assert(paints==before+2 && !pending);
    display(barbuf,ShuffleLabels,0,0);
    RV_FIELD(iconbuf,View_window,uint32_t)=0;
    display(barbuf,RepeatLabels,2,1);
    inactive=1;
    tick(15000);
    assert(!timer.active);
    inactive=0;
    result=1; slider_ready((uintptr_t)barbuf,NULL);
    assert(!memcmp((char*)barbuf+View_constraints,bar_edges,sizeof bar_edges));
    assert(matches(barbuf,ShuffleLabels) && BOUNDS(barbuf).left==62);
    /* Stock 27px frame, 19x15 Classic Repeat, and varying label widths. */
    BOUNDS(barbuf)=(Rect){4,65,31,275};
    RV_FIELD(bitmap,Bitmap_bounds,Rect)=(Rect){0,0,15,19};
    for(int width=36;width<=204;width++){
        widths[0]=12; widths[1]=width-24; widths[2]=12;
        int padding=32;
        while(width+3*padding>210)padding--;
        int inset=(210-width-3*padding)/2;
        for(int k=0;k<3;k++){
            display(barbuf,RepeatLabels,k,0);
            assert(!timer.active && BOUNDS(barbuf).left==65 && BOUNDS(barbuf).right==275);
            check_alignment(inset,19,15);
            assert(BOUNDS(iconbuf).top==10 && BOUNDS(iconbuf).bottom==25);
            display(barbuf,ShuffleLabels,k,0);
            assert(BOUNDS(iconbuf).left==12 && BOUNDS(iconbuf).top==2);
        }
    }
    BOUNDS(barbuf)=(Rect){4,65,33,275};
    border=1;
    widths[1]=46;
    display(barbuf,RepeatLabels,1,0);
    check_alignment(22,19,15);
    display(barbuf,ShuffleLabels,1,0);
    border=0;
    unavailable=1;
    display(barbuf,RepeatLabels,1,0);
    check_alignment(0,19,15);
    display(barbuf,ShuffleLabels,1,0);
    unavailable=0;
    /* A nonstandard template keeps its own constraints. */
    RV_FIELD(iconbuf,View_constraints,uint32_t)=0;
    display(barbuf,RepeatLabels,1,0);
    assert(RV_FIELD(iconbuf,View_constraints,uint32_t)==0 && !motion.anchored);
    display(barbuf,ShuffleLabels,1,0);
    View_SetEdgeConstraints(iconbuf,shuffle_edges,0);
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
print("PASS: Settings icon, 16 visibility combinations with and without Genius and slider support, 216 strip cases, 507 width/selection cases, paired draws, button routing, delayed callbacks, icon constraints, interrupted animation, timeout recovery and unknown layout")
