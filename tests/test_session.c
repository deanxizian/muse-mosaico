#include "session.h"
#include <assert.h>
#include <stdio.h>
#include <string.h>

static void controls(void)
{
    char host[16];
    uint16_t port;
    uint8_t data[] = {192, 168, 100, 123, 0x18, 0x09};
    assert(mo_socks_endpoint(data,host,&port) && port==6153 && !strcmp(host,"192.168.100.123"));
    data[0]=127;
    assert(!mo_socks_endpoint(data,host,&port));
    data[0]=172; data[1]=31;
    assert(mo_socks_endpoint(data,host,&port));
    data[1]=32;
    assert(!mo_socks_endpoint(data,host,&port));
    data[0]=10; data[4]=data[5]=0;
    assert(!mo_socks_endpoint(data,host,&port));
    mo_session m={0};
    mo_state s={.link=NET_NEED_KEY};
    assert(mo_present(&s).action == SDK_KEY);
    assert(mo_touch(&m, &s, true) == NONE);
    s.link=NET_ONLINE;
    assert(mo_touch(&m, &s, false) == NONE);
    s.link=NET_PAIR;
    assert(mo_present(&s).action == SETUP);
    s.link=NET_PAIRING;
    assert(mo_present(&s).action == NONE);
    s.link=NET_REPAIR;
    assert(mo_present(&s).action == SETUP);
    s.link=NET_NO_WIFI;
    assert(mo_present(&s).action == NETWORK);
    s.wifi=true;
    s.link=NET_FAILED;
    assert(mo_present(&s).action == CONNECTION);

    s.link=NET_ONLINE;
    assert(mo_touch(&m, &s, true) == PRESS);
    assert(mo_touch(&m, &s, true) == NONE);
    s.phase=RECORDING;
    assert(mo_present(&s).voice && mo_present(&s).action == NONE && mo_present(&s).call == NONE);
    s.link=NET_NO_WIFI;
    s.guarded=true;
    assert(mo_touch(&m, &s, false) == RELEASE);
    assert(mo_touch(&m, &s, false) == NONE);
    s.phase=IDLE;
    s.link=NET_ONLINE;
    assert(mo_touch(&m, &s, true) == NONE);
    s.guarded=false;
    for (int i=DIALING; i<=HANGING_UP; i++) {
        s.phase=(mo_phase)i;
        assert(mo_present(&s).live);
        assert(mo_present(&s).action == NONE && mo_touch(&m, &s, true) == NONE);
        assert(mo_present(&s).call == (i==HANGING_UP ? NONE : HANGUP));
    }
    s.phase=FAILURE;
    assert(mo_present(&s).action==PRESS);
    assert(!strcmp(mo_chinese("CALL FAILED"), "通话失败"));
    assert(mo_present(&s).call == DIAL && !*mo_present(&s).hint);
    s.phase=WAITING;
    s.caption="Sending voice note";
    assert(!mo_present(&s).caption && !strcmp(mo_present(&s).button, "正在发送"));
    assert(mo_present(&s).call == NONE && mo_touch(&m, &s, true) == NONE);
    s.caption="Note sent, waiting for Muse";
    assert(!mo_present(&s).caption && !strcmp(mo_present(&s).button, "等待回复"));
    s.caption="Not sent, wait for Muse";
    assert(mo_present(&s).caption);
    s.phase=REPLY;
    s.caption="你好";
    assert(mo_present(&s).call==DIAL && mo_present(&s).action==PRESS);
    assert(!strcmp(mo_present(&s).button,"按住留言") && mo_present(&s).caption);
    assert(mo_touch(&m,&s,true)==PRESS && mo_touch(&m,&s,false)==RELEASE);
    s.caption="Call ended";
    assert(mo_present(&s).caption && !strcmp(mo_chinese(s.caption),s.caption));
    const char *receipts[]={"Hanging up...", "Ending call", "CALL ENDED", "Call ended", ""};
    for (size_t i=0; i<sizeof(receipts)/sizeof(receipts[0]); ++i) {
        s.caption=receipts[i];
        s.phase=HANGING_UP;
        assert(!mo_present(&s).caption && mo_present(&s).call==NONE);
        s.phase=IDLE;
        assert(!mo_present(&s).caption && mo_present(&s).call==DIAL);
    }
    const char *causes[]={"CALL FAILED", "MUSE DIDN'T ANSWER", "LOST CONNECTION TO MUSE",
                          "CALL ENDED: ALL QUIET", "CALL TIME LIMIT", "MUSE ENDED THE CALL"};
    for (size_t i=0; i<sizeof(causes)/sizeof(causes[0]); ++i) {
        s.caption=causes[i];
        assert(mo_present(&s).caption && strcmp(mo_chinese(s.caption),s.caption));
    }
    s.caption="接下来请说 Call ended";
    assert(mo_present(&s).caption);
    s.phase=IDLE;
    assert(mo_present(&s).call==DIAL && mo_present(&s).action==PRESS);
    s.caption=NULL;
    s.phase=CALL_WAIT;
    assert(mo_present(&s).call == HANGUP);
    s.phase=IDLE;
    s.link=NET_NO_WIFI;
    assert(mo_present(&s).call == NONE);
    assert(strcmp(mo_chinese("普通回复"),"普通回复")==0);
    assert(!strcmp(mo_chinese("Note sent, waiting for Muse"), "留言已发送，等待回复"));
    assert(!strcmp(mo_chinese("Not sent, wait for Muse"), "未发送，请等待 Muse 回复"));
    assert(!strcmp(mo_chinese("DIDN'T CATCH THAT"), "没听清，请再说一次"));
    assert(!strcmp(mo_chinese("Anna wrote: Note sent, waiting for Muse"), "Anna wrote: Note sent, waiting for Muse"));
    assert(!strcmp(mo_menu("Joining..."), "正在连接"));
    assert(!strcmp(mo_detail("VM connect failed (HTTP 502)"), "助手连接失败 (HTTP 502)"));
    assert(!strcmp(mo_detail("Can't reach test.invalid"), "无法连接 test.invalid"));
    puts("Input and fallback states OK");
}

