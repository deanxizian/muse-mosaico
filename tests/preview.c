// Offscreen integration test. Uses the same views, fonts and SDK canvas as the device.
#include "panel.h"
#include "defaults.h"
#include "muse_pixel.h"
#include "muse_mic_ring.h"
#include "capture.h"
#include <CoreGraphics/CoreGraphics.h>
#include <ImageIO/ImageIO.h>
#include <assert.h>
#include <stdio.h>
#include <string.h>

enum { N = 480 };
static _Alignas(16) uint16_t pixels[N*N], square[N*N], stripe[N*120];
static bool inspect_row;
static unsigned row_draws;
static lv_image_dsc_t texture;
static lv_obj_t *face, *settings, *canvas, *tiles, *home, *bluetooth;
static lv_indev_t *finger;
static lv_indev_data_t input;
static mo_state state = {.link=NET_ONLINE, .speaker=true, .wifi=true, .battery=82, .minute=9*60+41,
    .brightness=MO_BOOT_BRIGHTNESS, .volume=MO_BOOT_VOLUME, .sleep_s=60, .minimum=10, .device="MuseGadget-EMO1-DF4C2A"};
static const char *dest;
static int avatar_size;
static unsigned avatar_moves;
static unsigned presses, releases;
static bool on_settings, subpage;
static mo_action action;
static int arg;

static void flush(lv_display_t *display, const lv_area_t *area, uint8_t *buffer)
{
    int width = lv_area_get_width(area), rows = lv_area_get_height(area);
    int stride = lv_display_get_buf_active(display)->header.stride;
    assert(stride >= width*2);
    if (inspect_row && area->y1 <= 421 && area->y2 >= 421) {
        bool left = area->x1<=40 && area->x2>=40;
        bool right = area->x1<=440 && area->x2>=440;
        // A full colour transition must not be split between two flushes.
        assert(left == right);
        if (left) row_draws++;
    }
    if (muse_mic_ring_on())
        mo_capture_paint(buffer, stride, area->x1, area->y1, width, rows, false);
    for (int i=0;i<rows;++i)
        memcpy(pixels+(area->y1+i)*N+area->x1, buffer+i*stride, width*2);
    lv_display_flush_ready(display);
}

static void inspect_transition(bool start)
{
    if (start) row_draws=0;
    else assert(row_draws==1);
    inspect_row=start;
}

static void read_pointer(lv_indev_t *dev, lv_indev_data_t *data)
{
    (void)dev;
    *data = input;
}

static void send(mo_action what, int value)
{
    action = what;
    arg = value;
    if (what == PAIRING) {
        subpage = true;
        lv_obj_set_hidden(home, true);
        lv_obj_set_hidden(bluetooth, false);
    }
    if (what == PRESS) ++presses;
    if (what == RELEASE) ++releases;
    if (what == HOME || what == OPEN_SETTINGS) {
        on_settings = what == OPEN_SETTINGS;
        lv_tileview_set_tile(tiles, on_settings ? settings : face, LV_ANIM_OFF);
    }
}

static void place(int size, int y_offset)
{
    ++avatar_moves;
    avatar_size = size;
    texture = (lv_image_dsc_t) {
        .header = {.magic=LV_IMAGE_HEADER_MAGIC, .cf=LV_COLOR_FORMAT_RGB565, .w=size, .h=size, .stride=2*size},
        .data_size = 2*size*size, .data=(const uint8_t *)square,
    };
    lv_image_set_src(canvas, &texture);
    lv_obj_align(canvas, LV_ALIGN_CENTER, 0, y_offset);
}

static void draw(void)
{
    mo_frame(&state, on_settings, subpage);
    muse_pixel_set_size(avatar_size);
    muse_mode_t mode = state.phase == RECORDING || state.phase == CALL_HEAR ? MUSE_MODE_LISTENING :
        state.phase == REPLY || state.phase == CALL_SPEAK ? MUSE_MODE_SPEAKING :
        state.phase == WAITING ? MUSE_MODE_THINKING : MUSE_MODE_IDLE;
    muse_pixel_render(&(muse_pose_t){.mode=mode, .t=1.6f, .mode_t=1.2f, .level=state.level});
    muse_pixel_scale(square, avatar_size, 0, avatar_size-1, 0, avatar_size-1);
    if (!inspect_row) lv_obj_invalidate(lv_screen_active());
    lv_obj_update_layout(lv_screen_active());
    lv_refr_now(NULL);
}

