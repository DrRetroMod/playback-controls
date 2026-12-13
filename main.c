/* SPDX-License-Identifier: GPL-3.0-only */
#include "osos-2.0.5.h"
#include "rv_api.h"
#include "rv_libc.h"
#include "rv_sites.h"
#include "rv_ui.h"
#include "rv_menus.h"
#include <stddef.h>

static rv_extension_handle self;
/* Settings_HandleAction -> 081e2b44. The service encodes the choice
 * as 605f + index (0816570c), then translates it for playback (0805c700). */
enum { RepeatKey = 0x605e, RepeatOff = 0x605f };
enum { ModeCount = 3 };

static uint32_t current(void *prefs)
{
    typedef uint32_t (*get_fn)(void *, uint32_t, uint32_t);
    return RV_METHOD(prefs, Preferences_get_method, get_fn)(
        prefs, RepeatKey, Service_Preferences) - RepeatOff;
}

static void choose(uint32_t index)
{
    void *prefs = PreferencesService_Get();
    if (prefs && index < ModeCount && current(prefs) != index) {
        typedef void (*set_fn)(void *, uint32_t, uint32_t, uint32_t);
        RV_METHOD(prefs, Preferences_set_method, set_fn)(
            prefs, RepeatKey, Service_Preferences, RepeatOff + index);
    }
}

enum { ShowShuffle = 1, ShowRepeat };
static const struct rv_setting settings[] = {
    RV_SETTING_BOOL(ShowShuffle, "Show Shuffle", 1),
    RV_SETTING_BOOL(ShowRepeat, "Show Repeat", 1),
};
static const struct rv_row rows[] = {
    RV_ROW_SETTING("Show Shuffle", ShowShuffle),
    RV_ROW_SETTING("Show Repeat", ShowRepeat),
};
static const struct rv_screen screens[] = {
    RV_SCREEN_LIST("controls", "Playback Controls", rows),
};
static const struct rv_menu_entry entries[] = {
    RV_MENU_ENTRY(RV_MENU_SETTINGS, RV_SETTINGS_REPEAT,
                  RV_ROW_PUSH("Playback Controls", "controls")),
};

/* OSOS 2.0.5, ShuffleSlider template. Keep the resource model so that
 * OptionBarView_Draw measures and draws the device's translated strings. */
enum {
    Strip = 0x0dad0900, Slider = 0x0dad0901, Icon = 0x0dad0902,
    ShuffleLabels = 0x0dad0852, RepeatLabels = 0x0dad0b9a,
    ShuffleImage = 0x0dad087f, RepeatImage = RES_NowPlaying_Classic_Repeat_Image,
};
#define LABEL(bar,i) RV_FIELD(bar, OptionBarView_segments + (i)*OptionBarSegment_bytes + OptionBarSegment_string, uint32_t)
#define INDEX(bar) RV_FIELD(bar, OptionBarView_selected, uint32_t)

/* Same active-layout lookup used by Apple's slider handler at 08215414. */
static void *find_view(uint32_t id)
{
    typedef void *(*lookup)(void *, uint32_t);
    void *model = UI_GetSelectionModel();
    return model ? ((lookup)0x0817d4b8)(model, id) : NULL;
}

static void *slider(void)
{
    void *view = find_view(Slider);
    return view ? Object_GetInterface(view, Interface_OptionBar) : NULL;
}

static void restart_idle(uint32_t controller)
{
    ((void (*)(uint32_t))0x0820d7f0)(controller);
}

static void finish_shuffle(uint32_t controller)
{
    /* Commit any pending shuffle change before sharing the same bar. */
    ((int (*)(uint32_t))0x0821484c)(controller);
}

static int matches(void *bar, uint32_t base)
{
    if (!bar || RV_FIELD(bar, OptionBarView_segment_count, uint32_t) != ModeCount)
        return 0;
    for (unsigned i = 0; i < ModeCount; i++)
        if (LABEL(bar,i) != base + i)
            return 0;
    return 1;
}

/* Resolve the template, not the full Now Playing window. The icon is
 * a sibling of the option bar and isn't always in the selection model. */
static void *strip_view(void *bar)
{
    void *manager = UI_GetLayoutManager();
    if (!manager)
        return NULL;
    void *strip = UI_ResolveTemplateView(manager, Strip, NULL);
    void *child = strip ? View_FindViewById(strip, Slider) : NULL;
    return child && Object_GetInterface(child, Interface_OptionBar) == bar ? strip : NULL;
}

/* Keep both children in the visible template. View_SetBounds invalidates
 * the union of the old and new bounds on each UI task update. */
