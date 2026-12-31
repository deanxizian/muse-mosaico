"""Run the SDK's host fixtures with this build's actual session and call objects."""
import os
from pathlib import Path
import sys
import tempfile

root = Path(os.environ["MROOT"])
sdk = Path(os.environ["SDK"])
tests = sdk / "tests"
sys.path.insert(0, str(tests))
import test_muse_side_chat as side
import test_muse_voice_call as call

with tempfile.TemporaryDirectory() as staging:
    stage = Path(staging)
    api = stage / "components/muse"
    api.mkdir(parents=True)
    for name in ["muse_chat_session.cpp", "muse_voice_call.cpp"]:
        (api/name).symlink_to(root/"build"/"adapter"/name)
    for path in (sdk/"components/muse").iterdir():
        if path.is_file() and not (api/path.name).exists():
            (api/path.name).symlink_to(path)
    fixtures = stage/"tests"
    fixtures.mkdir()
    (fixtures/"host_compat.h").symlink_to(tests/"host_compat.h")

    # The upstream harness expects a temporary main subscription on 404.
    # Our firmware stays connected with NO subscription until side creation.
    body = (tests/"muse_side_chat_harness.cpp").read_text()
    body = body.replace('followed() == "{}"', 's_conn.sub_id == 0')
    body = body.replace('    default: CHECK(!"no such mode");', r'''
    case 7: {
        choose("");
        CHECK(!ensure_connected() && !subscription());
        CHECK(!open_note() && !chat_request());
        break;
    }
    case 8: {
        char chosen[MUSE_CHAT_SESSION_MAX + 1] = {};
        CHECK(muse_chat_new_side_chat(chosen, sizeof chosen));
        CHECK(is_uuid4(chosen) && ensure_connected() && followed() == side_body(chosen));
        text_begin("sample");
        CHECK(named_chat(chat_request()) == chosen);
        CHECK(ack() && followed()==side_body(chosen) && !sent_seen()); // typed turns do not emit voice events
        break;
    }
    case 9:
        choose("private");
        s_refuse_path = "/chat/subscribe";
        CHECK(!ensure_connected() && !subscription() && !chat_request());
        break;
    default: CHECK(!"no such mode");''')
    body = body.replace('    puts("ok");', r'''
    for (const auto &r : s_requests) {
        if (r.path=="/chat/stream" || r.path=="/chat/subscribe") CHECK(!named_chat(&r).empty());
    }
    puts("ok");''')
    (fixtures/"muse_side_chat_harness.cpp").write_text(body)
    side.ROOT, side.MUSE = stage, api
    session = side.SideChatSession
    try:
        session.setUpClass()
        check = session()
        for mode, name in [(0, "deleted chat"), (3, "subscription unavailable after ack"),
                           (4, "first note"), (6, "first call"), (7, "missing destination"),
                           (8, "new UUID and typed turn"), (9, "connection failure")]:
            check.run_mode(mode)
            print("No main requests:", name)
    finally:
        session.doClassCleanups()

    # Run the SDK's thread-identity and mic gating tests, then explicitly
    # request a call with no chosen thread. No media stream may be opened.
    fixture = (tests/"muse_voice_call_harness.cpp").read_text()
    anchor = '    unsetenv("HARNESS_THREAD_ID");'
    assert fixture.count(anchor) == 1
    fixture = fixture.replace(anchor, anchor + r'''
    s_ops.clear();
    muse_voice_call_start();
    poll();
    assert(!count("media"));
    expect_event(MUSE_VOICE_CALL_EV_ENDED, text);
    ''')
    (fixtures/"muse_voice_call_harness.cpp").write_text(fixture)
    call.TESTS, call.MUSE = fixtures, api
    voice = call.VoiceCallSession
    try:
        voice.setUpClass()
        voice().run_case("thread_identity")
        print("Call admission and microphone guards: matching, wrong, absent and empty destinations OK")
    finally:
        voice.doClassCleanups()