static void touch(int x, int y, bool press)
{
    lv_tick_inc(45);
    input = (lv_indev_data_t){.point = {x,y}, .state = press ? LV_INDEV_STATE_PRESSED : LV_INDEV_STATE_RELEASED};
    lv_indev_read(finger);
    draw();
}
static void tap(int x, int y) { touch(x, y, true); touch(x, y, false); }

static void shot(const char *name)
{
    draw();
    static unsigned char rgb[N*N*3];
    for (int i=0; i<N*N; ++i) {
        unsigned px=pixels[i];
        rgb[3*i] = (px >> 11) * 255 / 31;
        rgb[3*i+1] = ((px >> 5) & 63) * 255 / 63;
        rgb[3*i+2] = (px & 31) * 255 / 31;
    }
    char path[1024];
    int len=snprintf(path, sizeof path, "%s/%s.png", dest, name);
    assert(len>0 && len<(int)sizeof path);
    CFURLRef url=CFURLCreateFromFileSystemRepresentation(NULL, (const UInt8 *)path, len, false);
    CGColorSpaceRef space=CGColorSpaceCreateDeviceRGB();
    CGDataProviderRef data=CGDataProviderCreateWithData(NULL, rgb, sizeof rgb, NULL);
    CGImageRef img=CGImageCreate(N, N, 8, 24, N*3, space, kCGImageAlphaNone, data, NULL, false, kCGRenderingIntentDefault);
    CGImageDestinationRef out=CGImageDestinationCreateWithURL(url, CFSTR("public.png"), 1, NULL);
    CGImageDestinationAddImage(out, img, NULL);
    assert(CGImageDestinationFinalize(out));
    CFRelease(out); CGImageRelease(img); CGDataProviderRelease(data); CGColorSpaceRelease(space); CFRelease(url);
    printf("rendered %s\n", name);
}

static bool has_text(lv_obj_t *o, const char *needle)
{
    if (lv_obj_is_hidden(o)) return false;
    if (lv_obj_check_type(o, &lv_label_class) && strstr(lv_label_get_text(o), needle)) return true;
    for (uint32_t i=0; i<lv_obj_get_child_count(o); ++i)
        if (has_text(lv_obj_get_child(o, i), needle)) return true;
    return false;
}

// Exercise RGB565 on both panel paths and partial, non-contiguous tiles.
static void capture_test(void)
{
    uint8_t data[40*43*2] = {0};
    muse_mic_ring_init(N, N, false, 70);
    assert(!muse_mic_ring_on());
    uint32_t gen = muse_mic_ring_generation();
    muse_mic_ring_set(true);
    assert(muse_mic_ring_generation()!=gen);
    muse_mic_ring_apply(data, 86, 220, 26, 40, 40);
    assert(data[12*86+38]==(MO_MIC_MINT>>8) && data[12*86+39]==(uint8_t)MO_MIC_MINT);
    uint8_t split[sizeof data] = {0};
    for (int y=0; y<40; y+=5) {
        mo_capture_paint(split+86*y, 86, 220, 26+y, 17, 5, true);
        mo_capture_paint(split+86*y+34, 86, 237, 26+y, 23, 5, true);
    }
    assert(!memcmp(data, split, sizeof data));
    memset(split,0,sizeof split);
    muse_mic_ring_apply(split, 86, 0, 0, 40, 40);
    muse_mic_ring_set(false);
    muse_mic_ring_apply(split, 86, 220, 26, 40, 40);
    for (unsigned i=0;i<sizeof split;i++) assert(!split[i]);
}

// Compare the actual label boxes, regardless of which four-character
// state text is visible. LVGL centres odd-width text with one pixel of rounding.
static int check_centres(lv_obj_t *o)
{
    if (lv_obj_is_hidden(o)) return 0;
    if (lv_obj_check_type(o, &lv_label_class)) {
        lv_area_t a;
        lv_obj_get_coords(o, &a);
        if (a.y1 >= 386 && lv_area_get_width(&a) > 50) {
            int mid = a.x1 < 240 ? 144 : 368;
            assert(a.x1 + a.x2 >= 2*mid-2 && a.x1 + a.x2 <= 2*mid);
            assert(a.y1 + a.y2 >= 840 && a.y1 + a.y2 <= 842);
            return a.x1 < 240 ? 1 : 2;
        }
    }
    int mask=0;
    for (uint32_t i=0;i<lv_obj_get_child_count(o);i++) mask |= check_centres(lv_obj_get_child(o,i));
    return mask;
}

