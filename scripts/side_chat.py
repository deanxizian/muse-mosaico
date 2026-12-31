"""Keep Mosaico calls, notes and reply subscriptions on one SDK side chat."""
# The SDK persists chat_sid and clears it on owner change. It creates the
# remote thread on the first actual note or call, never at app startup.
SELECT_CHAT = r'''    load_chat();
    bool restored = s.chat_sid[0] != '\0';
    if (!restored && !muse_chat_new_side_chat(NULL, 0)) {
        ESP_LOGE(TAG, "voice target: unavailable");
    } else {
        char stored[MUSE_CHAT_SESSION_MAX + 1] = {0};
        size_t cap = sizeof(stored);
        bool saved = nvs_get_str(s_nvs, "chat_sid", stored, &cap) == ESP_OK &&
                     stored[0] && !strcmp(stored, s.chat_sid);
        ESP_LOGI(TAG, "voice target: side %s %s", restored ? "restored" : "new",
                 saved ? "stored" : "temporary");
    }'''

# A new chat has no reply stream yet. Keep the socket open without
# subscribing to the main chat. Its first ack or live call enables the
# side subscription through the SDK's side_chat_made().
SESSION_EDITS = [
    ('follows the main chat (s_side_missing), so the connection stays up, then',
     'waits without a stream (s_side_missing), so the connection stays up, then'),
    ('/* Opens the subscription to \x60sid\x60\'s replies ("" the main chat; a side chat Muse hasn\'t made yet: the main chat). */',
     '/* Only subscribe to an existing device chat. */'),
    ('''    if (!strcmp(sid, s_side_missing)) {
        sid = "";   /* not made yet: the main chat until its first turn */
    }''', r'''    if (!sid || !sid[0]) return false;
    if (!strcmp(sid, s_side_missing)) {
        s_conn.sub_id = 0;
        s_sub_sid[0] = '\0';
        return true;
    }'''),
    (r'''    if (sid[0]) {
        snprintf(body, sizeof(body), "{\"session_id\":\"%s\"}", sid);
        ESP_LOGI(TAG, "following side chat %s", sid);
    } else {
        strlcpy(body, "{}", sizeof(body));
    }''', r'''    snprintf(body, sizeof(body), "{\"session_id\":\"%s\"}", sid);
    ESP_LOGI(TAG, "voice target: subscribe side");'''),
    ('''    const char *want = strcmp(sid, s_side_missing) ? sid : "";
    if (!strcmp(want, s_sub_sid)) {''', '''    if (!sid || !sid[0]) return false;
    const char *want = sid;
    if ((!s_conn.sub_id && !strcmp(want, s_side_missing)) ||
        (s_conn.sub_id && !strcmp(want, s_sub_sid))) {'''),
    ('    send_reset(s_conn.sub_id);', '    if (s_conn.sub_id) send_reset(s_conn.sub_id);'),
    ('''        /* A side chat Muse hasn't made yet (its first message makes it): follow
         * the main chat on this connection until a turn has gone to it. */
        ESP_LOGI(TAG, "side chat %s not made yet: following the main chat until its first turn", s_sub_sid);
        strlcpy(s_side_missing, s_sub_sid, sizeof(s_side_missing));
        close_stream(s);
        return open_subscription_to("");''', r'''        ESP_LOGI(TAG, "voice target: waiting for first side turn");
        strlcpy(s_side_missing, s_sub_sid, sizeof(s_side_missing));
        close_stream(s);
        s_conn.sub_id = 0;
        s_sub_sid[0] = '\0';
        return true;'''),
    ("subscription follows the main chat until then.", "subscription waits until then."),
    ('    size_t head_len = muse_note_head_session(', '''    if (!s_turn.sid[0]) return false;
    ESP_LOGI(TAG, "voice target: side note");
    size_t head_len = muse_note_head_session('''),
    ('''    if (s_turn.sid[0] && !cJSON_GetObjectItem(body, "session_id")) {
        cJSON_AddStringToObject(body, "session_id", s_turn.sid);   /* the turn's side chat (turn_chat) */
    }''', '''    // Typed turns and options must have the same explicit, nonempty destination.
    cJSON *target = cJSON_GetObjectItem(body, "session_id");
    if (!target && s_turn.sid[0]) target = cJSON_AddStringToObject(body, "session_id", s_turn.sid);
    if (!s_turn.sid[0] || !target || !cJSON_IsString(target) || !target->valuestring ||
        strcmp(target->valuestring, s_turn.sid)) {
        cJSON_Delete(body);
        option_unsent("SETTINGS CHANGED");
        turn_fail("SETTINGS CHANGED");
        return;
    }'''),
]

CALL_EDITS = [
    ('    muse_session_call_thread_id(thread_id, sizeof(thread_id));',
     '''    muse_session_call_thread_id(thread_id, sizeof(thread_id));
    if (!thread_id[0]) {
        emit(MUSE_VOICE_CALL_EV_ENDED, "SIDE CHAT UNAVAILABLE");
        return true;
    }
    ESP_LOGI(TAG, "voice target: side call");'''),
    ('        if (s_call.thread_id[0]) {', '''        if (s_call.thread_id[0]) {
            ESP_LOGI(TAG, "voice target: side confirmed");'''),
]
