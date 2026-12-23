/* SPDX-License-Identifier: GPL-3.0-only */
#include "osos-2.0.5.h"
#include "rv_api.h"
#include "rv_libc.h"
#include "rv_sites.h"
#include "rv_ui.h"
#include "rv_menus.h"
#include <stddef.h>

static rv_extension_handle self;
/* Settings_HandleAction -> SettingsModel_ToggleRepeat. The service answers
 * the choice as Preference_RepeatOff + index (PreferencesService_GetResource),
 * and Preferences_SetRepeatMode translates it for playback. */
enum { RepeatKey = Preference_Repeat, RepeatOff = Preference_RepeatOff };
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

/* Keep the original keys so upgrades preserve both strip settings. */
enum { ShowShuffle = 1, ShowRepeat, ShowGenius, ShowRatings };
static const struct rv_setting settings[] = {
    RV_SETTING_BOOL(ShowShuffle, 0, 1),
    RV_SETTING_BOOL(ShowRepeat, 0, 1),
    RV_SETTING_BOOL(ShowGenius, 0, 1),
    RV_SETTING_BOOL(ShowRatings, 0, 1),
};
static const struct rv_row rows[] = {
    RV_ROW_SETTING(RV_TEXT(show_genius), ShowGenius),
    RV_ROW_SETTING(RV_TEXT(show_ratings), ShowRatings),
    RV_ROW_SETTING(RV_TEXT(show_shuffle), ShowShuffle),
    RV_ROW_SETTING(RV_TEXT(show_repeat), ShowRepeat),
};
static const struct rv_screen screens[] = {
    RV_SCREEN_LIST("controls", RV_TEXT_MANIFEST_NAME, rows),
};
static const struct rv_menu_entry entries[] = {
    RV_MENU_ENTRY(RV_MENU_SETTINGS, RV_SETTINGS_REPEAT,
                  RV_ROW_PUSH(RV_TEXT_MANIFEST_NAME, "controls"),
                  .pane = RV_PANE(.bitmap = RV_BITMAP("settings-playback-controls"))),
};

/* OSOS 2.0.5, ShuffleSlider template. Keep the resource model so that
 * OptionBarView_Draw measures and draws the device's translated strings. */
enum {
    Strip = RES_NowPlaying_ShuffleSelector_Template,
    Slider = RES_ShuffleSlider_Option_View,
    Icon = RES_ShuffleSlider_Icon_View,
    ShuffleLabels = RES_NowPlaying_ShuffleOff_String,
    RepeatLabels = RES_Settings_RepeatOff_String,
    ShuffleImage = RES_NowPlaying_Large_Shuffle_Image,
    RepeatImage = RES_NowPlaying_Classic_Repeat_Image,
};
#define LABEL(bar,i) RV_FIELD(bar, OptionBarView_segments + (i)*OptionBarSegment_bytes + OptionBarSegment_string, uint32_t)
#define INDEX(bar) RV_FIELD(bar, OptionBarView_selected, uint32_t)

/* Same active-layout lookup NowPlaying_HandleWheelShuffleSlider uses. */
static void *find_view(uint32_t id)
{
    typedef void *(*lookup)(void *, uint32_t);
    void *model = UI_GetSelectionModel();
    return model ? ((lookup)ADDR_SelectionModel_FindView)(model, id) : NULL;
}

static void *slider(void)
{
    void *view = find_view(Slider);
    return view ? Object_GetInterface(view, Interface_OptionBar) : NULL;
}

static void restart_idle(uint32_t controller)
{
    ((void (*)(uint32_t))ADDR_NowPlaying_RestartTimer)(controller);
}

static int finish_shuffle(uint32_t controller)
{
    /* Commit any pending shuffle change before sharing the same bar. */
    return ((int (*)(uint32_t))ADDR_NowPlaying_CommitShuffleSlider)(controller);
}

/* NowPlaying_HandleSelectShuffleSlider checks the commit result. If it
 * changed Shuffle, it returns to playback through
 * MusicNowPlayingScreenController_show_default_layout_method without checking
 * for chapter images or lyrics. */