enum { IDLE_BG = 0x191b22, GREY_BG = 0x303239, ACTIVE_BG = 0x79f5cc, HELD_BG = 0x43c69a };

static void check_colors(uint32_t left, uint32_t right)
{
    assert(pixels[421*N+40]==lv_color_to_u16(lv_color_hex(left)));
    assert(pixels[421*N+264]==lv_color_to_u16(lv_color_hex(right)));
}

static void check_controls(void)
{
    // Check the actual rendered spans and their backgrounds, including
    // when pressed and while the voice task disables the other button.
    for (int x=0; x<N; ++x) {
        bool inside = (x>=24 && x<232) || (x>=248 && x<456);
        assert((pixels[421*N+x]!=0)==inside);
    }
    for (int i=0;i<2;i++) {
        int x=128+224*i;
        for (int y=379; y<N; ++y) assert((pixels[y*N+x]!=0)==(y>=386 && y<456));
    }
    if (state.phase>=DIALING) check_colors(ACTIVE_BG,GREY_BG);
    if (state.phase==RECORDING || state.phase==WAITING) check_colors(GREY_BG,ACTIVE_BG);
    if (state.phase==REPLY) check_colors(IDLE_BG,IDLE_BG);
    assert(check_centres(face)==3);
    assert(!has_text(face, "在线"));
    for (int p=0; p<N; ++p)
        assert(!pixels[p] && !pixels[(N-1)*N+p] && !pixels[p*N] && !pixels[p*N+N-1]);
    assert((pixels[38*N+239]==MO_MIC_MINT)==muse_mic_ring_on());
}

static unsigned swipe_calls, avatar_taps;

static void mock_volume(lv_event_t *e)
{
    if (lv_event_get_code(e)==LV_EVENT_PRESSING) swipe_calls++;
}

static void mock_avatar(lv_event_t *e)
{
    (void)e;
    avatar_taps++;
}

static void vertical_drag(int x, int from, int to)
{
    for (int i=0; i<=12; ++i) touch(x, from+(to-from)*i/12, true);
    touch(x,to,false);
}

static lv_obj_t *reader_scroller(lv_obj_t *o)
{
    if (lv_obj_is_hidden(o)) return NULL;
    if (lv_obj_is_scrollable(o) && lv_obj_get_scroll_bottom(o)>0 &&
        lv_obj_get_scroll_dir(o)==LV_DIR_VER) return o;
    for (uint32_t i=0; i<lv_obj_get_child_count(o); ++i) {
        lv_obj_t *match=reader_scroller(lv_obj_get_child(o,i));
        if (match) return match;
    }
    return NULL;
}

// Like the device, the tileview accepts programmatic navigation but no swiping.
static void drag(int from, int to)
{
    for (int i = 0; i <= 12; i++) touch(from+(to-from)*i/12, 85, true);
    touch(to,85,false);
}