enum { DurationUs = 270000, Gap = 10, FrameMs = 15, MaxStepUs = DurationUs / 12 };
typedef struct { int32_t top, left, bottom, right; } Rect;
#define BOUNDS(v) RV_FIELD(v, View_bounds, Rect)

static struct {
    void *bar, *icon; /* identity checks only, never dereference cached views */
    Rect original_bar, original_icon;
    int width, height;
    int travel;
    uint32_t last, elapsed;
    struct rv_timer *timer;
} motion;

static void place(void *view, Rect rect)
{
    int32_t bounds[] = {rect.top, rect.left, rect.bottom, rect.right};
    View_SetBounds(view, bounds, 1);
}

static void restore(void *bar, void *icon)
{
    if (motion.timer)
        rv_timer_stop(self, motion.timer);
    motion.timer = NULL;
    if (bar && bar == motion.bar) {
        place(bar, motion.original_bar);
        if (icon && icon == motion.icon)
            place(icon, motion.original_icon);
    }
    motion.bar = motion.icon = NULL;
}

static void position(void *bar, void *icon, int offset)
{
    Rect b = motion.original_bar;
    b.left += offset;
    b.right += offset;
    place(bar, b);
    if (!icon || icon != motion.icon)
        return;

    /* ShuffleSlider_Icon_View is anchored to the option view's left
     * edge, independent of label widths. Centre the smaller Repeat glyph
     * within the bar instead of reusing the 19px Shuffle glyph's top. */
    int right = b.left - Gap;
    int top = b.top + (b.bottom - b.top - motion.height) / 2;
    place(icon, (Rect){top, right - motion.width, top + motion.height, right});
}

static void frame(void *arg)
{
    (void)arg;
    motion.timer = NULL;
    void *bar = slider();
    if (!bar || bar != motion.bar || !matches(bar, RepeatLabels))
        return;
    void *strip = strip_view(bar);
    void *icon = strip ? View_FindViewById(strip, Icon) : NULL;
    if (!icon)
        icon = find_view(Icon);
    uint32_t now;
    Clock_ReadMicroseconds(&now);
    /* Time spent waiting for the UI task must not consume the whole slide.
     * Keep at least 12 updates even when the first callback arrives late. */
    uint32_t step = now - motion.last;
    motion.last = now;
    motion.elapsed += step > MaxStepUs ? MaxStepUs : step;
    int offset = 0;
    if (motion.elapsed < DurationUs) {
        motion.timer = rv_timer_start(self, FrameMs, 0, frame, NULL);
        if (motion.timer) {
            /* Q8 progress. Blend linear and smoothstep to keep both the
             * entrance and the last half of the movement visible. */
            uint32_t t = (motion.elapsed * 3977u) >> 22;
            uint32_t smooth = (t * t * (768u - 2u * t) + 32768u) >> 16;
            offset = (motion.travel * (512u - t - smooth) + 256u) >> 9;
        }
    }
    position(bar, icon, offset);
}

static void start_motion(void *bar, void *icon, int animate)
{
    Rect b = BOUNDS(bar);
    if (b.right <= b.left || b.bottom <= b.top)
        return;
    motion.bar = bar;
    motion.original_bar = b;
    if (icon && RV_FIELD(icon, View_property, uint32_t) == RepeatImage) {
        BitmapView_LoadBitmap(icon);
        void *ctx = RV_FIELD(icon, BitmapView_context, void *);
        void *bitmap = ctx ? RV_FIELD(ctx, 0x1c, void *) : NULL;
        if (bitmap) {
            Rect image = RV_FIELD(bitmap, Bitmap_bounds, Rect);
            int w = image.right - image.left, h = image.bottom - image.top;
            if (w > 0 && w <= 64 && h > 0 && h <= 64) {
                motion.width = w;
                motion.height = h;
                motion.icon = icon;
            }
        }
    }
    /* Start with the leading edge already on screen. A full 320-pixel
     * displacement wastes the first part of the slide outside the LCD. */
    motion.travel = b.left > 0 && b.left < 300 ? 312 - b.left : 256;
    Clock_ReadMicroseconds(&motion.last);
    /* Apple slides the template itself when Shuffle is hidden. */
    motion.elapsed = 0;
    if (animate)
        motion.timer = rv_timer_start(self, FrameMs, 0, frame, NULL);
    position(bar, icon, animate && motion.timer ? motion.travel : 0);
}

