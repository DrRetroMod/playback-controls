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
    Slider = 0x0dad0901, Icon = 0x0dad0902,
    ShuffleLabels = 0x0dad0852, RepeatLabels = 0x0dad0b9a,
    ShuffleImage = 0x0dad087f, RepeatImage = 0x0dad0866,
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

static void display(void *bar, uint32_t base, uint32_t index)
{
    for (unsigned i = 0; i < ModeCount; i++)
        LABEL(bar,i) = base + i;
    void *icon = find_view(Icon);
    if (icon && RV_FIELD(icon, 0x40, uint32_t) == Resource_BMap) {
        uint32_t *image = &RV_FIELD(icon, View_property, uint32_t);
        uint32_t target = base == RepeatLabels ? RepeatImage : ShuffleImage;
        if ((*image == ShuffleImage || *image == RepeatImage) && *image != target) {
            *image = target;
            BitmapView_InvalidateBitmap(icon);
        }
    }
    OptionBarView_SetSelected(bar, index);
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
    display(bar, RepeatLabels, index);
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
                display(bar, ShuffleLabels, saved_shuffle);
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
        display(bar, ShuffleLabels, original);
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
static const struct rv_descriptor extension = {
    .size = sizeof extension,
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
