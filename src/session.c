#include "session.h"
#include <string.h>
#include <stdio.h>

// This quick setup is for a LAN proxy. The full Wi-Fi editor still supports
// host names and authenticated servers.
bool mo_socks_endpoint(const uint8_t data[6], char host[16], uint16_t *port)
{
    bool local = data[0] == 10 || (data[0] == 192 && data[1] == 168) ||
                 (data[0] == 172 && data[1] >= 16 && data[1] <= 31);
    *port = (uint16_t)((data[4] << 8) | data[5]);
    if (!local || !*port) return false;
    snprintf(host, 16, "%u.%u.%u.%u", data[0], data[1], data[2], data[3]);
    return true;
}

static bool filled(const char *str) { return str && *str; }
static bool live(mo_phase phase) { return phase >= DIALING && phase <= HANGING_UP; }

static bool same(const char *s, const char *key) { return s && strcmp(s, key) == 0; }

// A local hang-up is acknowledged by the controls returning to idle. The
// SDK can clear the call view before or after it replaces "Hanging up..."
// with its timed receipt. Neither is a new line of conversation.
static bool call_receipt(const char *c)
{
    return same(c, "Hanging up...") || same(c, "Ending call") ||
           same(c, "CALL ENDED") || same(c, "Call ended");
}

mo_face mo_present(const mo_state *s)
{
    mo_face f = {.status = "", .button = "按住留言", .hint = ""};
    const char *c = s->caption;
    if (live(s->phase)) {
        f.live = f.voice = true;
        f.call = s->phase == HANGING_UP ? NONE : HANGUP;
        // After connection the right-hand slot shows elapsed time. The
        // SDK's LISTENING state includes silence while waiting for a reply.
        f.button = s->phase == DIALING ? "正在拨号" : "";
        f.caption = s->phase != HANGING_UP && filled(mo_chinese(c)) &&
                    !same(c, "Connecting to Muse...") && !same(c, "Connecting") &&
                    (s->phase == CALL_SPEAK || !call_receipt(c));
        return f;
    }
    if (s->phase == RECORDING) {
        f.voice = true;
        f.button = "松开发送";
        return f;
    }
    switch (s->link) {
    case NET_BOOT:
        f.button = "正在启动"; break;
    case NET_NEED_KEY:
        f.status = "首次设置"; f.button = "输入 SDK 令牌";
        f.action = SDK_KEY; break;
    case NET_PAIR: case NET_REPAIR:
        f.status = s->link == NET_REPAIR ? "重新配对" : "等待配对";
        f.button = "查看配对步骤";
        f.hint = filled(s->device) ? s->device : "";
        f.action = SETUP; break;
    case NET_PAIRING:
        f.button = "正在配对"; break;
    case NET_NO_WIFI: case NET_FAILED:
        f.status = "离线";
        f.button = s->wifi ? "检查 Muse 连接" : "设置 Wi-Fi";
        f.action = s->wifi ? CONNECTION : NETWORK; break;
    case NET_CONNECTING:
        f.status = "连接中"; f.button = "连接设置";
        f.action = s->wifi ? CONNECTION : NETWORK; break;
    case NET_ONLINE:
        f.voice = true;
        f.caption = filled(mo_chinese(c)) && !(s->phase == IDLE && call_receipt(c));
        if (s->phase == WAITING) {
            // Receipts should not reflow the avatar like a reply. Retain errors
            // and actual text even when the voice task is still waiting.
            bool sending = same(c, "Sending voice note") || same(c, "ASKING MUSE...");
            f.button = sending ? "正在发送" : "等待回复";
            if (sending || same(c, "Note sent, waiting for Muse") ||
                same(c, "WAITING FOR MUSE...") || same(c, "Recording...")) f.caption = false;
        } else {
            // The note has arrived. Caption pacing can continue in the
            // background while either button starts the next interaction.
            if (s->phase == FAILURE && !f.caption) f.status = "连接异常";
            f.action = PRESS;
            f.call = DIAL;
        }
        break;
    }
    return f;
}

// A change in connectivity, a modal or a lost touch may never strand the microphone.
// A setup button becoming a talk button under a finger cannot start a turn, either.
mo_action mo_touch(mo_session *m, const mo_state *s, bool down)
{
    if (!down) {
        if (!m->down) return NONE;
        m->down = false;
        return RELEASE;
    }
    if (m->down || m->reading || s->guarded || mo_present(s).action != PRESS) return NONE;
    m->down = true;
    return PRESS;
}

void mo_session_sync(mo_session *m, const mo_state *s)
{
    if (s->revision != m->revision || !filled(s->reply) || s->guarded ||
        s->phase == RECORDING || live(s->phase) || s->link == NET_NEED_KEY ||
        s->link == NET_PAIR || s->link == NET_REPAIR || s->link == NET_PAIRING) {
        m->reading = false;
        m->offset = 0;
    }
    m->revision = s->revision;
}

// Don't display the uninitialized RTC before sync.
int mo_local_minute(int64_t unix_s, int utc_offset_min)
{
    if (unix_s < 1704067200 || utc_offset_min < -720 || utc_offset_min > 840) return -1;
    return (int)((unix_s / 60 + utc_offset_min) % 1440);
}