static void settings(void)
{
    mo_state s={.volume=98,.brightness=13,.minimum=10,.speaker=true,.sleep_s=15};
    assert(mo_adjust(LOUDER,&s)==100);
    assert(mo_adjust(DIMMER,&s)==10);
    assert(mo_adjust(SPEAKER,&s)==0);
    s.brightness=97;
    s.volume=2;
    assert(mo_adjust(BRIGHTER,&s)==100);
    assert(mo_adjust(SOFTER,&s)==0);
    for (int i=0; i<6; ++i) s.sleep_s=mo_adjust(SCREEN_TIMEOUT,&s);
    assert(s.sleep_s==15);
    assert(mo_local_minute(0,480)==-1);
    assert(mo_local_minute(1704067200,480)==480);
    assert(mo_local_minute(1704067200,-300)==1140);
    assert(mo_local_minute(1704067200+16*3600+60,480)==1);
    assert(mo_server_minute(0, 0, 60000000, 480)==-1);
    assert(mo_server_minute(1704067200, 30000, 29999, 480)==-1);
    assert(mo_server_minute(1704067200, 30000, 60030000, 480)==481);
    assert(mo_server_minute(1704067200+16*3600-1, 1, 1000001, 480)==0);
    puts("Settings, timezone and midnight rollover OK");
}

static void reader(void)
{
    char text[32769] = "";
    size_t n=0;
    while (n < sizeof(text)-36) {
        const char *p = n%7 ? "说话" : "收到。\n Hello \xF0\x9F\x8C\x8A";
        memcpy(text+n, p, strlen(p));
        n+=strlen(p);
    }
    assert(n>32700 && mo_boundary("",0)==0);
    for (size_t i=0; i<n;) {
        size_t next=mo_boundary(text,i);
        assert(next>i && next<=n && next-i<=PAGE_BYTES);
        assert(((unsigned char)text[next] & 0xc0)!=0x80);
        assert(mo_previous(text,next)==i);
        i=next;
    }
    for (size_t prefix=1;prefix<=4;++prefix) {
        memset(text,'a',PAGE_BYTES-prefix);
        strcpy(text+PAGE_BYTES-prefix,"\xF0\x9F\x8C\x8A tail");
        assert(mo_boundary(text,0)==(prefix==4 ? PAGE_BYTES : PAGE_BYTES-prefix));
    }
    mo_state s={.link=NET_ONLINE,.reply="ok",.revision=1};
    mo_session m={.reading=true,.revision=1};
    mo_session_sync(&m,&s);
    assert(m.reading && mo_touch(&m,&s,true)==NONE);
    s.revision=2;
    mo_session_sync(&m,&s);
    assert(!m.reading && m.offset==0);
    m.reading=true;
    s.reply="";
    mo_session_sync(&m,&s);
    assert(!m.reading);
    m.reading=true;
    s.reply="ok";
    s.link=NET_REPAIR;
    mo_session_sync(&m,&s);
    assert(!m.reading);
    puts("32 KiB UTF-8 paging, replacement, withdrawal and account change OK");
}

int main(void)
{
    controls();
    settings();
    reader();
    return 0;
}