static void return_to_playback(uint32_t controller)
{
    typedef void (*return_fn)(uint32_t);
    RV_METHOD(controller, MusicNowPlayingScreenController_show_default_layout_method, return_fn)(controller);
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

enum { DurationUs = 230000, FrameMs = 10, MaxStepUs = 40000,
       ScreenWidth = 320 };
enum { IconGap = 12, TrackHeight = 27 };
typedef struct { int32_t top, left, bottom, right; } Rect;
#define BOUNDS(v) RV_FIELD(v, View_bounds, Rect)

static struct {
    void *bar, *icon; /* identity checks only, never dereference cached views */
    Rect original_bar, original_icon;
    Rect target_icon;
    int32_t original_edges[12];
    int32_t bar_edges[12];
    int anchored, track_bar;
    int paired, shuffle_icon;
    unsigned shuffle_index;
    uint32_t committed_controller;
    int inset, travel;
    uint32_t last, elapsed;
    struct rv_timer *timer;
} motion;

/* Match OptionBarView_Draw's label layout (+0x54..+0x19c) before its first
 * repaint. The cached widths may still describe Songs and Albums. */
static int track_inset(void *bar, int width)
{
    int total = 0;
    for (unsigned i = 0; i < ModeCount; i++) {
        unsigned segment = OptionBarView_segments + i * OptionBarSegment_bytes;
        void *model = RV_FIELD(bar, segment + OptionBarSegment_model, void *);
        const char *text = model ? ResourceService_GetResource(
            model, Resource_String, RepeatLabels + i) : NULL;
        if (!text)
            return 0;
        int pixels = GraphicsContext_MeasureUtf8((uint8_t *)bar + OptionBarView_context, text);
        if (pixels < 0 || pixels > width - total)
            return 0;
        total += pixels;
    }
    int padding = (width - total) / ModeCount;
    if (padding < 2)
        return 0;
    if (padding > 32)
        padding = 32;
    return (width - total - ModeCount * padding) / 2;
}

static void align_icon(void *bar, void *icon)
{
    BitmapView_LoadBitmap(icon);
    void *ctx = RV_FIELD(icon, BitmapView_context, void *);
    void *bitmap = ctx ? RV_FIELD(ctx, GraphicsContext_bitmap, void *) : NULL;
    if (!bitmap)
        return;
    Rect image = RV_FIELD(bitmap, Bitmap_bounds, Rect);
    int w = image.right - image.left, h = image.bottom - image.top;
    if (w <= 0 || w > 64 || h <= 0 || h > 64)
        return;

    Rect b = motion.original_bar;
    int32_t content[4];
    View_GetLocalContentRect(bar, content);
    /* The Now Playing well and thumb both paint a 27px cap from the
     * content origin. The context accounts for the view's border. */
    int border = (b.bottom - b.top - (content[2] - content[0])) / 2;
    int top = b.top + border + (TrackHeight - h) / 2;
    int right = b.left + motion.inset - IconGap;
    motion.target_icon = (Rect){top, right - w, top + h, right};

    /* Keep the same offsets when OSOS resolves the template again.
     * Runtime edges are top, left, bottom, right, each (id, rule, value).
     * Only replace the known ShuffleSlider links and bitmap dimensions. */
    int32_t edges[12];
    memcpy(edges, motion.original_edges, sizeof edges);
    if (edges[0] == Slider && (uint32_t)edges[1] == 0x80000110u &&
        edges[9] == Slider && (uint32_t)edges[10] == 0x80000210u &&
        (uint32_t)edges[4] == 0x80000024u && (uint32_t)edges[7] == 0x80000028u) {
        edges[2] = top - b.top;
        edges[5] = w;
        edges[8] = h;
        edges[11] = right - b.left;
        View_SetEdgeConstraints(icon, edges, 0);
        motion.anchored = 1;
    }
}

static void place(void *view, Rect rect)
{
    int32_t bounds[] = {rect.top, rect.left, rect.bottom, rect.right};
    /* View_SetBounds compares the assigned bounds with the requested ones
     * (View_SetBounds+0x74). When they match, even invalidate=1 skips repainting.
     * Dirty both footprints, on the child's own window, including on exit. */
    const int32_t *live = (const int32_t *)((uint8_t *)view + View_bounds);
    View_InvalidateRect(view, live);
    View_SetBounds(view, bounds, 0);
    View_InvalidateRect(view, live);
}

static Rect shifted(Rect r, int offset)
{
    r.left += offset;
    r.right += offset;
    return r;
}

/* The template calls every visible child's clipped draw, even if its
 * bounds are still off the right edge. Draw the outgoing bar one screen
 * to the left before Apple clips the incoming bar. Borrow the live
 * resources for this draw only. Keep the width and thumb calculations
 * separate from Repeat, and never start a second highlight animation. */
static uint32_t draw_slider(uint32_t address, uint32_t argument, uint32_t clip,
                            const void *next)
{
    void *bar = (void *)address;
    if (motion.timer && motion.paired && bar == motion.bar &&
        BOUNDS(bar).right > ScreenWidth && matches(bar, RepeatLabels)) {
        static uint32_t outgoing[OptionBarView_selected_label_color / 4 + 1];
        memcpy(outgoing, bar, sizeof outgoing);
        BOUNDS(outgoing) = shifted(BOUNDS(bar), -ScreenWidth);
        for (unsigned i = 0; i < ModeCount; i++)
            LABEL(outgoing,i) = ShuffleLabels + i;
        INDEX(outgoing) = motion.shuffle_index;
        RV_FIELD(outgoing, OptionBarView_selection_dirty, uint8_t) = 1;
        RV_FIELD(outgoing, OptionBarView_remove_tick_client, uint8_t) = 0;
        View_DrawClipped(outgoing, (void *)argument, (const int32_t *)clip);
    }
    return rv_hook_next(next, address, argument, clip, 0, 0, 0);
}

static Rect enclosing(Rect a, Rect b)
{
    return (Rect){a.top < b.top ? a.top : b.top,
                  a.left < b.left ? a.left : b.left,
                  a.bottom > b.bottom ? a.bottom : b.bottom,
                  a.right > b.right ? a.right : b.right};
}

static void *shared_parent(void *bar, void *icon)
{
    void *parent = RV_FIELD(bar, View_parent, void *);
    if (!icon || !parent || parent != RV_FIELD(icon, View_parent, void *) ||
        RV_FIELD(bar, View_window, uint32_t) || RV_FIELD(icon, View_window, uint32_t))
        return NULL;
    return parent;
}

/* The two children normally share a window. Move both before requesting
 * a single repaint of the old and new footprints. A child clips a dirty
 * rect to its own bounds, so submit the combined rect through the parent. */
static void move_strip(void *bar, Rect b, void *icon, Rect i)
{
    void *parent = shared_parent(bar, icon);
    if (parent) {
        Rect dirty = enclosing(enclosing(BOUNDS(bar), b), enclosing(BOUNDS(icon), i));
        /* Include the previous and next Shuffle footprints until the
         * last bit of its right cap has cleared the left edge. */
        if (motion.paired && BOUNDS(bar).right > ScreenWidth && dirty.left > 0)
            dirty.left = 0;
        View_SetBounds(bar, (int32_t[]){b.top, b.left, b.bottom, b.right}, 0);
        View_SetBounds(icon, (int32_t[]){i.top, i.left, i.bottom, i.right}, 0);
        View_InvalidateRect(parent, (int32_t[]){dirty.top, dirty.left, dirty.bottom, dirty.right});
    } else {
        place(bar, b);
        if (icon)
            place(icon, i);
    }
}

static void stop_timer(void)
{
    if (motion.timer)
        rv_timer_stop(self, motion.timer);
    motion.timer = NULL;
}

static void restore(void *bar, void *icon)
{
    stop_timer();
    if (bar && bar == motion.bar) {
        if (motion.track_bar)
            View_SetEdgeConstraints(bar, motion.bar_edges, 0);
        if (icon != motion.icon)
            icon = NULL;
        if (icon && motion.anchored)
            View_SetEdgeConstraints(icon, motion.original_edges, 0);
        move_strip(bar, motion.original_bar, icon, motion.original_icon);
    }
    motion.anchored = motion.track_bar = 0;
    motion.paired = motion.shuffle_icon = 0;
    motion.committed_controller = 0;
    motion.bar = motion.icon = NULL;
}

static void set_image(void *icon, uint32_t target)
{
    uint32_t *image = &RV_FIELD(icon, View_property, uint32_t);
    if (*image != target) {
        *image = target;
        BitmapView_InvalidateBitmap(icon);
    }
}

static void position(void *bar, void *icon, int offset)
{
    if (icon != motion.icon)
        icon = NULL;
    /* The two icons share a bitmap view. Keep the Shuffle image with
     * its bar until it leaves the display, then reuse it for Repeat. */
    if (motion.shuffle_icon && icon && motion.original_icon.right + offset <= ScreenWidth) {
        motion.shuffle_icon = 0;
        motion.target_icon = motion.original_icon;
        View_SetEdgeConstraints(icon, motion.original_edges, 0);
        set_image(icon, RepeatImage);
        align_icon(bar, icon);
    }
    /* View_UpdatePendingBounds can reapply the template between ticks.
     * Keep its parent-relative left edge at the moving position too. */
    if (motion.track_bar) {
        int32_t edges[12];
        memcpy(edges, motion.bar_edges, sizeof edges);
        edges[5] += offset;
        View_SetEdgeConstraints(bar, edges, 0);
        if (!offset)
            motion.track_bar = 0;
    }
    move_strip(bar, shifted(motion.original_bar, offset),
               icon, shifted(motion.target_icon, offset));
}

static void frame(void *arg)
{
    (void)arg;
    if (!motion.timer)
        return;
    void *bar = slider();
    if (!bar || bar != motion.bar || !matches(bar, RepeatLabels)) {
        stop_timer();
        return;
    }
    uint32_t now;
    Clock_ReadMicroseconds(&now);
    /* Bound the jump after a slow redraw without replaying missed ticks. */
    uint32_t delta = now - motion.last;
    motion.last = now;
    motion.elapsed += delta < MaxStepUs ? delta : MaxStepUs;

    int offset = 0;
    if (motion.elapsed < DurationUs) {
        /* Match UI_SlideLayerIn's quadratic ease-out
         * (AnimationEaseOut_Update with UI_SlideEaseExponent, 2.0). */
        uint32_t left = ((DurationUs - motion.elapsed) * 1024u + DurationUs / 2) / DurationUs;
        offset = (motion.travel * left * left + (1u << 19)) >> 20;
    }
    /* Finish as soon as the curve reaches the final display pixel. */
    if (!offset)
        stop_timer();
    else if (BOUNDS(bar).left == motion.original_bar.left + offset)
        return;
    void *icon = NULL;
    if (motion.icon) {
        void *parent = RV_FIELD(bar, View_parent, void *);
        icon = parent ? View_FindViewById(parent, Icon) : NULL;
        if (icon != motion.icon) {
            void *strip = strip_view(bar);
            icon = strip ? View_FindViewById(strip, Icon) : NULL;
            if (!icon)
                icon = find_view(Icon);
        }
    }
    position(bar, icon, offset);
}

static void prepare_repeat(void *bar, void *icon, int animate)
{
    Rect b = BOUNDS(bar);
    if (b.right <= b.left || b.bottom <= b.top)
        return;
    motion.bar = bar;
    motion.original_bar = b;
    motion.inset = track_inset(bar, b.right - b.left);
    if (icon) {
        motion.icon = icon;
        motion.target_icon = motion.original_icon = BOUNDS(icon);
        memcpy(motion.original_edges, (uint8_t *)icon + View_constraints,
               sizeof motion.original_edges);
    }

    /* Apple slides the template itself when Shuffle is hidden. */
    if (!animate)
        return;
    motion.timer = rv_timer_start(self, FrameMs, 1, frame, NULL);
    if (!motion.timer)
        return;
    /* ShuffleSlider has a parent-relative left and a fixed width. */
    int32_t *edges = motion.bar_edges;
    memcpy(edges, (uint8_t *)bar + View_constraints, sizeof motion.bar_edges);
    motion.track_bar = edges[3] == 0 && (uint32_t)edges[4] == 0x80000002u &&
                       (uint32_t)edges[10] == 0x80000004u && edges[11] == b.right - b.left;
    if (motion.track_bar && shared_parent(bar, icon) &&
        RV_FIELD(bar, 0, uint32_t) == ADDR_OptionBarView_vtable &&
        matches(bar, ShuffleLabels) && INDEX(bar) < ModeCount &&
        motion.original_edges[9] == Slider &&
        (uint32_t)motion.original_edges[10] == 0x80000210u) {
        motion.paired = motion.shuffle_icon = 1;
        motion.shuffle_index = INDEX(bar);
        /* The Select redraw must match the last native Shuffle frame.
         * Only elapsed time moves the outgoing bar and its icon. */
        motion.travel = ScreenWidth;
        motion.target_icon = shifted(motion.original_icon, -ScreenWidth);
        int32_t links[12];
        memcpy(links, motion.original_edges, sizeof links);
        links[11] -= ScreenWidth;
        View_SetEdgeConstraints(icon, links, 0);
        motion.anchored = 1;
    } else {
        /* Unknown templates retain the single-strip entrance. */
        int edge = b.left + motion.inset;
        motion.travel = edge > 0 && edge < 300 ? 312 - edge : 256;
    }
    position(bar, icon, motion.travel);
}

static void display(void *bar, uint32_t base, uint32_t index, int animate)
{
    void *strip = strip_view(bar);
    void *icon = strip ? View_FindViewById(strip, Icon) : NULL;
    if (!icon)
        icon = find_view(Icon);
    restore(bar, icon);
    if (icon) {
        uint32_t type = RV_FIELD(icon, View_property_type, uint32_t);
        uint32_t image = RV_FIELD(icon, View_property, uint32_t);
        if ((type != Resource_BMap && type != Resource_Draw) ||
            (image != ShuffleImage && image != RepeatImage))
            icon = NULL;
    }
    if (base == RepeatLabels)
        prepare_repeat(bar, icon, animate);
    for (unsigned i = 0; i < ModeCount; i++)
        LABEL(bar,i) = base + i;
    if (icon && !motion.shuffle_icon) {
        set_image(icon, base == RepeatLabels ? RepeatImage : ShuffleImage);
        if (icon == motion.icon) {
            align_icon(bar, icon);
            place(icon, shifted(motion.target_icon, motion.timer ? motion.travel : 0));
        }
    }
    OptionBarView_SetSelected(bar, index);
    if (motion.timer) {
        motion.elapsed = 0;
        Clock_ReadMicroseconds(&motion.last);
    }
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
    int committed = 0;
    if (controller) {
        committed = finish_shuffle(controller);
        restart_idle(controller);
        bar = slider();
        if (!matches(bar, ShuffleLabels)) {
            if (committed) {
                return_to_playback(controller);
                return 1;
            }
            return 0;
        }
    }
    display(bar, RepeatLabels, index, controller != 0);
    if (committed)
        motion.committed_controller = controller;
    return 1;
}

/* Apple decides whether a track offers Genius before requesting the
 * next layout. At this call the event is a CppString. Skip hidden pages
 * before they draw, using the same Select handlers as a visible page. */
static uint32_t after_scrub(uint32_t controller, const char *const *event,
                            const void *next)
{
    const char *layout = event ? *event : NULL;
    if (layout && !strcmp(layout, "GotoGeniusLayout") &&
        !rv_setting_get_int(self, ShowGenius)) {
        const char *advance = rv_setting_get_int(self, ShowRatings)
            ? "HandleSelectGenius" : "HandleSelectRating";
        return MusicNowPlaying_DispatchAction((void *)controller, advance, 0);
    }
    if (layout && !strcmp(layout, "GotoRatingLayout") &&
        !rv_setting_get_int(self, ShowRatings))
        return MusicNowPlaying_DispatchAction((void *)controller, "HandleSelectRating", 0);
    return rv_hook_next(next, controller, (uintptr_t)event, 0, 0, 0, 0);
}

static uint32_t action(uint32_t controller, uint32_t name, uint32_t arg,
                       const void *next)
{
    if (name && arg != ActionSupportQuery) {
        /* Select on a visible Genius page normally opens Ratings. */
        if (!strcmp((const char *)name, "HandleSelectGenius") &&
            !rv_setting_get_int(self, ShowRatings))
            name = (uintptr_t)"HandleSelectRating";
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
                int committed = controller && motion.committed_controller == controller;
                display(bar, ShuffleLabels, saved_shuffle, 0);
                if (committed) {
                    return_to_playback(controller);
                    return 1;
                }
            } else if (select && rv_setting_get_int(self, ShowRepeat) &&
                       begin_repeat(bar, controller)) {
                return 1;
            }
        }
    }
    return rv_hook_next(next, controller, name, arg, 0, 0, 0);
}

/* Use Apple's no-slider branch when both strips are hidden. This still
 * lets the firmware offer chapter artwork or lyrics where available. */
static uint32_t skip_slider(uint32_t model, const void *next)
{
    uint32_t skip = rv_hook_next(next, model, 0, 0, 0, 0, 0);
    return skip || (!rv_setting_get_int(self, ShowShuffle) &&
                    !rv_setting_get_int(self, ShowRepeat));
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
    RV_HOOK_FILTER(RV_RAW_SITE(0), after_scrub),
    RV_HOOK_FILTER(RV_RAW_SITE(1), skip_slider),
    RV_HOOK_FILTER(RV_RAW_SITE(2), slider_ready),
    RV_HOOK_FILTER(RV_RAW_SITE(3), draw_slider),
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