int mo_server_minute(int64_t server_s, int64_t since_us, int64_t now_us, int offset_min)
{
    if (server_s < 1704067200 || server_s > 4102444800LL || since_us < 0 || now_us < since_us) return -1;
    return mo_local_minute(server_s + (now_us - since_us) / 1000000, offset_min);
}

static int bound(int v, int min) { return v < min ? min : v > 100 ? 100 : v; }

int mo_adjust(mo_action what, const mo_state *s)
{
    switch (what) {
    case BRIGHTER: case DIMMER: return bound(s->brightness + (what == BRIGHTER ? 10 : -10), s->minimum);
    case LOUDER: case SOFTER: return bound(s->volume + (what == LOUDER ? 5 : -5), 0);
    case SPEAKER: return !s->speaker;
    case SCREEN_TIMEOUT: {
        static const int choices[] = {15, 30, 60, 120, 300, 0};
        for (unsigned i = 0; i < sizeof(choices) / sizeof(choices[0]); ++i)
            if (s->sleep_s == choices[i]) return choices[(i + 1) % 6];
        return 30;
    }
    default: return 0;
    }
}

// Keep LVGL labels short even for a 32 KiB answer. Each segment scrolls vertically.
size_t mo_boundary(const char *text, size_t start)
{
    size_t next = start;
    while (text[next] && next - start < PAGE_BYTES) ++next;
    if (text[next]) {
        while (next > start && ((unsigned char)text[next] & 0xc0) == 0x80) --next;
        if (next == start) return start + PAGE_BYTES;  // malformed data cannot stall the reader
        for (size_t i = next; i > start + PAGE_BYTES * 3 / 4; --i)
            if (text[i-1] == '\n' || text[i-1] == ' ') return i;
    }
    return next;
}

size_t mo_previous(const char *text, size_t start)
{
    size_t here = 0, next;
    while ((next = mo_boundary(text, here)) < start && next > here) here = next;
    return here;
}

const char *mo_menu(const char *text)
{
    static const struct { const char *en, *zh; } values[] = {
        {"Starting", "启动中"}, {"Ready to pair", "等待配对"}, {"App connected", "手机已连接"},
        {"Confirm pairing", "确认配对"}, {"Connecting", "连接中"}, {"Online", "在线"},
        {"Offline", "离线"}, {"Error", "连接异常"}, {"Not set up", "未设置"},
        {"Saved", "已保存"}, {"Connected", "已连接"}, {"Can't connect", "连接失败"},
        {"Starting...", "正在启动"}, {"Connecting...", "连接中"}, {"Joining...", "正在连接"},
        {"Can't join; retrying", "连接失败，正在重试"}, {"No saved network nearby", "附近没有已保存的网络"},
        {"Pair in the Muse app", "等待手机配对"}, {"Waiting for Wi-Fi", "等待 Wi-Fi"},
        {"Connects when you talk", "通话时连接"}, {"Device needs pairing again", "需要重新配对"},
        {"VM locked: unlock it in the app", "请在手机 Muse 解锁助手"}, {"VM refused this device", "助手拒绝连接"},
        {"VM device auth unavailable", "暂时无法验证设备"}, {"VM failed the device-key check", "设备验证失败"},
        {"VM attestation failed", "助手验证失败"}, {"Waiting for network time", "正在校时"},
        {"Device-side error, retrying", "设备异常，正在重试"}, {"Noise handshake failed", "安全连接失败"},
        {"Can't reach Muse's server", "无法连接 Muse 服务器"}, {"Not paired", "未配对"},
        {"Token rejected", "令牌无效"}, {"No Muse server", "未设置 Muse 服务器"},
        {"VM refused the token", "助手拒绝了令牌"}, {"Socket error", "网络连接异常"},
        {"Out of memory", "内存不足"}, {"Subscribe failed", "接收回复失败"}
    };
    for (size_t i = 0; i < sizeof(values) / sizeof(values[0]); ++i)
        if (!strcmp(text, values[i].en)) return values[i].zh;
    return text;
}

// Only called for SDK diagnostics on the UI task. Never rewrite names or chat content.
const char *mo_detail(const char *text)
{
    static char line[128];
    const char *label = mo_menu(text);
    if (label != text) return label;
    static const char http[] = "VM connect failed (HTTP ";
    static const char host[] = "Can't reach ";
    if (!strncmp(text, http, sizeof(http)-1)) {
        snprintf(line, sizeof line, "助手连接失败 (HTTP %s", text + sizeof(http)-1);
        return line;
    }
    if (!strncmp(text, host, sizeof(host)-1)) {
        snprintf(line, sizeof line, "无法连接 %s", text + sizeof(host)-1);
        return line;
    }
    return text;
}