static void display(void *bar, uint32_t base, uint32_t index, int animate)
{
    for (unsigned i = 0; i < ModeCount; i++)
        LABEL(bar,i) = base + i;
    void *strip = strip_view(bar);
    void *icon = strip ? View_FindViewById(strip, Icon) : NULL;
    if (!icon)
        icon = find_view(Icon);
    restore(bar, icon);
    if (icon && base == RepeatLabels)
        motion.original_icon = BOUNDS(icon);
    if (icon) {
        /* BitmapView_LoadBitmap accepts both Draw and BMap resources. */
        uint32_t type = RV_FIELD(icon, 0x40, uint32_t);
        uint32_t *image = &RV_FIELD(icon, View_property, uint32_t);
        uint32_t target = base == RepeatLabels ? RepeatImage : ShuffleImage;
        if ((type == Resource_BMap || type == Resource_Draw) &&
            (*image == ShuffleImage || *image == RepeatImage) && *image != target) {
            *image = target;
            BitmapView_InvalidateBitmap(icon);
        }
    }
    OptionBarView_SetSelected(bar, index);
    if (base == RepeatLabels)
        start_motion(bar, icon, animate);
}

static unsigned saved_shuffle;

static int begin_repeat(void *bar, uint32_t controller)
{
    if (!matches(bar, ShuffleLabels) || INDEX(bar) >= ModeCount)
        return 0;
    void *prefs = PreferencesService_Get();
    unsigned index = prefs ? current(prefs) : ModeCount;
    if (index >= ModeCount)
        return 0;
    saved_shuffle = INDEX(bar);
    if (controller) {
        finish_shuffle(controller);
        restart_idle(controller);
        bar = slider();
        if (!matches(bar, ShuffleLabels))
            return 0;
    }
    display(bar, RepeatLabels, index, controller != 0);
    return 1;
}

static uint32_t action(uint32_t controller, uint32_t name, uint32_t arg,
                       const void *next)
{
    if (name && arg != ActionSupportQuery) {
        int select = !strcmp((const char *)name, "HandleSelectShuffleSlider");
        int wheel = !strcmp((const char *)name, "HandleWheelShuffleSlider");
        if (select || wheel) {
            void *bar = slider();
            if (matches(bar, RepeatLabels)) {
                /* The option bar moves the highlight itself. Apple's wheel
                 * handler would mark this as a pending shuffle change. */
                choose(INDEX(bar));
                if (wheel) {
                    restart_idle(controller);
                    return 1;
                }
                display(bar, ShuffleLabels, saved_shuffle, 0);
            } else if (select && rv_setting_get_int(self, ShowRepeat) &&
                       begin_repeat(bar, controller)) {
                return 1;
            }
        }
    }
    return rv_hook_next(next, controller, name, arg, 0, 0, 0);
}

static uint32_t enter_shuffle(uint32_t controller, uint32_t event, const void *next)
{
    if (rv_setting_get_int(self, ShowShuffle) || rv_setting_get_int(self, ShowRepeat))
        return rv_hook_next(next, controller, event, 0, 0, 0, 0);
    typedef void (*reset_fn)(void *);
    void *view = (void *)controller;
    RV_METHOD(view, 0x138, reset_fn)(view);
    return 1;
}

static uint32_t slider_ready(uint32_t address, const void *next)
{
    uint32_t original = rv_hook_next(next, address, 0, 0, 0, 0, 0);
    void *bar = (void *)address;
    /* The previous strip may have timed out without a final Select. */
    if (matches(bar, RepeatLabels) && original < ModeCount)
        display(bar, ShuffleLabels, original, 0);
    if (!rv_setting_get_int(self, ShowShuffle) && rv_setting_get_int(self, ShowRepeat))
        begin_repeat(bar, 0);
    return original;
}

static const struct rv_hook hooks[] = {
    RV_HOOK_FILTER(RV_SITE_NowPlaying_Action_slot, action),
    RV_HOOK_FILTER(RV_SITE_NowPlaying_SecondaryAction_slot, action),
    RV_HOOK_FILTER(RV_RAW_SITE(0), enter_shuffle),
    RV_HOOK_FILTER(RV_RAW_SITE(1), slider_ready),
};
static void unload(void)
{
    if (!motion.bar)
        return;
    void *bar = slider();
    if (bar && bar == motion.bar && matches(bar, RepeatLabels))
        display(bar, ShuffleLabels, saved_shuffle, 0);
    else
        restore(NULL, NULL);
}

static const struct rv_descriptor extension = {
    .size = sizeof extension,
    .unload = unload,
    RV_HOOKS(hooks),
    RV_SCREENS(screens),
    RV_SETTINGS(settings),
    RV_ENTRIES(entries),
};

const struct rv_descriptor *rv_module_entry(rv_extension_handle handle)
{
    self = handle;
    return &extension;
}