int main(int argc, char **argv)
{
    assert(argc == 2);
    dest = argv[1];
    capture_test();
    lv_init();
    lv_display_t *d=lv_display_create(N,N);
    lv_display_set_color_format(d, LV_COLOR_FORMAT_RGB565);
    lv_display_set_buffers(d, stripe, NULL, sizeof stripe, LV_DISPLAY_RENDER_MODE_PARTIAL);
    lv_display_set_flush_cb(d, flush);
    finger = lv_indev_create();
    lv_indev_set_type(finger, LV_INDEV_TYPE_POINTER);
    lv_indev_set_read_cb(finger, read_pointer);
    lv_indev_set_mode(finger, LV_INDEV_MODE_EVENT);
    tiles=lv_tileview_create(lv_screen_active());
    lv_obj_remove_style_all(tiles);
    lv_obj_set_size(tiles, N, N);
    face=lv_tileview_add_tile(tiles,0,0,LV_DIR_RIGHT);
    settings=lv_tileview_add_tile(tiles,1,0,LV_DIR_LEFT);
    lv_obj_update_layout(tiles);
    lv_tileview_set_tile(tiles,face,LV_ANIM_OFF);
    lv_obj_set_scrollable(tiles,false);
    canvas=lv_image_create(face);
    home=lv_obj_create(settings);
    lv_obj_remove_style_all(home);
    lv_obj_set_size(home,N,N);
    lv_obj_set_scrollable(home,false);
    // Reproduce both stock event registrations and keep avatar taps alive.
    lv_obj_set_clickable(canvas,true);
    lv_obj_add_event_cb(canvas,mock_avatar,LV_EVENT_CLICKED,NULL);
    lv_obj_add_event_cb(face,mock_volume,LV_EVENT_ALL,NULL);
    lv_obj_add_event_cb(canvas,mock_volume,LV_EVENT_ALL,NULL);
    lv_obj_send_event(canvas,LV_EVENT_PRESSING,NULL);
    lv_obj_send_event(face,LV_EVENT_PRESSING,NULL);
    assert(swipe_calls==2);
    mo_unbind_volume_swipes(face,canvas,mock_volume);
    lv_obj_send_event(canvas,LV_EVENT_PRESSING,NULL);
    lv_obj_send_event(face,LV_EVENT_PRESSING,NULL);
    assert(swipe_calls==2);
    mo_mount(face, home, canvas, (mo_driver){send,place});
    bluetooth=lv_obj_create(settings);
    lv_obj_remove_style_all(bluetooth);
    lv_obj_set_size(bluetooth,N,N);
    mo_header(bluetooth,"蓝牙配对",NULL);
    lv_obj_set_hidden(bluetooth,true);
    shot("home");
    check_colors(IDLE_BG,IDLE_BG);
    check_controls();
    assert(has_text(face,"语音通话") && has_text(face,"按住留言") && !has_text(face,"AI 键"));
    // The status row reserves the centre for the mic. Neither the clock
    // width nor battery/charging changes may move the other controls.
    uint16_t wifi_crop[32][34], gear_crop[32][34], clock_colon[32][5];
    for (int y=0;y<32;y++) {
        memcpy(wifi_crop[y],pixels+(30+y)*N+110,sizeof wifi_crop[y]);
        memcpy(gear_crop[y],pixels+(30+y)*N+417,sizeof gear_crop[y]);
        memcpy(clock_colon[y],pixels+(30+y)*N+63,sizeof clock_colon[y]);
    }
    const int minutes[]={11*60+11, 20*60+8, 23*60+59, 0, 8*60+8, -1, 1440};
    const int powers[]={9, 51, 99, 100, 0, -1, 103};
    for (unsigned i=0;i<sizeof(minutes)/sizeof(minutes[0]);i++) {
        state.minute=minutes[i];
        state.battery=powers[i];
        state.charging=(i==1 || i==3);
        state.usb=state.charging || state.battery<0;
        draw();
        assert(has_text(face,LV_SYMBOL_USB)==(state.usb && state.battery<0));
        for (int y=0;y<32;y++) {
            assert(!memcmp(wifi_crop[y],pixels+(30+y)*N+110,sizeof wifi_crop[y]));
            assert(!memcmp(gear_crop[y],pixels+(30+y)*N+417,sizeof gear_crop[y]));
            if (state.minute>=0 && state.minute<1440)
                assert(!memcmp(clock_colon[y],pixels+(30+y)*N+63,sizeof clock_colon[y]));
            for(int x=145;x<312;x++) assert(!pixels[(30+y)*N+x]);
        }
        // At midnight with 100% charge both labels contain "00". Compare the
        // actual glyphs on the same scanlines, including the baseline.
        if (state.minute==0 && state.battery==100) {
            bool ink=false;
            for (int y=30;y<62;y++) {
                const uint16_t *row=pixels+y*N;
                assert(!memcmp(row+31,row+348,32*sizeof(*row)));
                for (int x=31;x<63;x++) ink |= row[x]!=0;
            }
            assert(ink);
        }
        if (i==0) shot("low-power");
        if (i==1) shot("charging-half");
        if (i==5) shot("usb-power");
    }
    assert(has_text(face,"--:--") && has_text(face,"100%"));
    uint16_t suffix[24][20];
    for (int y=0;y<24;y++) memcpy(suffix[y],pixels+(34+y)*N+380,sizeof suffix[y]);
    state.minute=9*60+41;
    for (int charging=0;charging<2;charging++) {
        // A plugged-in unit can report zero charging current. Valid battery
        // readings still take priority over the USB placeholder.
        state.usb=true;
        state.charging=charging;
        for (int power=0;power<=100;power++) {
            state.battery=power;
            draw();
            assert(!has_text(face,LV_SYMBOL_USB));
            assert(has_text(face,LV_SYMBOL_CHARGE)==state.charging);
            char expected[12];
            snprintf(expected,sizeof expected,"%d%%",power);
            assert(has_text(face,expected));
            // The percent sign stays at the same pixel across digit counts.
            // No outline, colour fill or overlap with the settings hit area.
            for (int y=0;y<24;y++) {
                assert(!memcmp(suffix[y],pixels+(34+y)*N+380,sizeof suffix[y]));
                assert(!memcmp(gear_crop[y+4],pixels+(34+y)*N+417,sizeof gear_crop[0]));
                for (int x=400;x<417;x++) assert(!pixels[(34+y)*N+x]);
                for (int x=312;x<400;x++) {
                    uint16_t p=pixels[(34+y)*N+x];
                    assert(p!=MO_MIC_MINT && p!=lv_color_to_u16(lv_color_hex(0xFFCB7A)));
                    if (y<3 || y>=21) assert(!p);
                }
            }
        }
    }
    state.battery=82;
    state.usb=state.charging=false;
    draw();
    tap(370,46);
    assert(!on_settings);
    touch(410,46,true);
    shot("gear-press");
    assert(!on_settings && pixels[46*N+410]!=0);
    touch(410,46,false);
    assert(on_settings);
    tap(50,46);
    assert(!on_settings);
    action=NONE;
    tap(240,205);
    assert(avatar_taps==1);
    vertical_drag(240,310,110);
    vertical_drag(240,110,310);
    vertical_drag(42,312,110);
    vertical_drag(42,110,312);
    assert(swipe_calls==2 && action==NONE && state.volume==90 && state.speaker);
    drag(400,70);
    assert(lv_tileview_get_tile_active(tiles)==face && lv_obj_get_scroll_x(tiles)==0);
    inspect_transition(true);
    touch(153,425,true);
    inspect_transition(false);
    check_colors(ACTIVE_BG,GREY_BG);
    shot("call-press");
    check_controls();
    assert(pixels[421*N+40]==MO_MIC_MINT);
    touch(153,425,false);
    assert(pixels[421*N+40]==MO_MIC_MINT);
    lv_tick_inc(220);
    draw();
    check_colors(ACTIVE_BG,GREY_BG);
    assert(has_text(face,"正在拨号"));
    assert(action==DIAL && presses==0 && releases==0);
    action=NONE;
    tap(153,425);
    assert(action==NONE);
    tap(315,419);
    assert(action==NONE && presses==0 && releases==0);
    lv_tick_inc(1350);
    inspect_transition(true);
    draw();
    inspect_transition(false);
    check_colors(IDLE_BG,IDLE_BG);
    tap(128,420);
    assert(action==DIAL);
    lv_tick_inc(500);
    draw();
    check_colors(ACTIVE_BG,GREY_BG);
    state.phase=DIALING;
    inspect_transition(true);
    draw();
    inspect_transition(false);
    assert(has_text(face,"结束通话") && has_text(face,"正在拨号"));
    check_colors(ACTIVE_BG,GREY_BG);
    unsigned initial_moves=avatar_moves;
    state.phase=HANGING_UP;
    state.caption="Hanging up...";
    draw();
    assert(!has_text(face,"正在结束") && avatar_size==300);
    state.phase=IDLE;
    state.caption="Call ended";
    draw();
    assert(avatar_moves==initial_moves && !has_text(face,"通话已结束"));
    state.caption="";
    check_colors(IDLE_BG,IDLE_BG);
    tap(315,419);
    assert(presses == 1 && releases == 1 && arg==1);
    lv_tick_inc(230);
    draw();
    check_colors(IDLE_BG,IDLE_BG);
    inspect_transition(true);
    touch(315,426,true);
    inspect_transition(false);
    shot("press");
    check_colors(GREY_BG,ACTIVE_BG);
    assert(pixels[421*N+264]==MO_MIC_MINT);
    check_controls();
    lv_tick_inc(400);
    state.phase=RECORDING;
    muse_mic_ring_set(true);
    state.level=0.73f;
    state.caption="Recording...";
    shot("record");
    assert(pixels[421*N+264]==MO_MIC_MINT);
    check_controls();
    assert(avatar_size==300 && has_text(face,"松开发送"));
    touch(230,404,false);
    assert(presses == 2 && releases == 2 && arg==0);
    muse_mic_ring_set(false);
    state.phase=WAITING;
    state.caption="Sending voice note";
    shot("sending");
    check_colors(GREY_BG,ACTIVE_BG);
    check_controls();
    assert(avatar_size==300 && has_text(face,"正在发送"));
    state.caption="Note sent, waiting for Muse";
    state.reply="上次对话";
    shot("waiting");
    lv_tick_inc(5000);
    draw();
    check_colors(GREY_BG,ACTIVE_BG);
    check_controls();
    assert(has_text(face,"等待回复") && !has_text(face,"Note sent"));
    action=NONE;
    tap(128,420);
    tap(352,420);
    assert(action==NONE && presses==2 && releases==2);
    assert(avatar_size==300);
    tap(208,332);
    assert(!has_text(face,"上次对话"));
    state.phase=REPLY;
    state.caption="去海边的话，今天下午四点出发正好。记得带上一件薄外套。";
    static char long_reply[4200];
    const char *block="沿着海边往灯塔走，傍晚的光会落在右手边的海面上。路上有几处长椅，可以坐下来等日落。\n\n";
    strcat(long_reply, state.caption);
    strcat(long_reply, "\n\n");
    for (int j=0;j<18;++j) strcat(long_reply, block);
    state.reply=long_reply;
    state.revision=1;
    inspect_transition(true);
    draw();
    inspect_transition(false);
    shot("reply");
    check_controls();
    assert(has_text(face,"按住留言") && has_text(face,"语音通话") && has_text(face,"去海边"));
    assert(!has_text(face,"正在回复") && avatar_size==210);
    tap(211,325);
    assert(has_text(face,"完整回复") && has_text(face,"1 / 3"));
    tap(53,42);
    assert(!has_text(face,"完整回复"));
    // A new call is allowed while the SDK is still pacing the text.
    action=NONE;
    tap(128,420);
    assert(action==DIAL);
    lv_tick_inc(500);
    draw();
    check_colors(ACTIVE_BG,GREY_BG);
    action=NONE;
    tap(128,420);
    assert(action==NONE);
    lv_tick_inc(12000);
    draw();
    check_controls();
    state.phase=IDLE;
    shot("note-finished");
    assert(has_text(face,"按住留言") && has_text(face,"去海边"));
    check_colors(IDLE_BG,IDLE_BG);
    // An answer remains readable if the caption outlives the active turn.
    assert(!has_text(face, LV_SYMBOL_LIST));
    tap(211,325);
    shot("reader");
    lv_obj_t *scroll=reader_scroller(face);
    assert(scroll && lv_obj_get_scroll_y(scroll)==0);
    vertical_drag(230,320,134);
    assert(lv_obj_get_scroll_y(scroll)>0 && swipe_calls==2);
    assert(has_text(face,"1 / 3"));
    tap(351,424);
    shot("next");
    assert(has_text(face,"2 / 3"));
    tap(124,427);
    assert(has_text(face,"1 / 3"));
    // Model a retraction while the complete reply is open, then an owner change.
    state.revision++;
    state.reply="";
    state.caption="";
    draw();
    assert(!has_text(face,"去海边") && !has_text(face,"完整回复"));
    state.reply="上次对话";
    state.caption="上次对话";
    state.revision++;
    draw();
    tap(233,326);
    assert(has_text(face,"上次对话"));
    state.link=NET_REPAIR;
    state.caption="";
    draw();
    assert(!has_text(face,"上次对话"));
    state.link=NET_ONLINE;
    state.reply="";
    state.phase=DIALING;
    state.caption="Connecting";
    shot("dialing");
    check_controls();
    state.phase=CALL_HEAR;
    state.caption="In a call, press to hang up";
    muse_mic_ring_set(true);
    draw();
    assert(has_text(face,"00:00") && !has_text(face,"正在聆听"));
    lv_tick_inc(17000);
    shot("call");
    assert(has_text(face,"00:17"));
    uint16_t colon[24][6];
    for (int i=0;i<24;i++) memcpy(colon[i], pixels+(409+i)*N+365, sizeof colon[i]);
    check_controls();
    assert(has_text(face,"结束通话") && !has_text(face,"按住留言") && !has_text(face,"AI 键"));
    action=NONE;
    tap(352,420);
    assert(action==NONE);
    tap(430,46);
    assert(on_settings && pixels[38*N+239]==MO_MIC_MINT);
    lv_tick_inc(44000);
    muse_mic_ring_set(false);
    draw();
    assert(pixels[38*N+239]==0);
    tap(50,46);
    assert(!on_settings && has_text(face,"01:01"));
    for (int i=0;i<24;i++)
        assert(!memcmp(colon[i], pixels+(409+i)*N+365, sizeof colon[i]));
    state.phase=CALL_WAIT;
    state.level=0;
    lv_tick_inc(1000);
    draw();
    assert(has_text(face,"01:02"));
    check_controls();
    muse_mic_ring_set(true);
    action=NONE;
    touch(128,420,true);
    state.phase=IDLE;
    muse_mic_ring_set(false);
    draw();
    touch(128,420,false);
    assert(action==NONE);
    touch(128,420,true);
    state.phase=CALL_HEAR;
    draw();
    touch(128,420,false);
    assert(action==NONE);
    assert(has_text(face,"00:00"));
    state.phase=CALL_SPEAK;
    state.level=0.8f;
    lv_tick_inc(61000);
    state.caption="我在这里。";
    shot("speaking");
    assert(has_text(face,"01:01"));
    check_controls();
    touch(128,420,true);
    shot("hangup-press");
    check_colors(HELD_BG,GREY_BG);
    touch(128,420,false);
    assert(action==HANGUP && presses==2 && releases==2);
    unsigned before_close=avatar_moves;
    assert(avatar_size==210);
    state.phase=HANGING_UP;
    state.caption="Hanging up...";
    lv_tick_inc(220);
    shot("ending");
    assert(has_text(face,"01:01") && has_text(face,"我在这里。"));
    assert(!has_text(face,"正在结束") && !has_text(face,"Hanging up"));
    check_controls();
    action=NONE;
    tap(128,420);
    tap(352,420);
    assert(action==NONE);
    state.caption="CALL ENDED";
    draw();
    assert(avatar_moves==before_close && !has_text(face,"通话已结束"));
    state.phase=IDLE;
    state.level=0;
    inspect_transition(true);
    draw();
    inspect_transition(false);
    check_colors(IDLE_BG,IDLE_BG);
    shot("call-finished");
    assert(has_text(face,"语音通话") && has_text(face,"按住留言"));
    assert(!has_text(face,"我在这里。") && !has_text(face,"通话已结束"));
    assert(avatar_size==300 && avatar_moves==before_close+1);
    // The final notice may arrive after an empty frame, or the view can
    // go straight from the call to idle. Neither may bring the card back.
    const char *late[]={"", "Ending call", "Call ended", "CALL ENDED", ""};
    for (size_t i=0;i<sizeof(late)/sizeof(late[0]);++i) {
        state.caption=late[i];
        lv_tick_inc(i==4 ? 10010 : 60);
        draw();
        check_colors(IDLE_BG,IDLE_BG);
        assert(avatar_size==300 && avatar_moves==before_close+1);
        assert(!has_text(face,"通话已结束") && !has_text(face,"CALL ENDED"));
    }
    state.phase=CALL_SPEAK;
    state.caption="我在这里。";
    draw();
    assert(avatar_size==210);
    state.phase=IDLE;
    state.caption="CALL ENDED";
    draw();
    assert(avatar_size==300 && !has_text(face,"通话已结束"));
    state.caption="MUSE ENDED THE CALL";
    draw();
    assert(has_text(face,"Muse 已结束通话"));
    state.caption="CALL FAILED";
    draw();
    assert(has_text(face,"通话失败"));
    check_colors(IDLE_BG,IDLE_BG);
    // Pressing the other key directly on a reply starts a fresh note.
    state.phase=REPLY;
    state.caption="可以继续了。";
    draw();
    action=NONE;
    touch(315,426,true);
    assert(action==PRESS && presses==3);
    check_colors(GREY_BG,ACTIVE_BG);
    state.phase=RECORDING;
    lv_tick_inc(350);
    draw();
    touch(315,426,false);
    assert(action==RELEASE && releases==3 && arg==0);
    state.phase=IDLE;
    state.caption="";
    draw();
    state.phase=RECORDING;
    // A physical AI key hold has no touchscreen press event.
    draw();
    check_colors(GREY_BG,ACTIVE_BG);
    state.phase=WAITING;
    draw();
    check_colors(GREY_BG,ACTIVE_BG);
    state.phase=FAILURE;
    state.caption="No Wi-Fi";
    draw();
    check_colors(IDLE_BG,IDLE_BG);
    state.phase=IDLE;
    state.caption="";
    draw();
    state.charging=true;
    state.battery=100;
    shot("charging");
    state.charging=false;
    tap(430,46);
    assert(on_settings);
    shot("settings");
    drag(55,420);
    assert(lv_tileview_get_tile_active(tiles)==settings && lv_obj_get_scroll_x(tiles)==N);
    assert(!has_text(settings,"更多") && has_text(settings,"40%") && has_text(settings,"90%"));
    assert(has_text(settings,"专属旁聊"));
    static uint16_t before[N*N];
    memcpy(before,pixels,sizeof(before));
    tap(397,45);
    assert(action==PAIRING && subpage);
    assert(!has_text(settings,"屏幕亮度"));
    // Return from the SDK page without ticking mo_frame. The first visible
    // frame must match the prior settings image exactly.
    lv_obj_set_hidden(bluetooth,true);
    lv_obj_set_hidden(home,false);
    subpage=false;
    lv_obj_invalidate(lv_screen_active());
    lv_refr_now(NULL);
    assert(!memcmp(before,pixels,sizeof before));
    draw();
    assert(!memcmp(before,pixels,sizeof before));
    tap(419,124);
    assert(action==BRIGHTER && arg==50);
    tap(419,210);
    assert(action==LOUDER && arg==95);
    tap(261,210);
    assert(action==SOFTER && arg==85);
    tap(130,300);
    assert(action==SPEAKER && arg==0);
    tap(110,394);
    assert(action==NETWORK);
    tap(50,47);
    assert(!on_settings && lv_tileview_get_tile_active(tiles)==face && lv_obj_get_scroll_x(tiles)==0);
    state.reply="";
    state.wifi=false;
    state.minute=-1;
    state.link=NET_NEED_KEY;
    shot("setup");
    tap(220,420);
    assert(action==SDK_KEY);
    state.link=NET_PAIR;
    shot("pair");
    tap(250,420);
    shot("instructions");
    tap(53,42);
    state.link=NET_NO_WIFI;
    state.battery=13;
    shot("offline");
    tap(255,425);
    assert(action==NETWORK);
    state.link=NET_ONLINE;
    draw();
    touch(260,420,true);
    state.guarded=true;
    draw();
    touch(260,420,false);
    assert(presses==4 && releases==4);
    state.link = NET_PAIR;
    strcpy(state.pending_fp,"f013a98c");
    shot("usb");
    assert(has_text(lv_layer_top(),"f013a98c"));
    action=NONE;
    tap(333,409);
    assert(action==NONE);
    lv_tick_inc(700);
    tap(333,409);
    assert(action==IMPORT_ACCEPT);
    tap(117,404);
    assert(action==IMPORT_CANCEL);
    action=NONE;
    touch(338,408,true);
    state.pending_fp[0]=0;
    draw();
    touch(338,408,false);
    assert(action==NONE && !has_text(lv_layer_top(),"f013a98c"));
    state.link=NET_FAILED;
    state.wifi=true;
    strcpy(state.proxy,"192.168.100.123:6153");
    shot("proxy");
    assert(has_text(lv_layer_top(),"SOCKS5") && has_text(lv_layer_top(),state.proxy));
    tap(337,413);
    assert(action==NONE);
    lv_tick_inc(660);
    tap(337,413);
    assert(action==IMPORT_ACCEPT);
    tap(118,415);
    assert(action==IMPORT_CANCEL);
    state.proxy[0]=0;
    draw();
    assert(!has_text(lv_layer_top(),"SOCKS5"));
    assert(swipe_calls==2);
    puts("Status row, fixed clock columns, battery states and settings touch tests passed.");
    puts("Volume swipe removal, reader scroll and settings +/- tests passed.");
    puts("Synchronized voice controls, delayed dial, partial display flush tests passed.");
    puts("Single avatar resize at hang-up, late receipts and immediate reply controls tests passed.");
    puts("LVGL touch tests passed.");
    lv_deinit();
    return 0;
}