const char *mo_chinese(const char *msg)
{
    static const struct { const char *key, *cn; } table[] = {
        {"Hold to talk", ""}, {"Hold to talk...", ""}, {"Waking up...", "正在启动"}, {"ASKING MUSE...", "正在发送留言"},
        {"Note sent, waiting for Muse", "留言已发送，等待回复"},
        {"Not sent, wait for Muse", "未发送，请等待 Muse 回复"},
        {"Not sent, wait for muse", "未发送，请等待 Muse 回复"},
        {"SIDE CHAT UNAVAILABLE", "旁聊暂不可用"}, {"Connecting", "连接中"},
        {"Recording...", "正在录音"}, {"Record a longer note", "录音时间太短"},
        {"Input lost, press again", "录音中断，请重试"}, {"Microphone error, try again", "麦克风异常，请重试"},
        {"Set up Muse first", "请先设置 Muse"}, {"Not now", "已取消"}, {"No Wi-Fi", "未连接 Wi-Fi"},
        {"Can't reach Muse", "无法连接 Muse"}, {"Didn't catch that", "没听清，请再说一次"},
        {"Missed that. Say it again.", "没听清，请再说一次"}, {"Open Muse app", "请打开手机 Muse"},
        {"Saved, will try again", "已暂存，稍后重试"}, {"Saved, sends when online", "已暂存，联网后发送"},
        {"COULDN'T SEND A SAVED NOTE", "暂存留言发送失败"}, {"Saved note: will try again", "留言已暂存，稍后重试"},
        {"Notes still waiting to send", "还有留言等待发送"}, {"MAY HAVE SENT - SEE MUSE APP", "发送状态未知，请在手机 Muse 查看"},
        {"CAN'T REACH MUSE", "无法连接 Muse"}, {"MUSE NOT SET UP", "请先设置 Muse"},
        {"NO REPLY FROM MUSE", "未收到 Muse 回复"}, {"DIDN'T CATCH THAT", "没听清，请再说一次"},
        {"MUSE STOPPED LISTENING", "Muse 已停止接收语音"}, {"MUSE COULDN'T LISTEN", "Muse 无法接收语音"},
        {"MUSE DIDN'T TAKE IT", "Muse 未接收留言"}, {"INTERRUPTED", "已中断"}, {"CANCELLED", "已取消"},
        {"SETTINGS CHANGED", "设置已更改"}, {"REPLY TOO LONG", "回复过长"},
        {"REPLY TOO LONG: SEE MUSE APP", "回复过长，请在手机 Muse 查看"}, {"REPLY BUFFER LIMIT - TRY AGAIN", "回复过长，请重试"},
        {"MUSE REPLY ACCESS DENIED (403)", "无权查看回复 (403)"}, {"MUSE REPLY AUTH REQUIRED (401)", "请重新登录 Muse (401)"},
        {"CAN'T SUBSCRIBE TO MUSE", "无法接收 Muse 回复"}, {"CAN'T KEEP UP", "设备繁忙"}, {"OUT OF MEMORY", "内存不足"},
        {"Speaker on", "扬声器已开启"}, {"Speaker off", "已静音"}, {"Hold to mute", ""}, {"Hold to unmute", ""},
        {"Hold to power off", "长按关机"}, {"Goodbye!", "再见"}, {"Couldn't power off", "关机失败"},
        {"Phone setup on", "手机配对已开启"}, {"Phone setup off", "手机配对已关闭"},
        {"Resetting...", "正在重置"}, {"RESETTING MUSE...", "正在重置 Muse"}, {"RESTARTING...", "正在重启"},
        {"Sending voice note", "正在发送留言"}, {"Recording for later", "暂存录音，联网后发送"},
        {"Audio didn't start", "音频启动失败，请重启主机"}, {"Couldn't record", "录音失败，请重试"},
        {"Couldn't save the note", "留言保存失败"}, {"Something went wrong", "出了点问题，请重试"},
        {"Connecting to Muse...", "正在连接 Muse"},
        {"In a call, press to hang up", ""}, {"One moment...", "稍等一下"},
        {"MUSE ENDED THE CALL", "Muse 已结束通话"},
        {"MUSE DIDN'T TAKE THE CALL", "通话未接通"},
        {"CALL FAILED", "通话失败"},
        {"MUSE DIDN'T ANSWER", "暂时无人接听"},
        {"CALL ENDED: ALL QUIET", "长时间没有说话，通话已结束"},
        {"CALL TIME LIMIT", "已到通话时间上限"},
        {"LOST CONNECTION TO MUSE", "连接中断，请检查 Wi-Fi"},
        {"CONNECTING TO MUSE...", "正在连接 Muse"},
        {"WAITING FOR MUSE...", "等待回复"}, {"Saved note sent", "已发送暂存的留言"},
        {"Sending saved note", "正在发送暂存的留言"}, {"Connecting...", "连接中"},
        {"Pair with Muse", "与 Muse 配对"}, {"Pairing code", "配对码"},
        {"Confirm", "确认配对"}, {"Tap Confirm to pair", "核对手机上的设备后点确认"},
        {"Enter it on your phone", "请在手机上输入配对码"}
    };
    if (!msg) return "";
    for (size_t i = 0; i < sizeof(table) / sizeof(table[0]); ++i)
        if (!strcmp(msg, table[i].key)) return table[i].cn;
    return msg;
}
