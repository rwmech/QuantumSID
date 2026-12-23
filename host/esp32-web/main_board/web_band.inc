/*
 * web_band.inc
 * Description: the part of main/web.cpp that only the main board has: what its page is told and asks
 * Status: complete for live playing, loops, a song as a MIDI file and the setups of the mapper
 * Required: included by main/web.cpp, stage.h, loop_task.h
 *
 * Copyright (C) 2026 Robert Mech
 * SPDX-License-Identifier: GPL-3.0-or-later
 */

std::string state_json()
{
    Json j;
    j.obj().str("type", "state");
    stage::state_json(j);
    j.obj("settings").num("light", settings::get(Set::Light)).num("skin", settings::get(Set::Skin)).end_obj();
    usb_json(j);
    wifi::to_json(j, "wifi", false);
    j.obj("system").str("version", esp_app_get_description()->version).str("build", QSID_BUILD_ID);
    j.num("uptime", esp_timer_get_time() / 1000000).end_obj();
    j.end_obj();
    return j.take();
}

esp_err_t get_midi(httpd_req_t *req)
{
    Json j;
    stage::knobs_json(j);
    return send_json(req, j.text());
}

esp_err_t get_fields(httpd_req_t *req)
{
    Json j;
    stage::targets_json(j);
    return send_json(req, j.text());
}

// A place, a track or a slot from the query. -1 for one that no list here has
int query_place(httpd_req_t *req, const char *key, uint32_t fallback)
{
    const uint32_t n = query_number(req, key, fallback);
    return n <= 255 ? static_cast<int>(n) : -1;
}

esp_err_t get_unit(httpd_req_t *req)
{
    Json j;
    return stage::unit_json(j, query_place(req, "place", 0))
               ? send_json(req, j.text())
               : refuse(req, "404 Not Found", "That instrument has not told its settings");
}

// What a unit says about its tunes. Asked for here, because the page can be on another network than
// the unit, and because then the unit needs to trust no other page than its own
esp_err_t fetch(httpd_req_t *req, const char *path)
{
    char query[64], id[16];
    const bool asked = httpd_req_get_url_query_str(req, query, sizeof query) == ESP_OK &&
                       httpd_query_key_value(query, "id", id, sizeof id) == ESP_OK;
    const uint32_t ip = asked ? stage::address_of(query_place(req, "place", 0), id) : 0;
    if (!ip) {
        return refuse(req, "404 Not Found", "That instrument is not on the network of this board");
    }
    return errand::start(req, ip, path) ? ESP_OK : refuse(req, "503 Service Unavailable", "The board is busy. Try again");
}

esp_err_t get_tunes(httpd_req_t *req) { return fetch(req, "/api/tunes"); }
esp_err_t get_lengths(httpd_req_t *req) { return fetch(req, "/api/lengths"); }

// A loop as it is, for the bytes see loops/loop_json.h
esp_err_t get_loop(httpd_req_t *req)
{
    const Buffer data = big_buffer(loop_json::kMostBytes);
    if (!data) {
        return refuse(req, "503 Service Unavailable", "The board is out of memory. Try again");
    }
    const size_t size = loops::pattern(query_place(req, "track", 255), query_place(req, "slot", 0), data.get(), loop_json::kMostBytes);
    if (!size) {
        return refuse(req, "404 Not Found", "There is no such loop");
    }
    httpd_resp_set_type(req, "application/octet-stream");
    httpd_resp_set_hdr(req, "Cache-Control", "no-store");
    httpd_resp_set_hdr(req, "X-Content-Type-Options", "nosniff");
    return httpd_resp_send(req, reinterpret_cast<const char *>(data.get()), static_cast<ssize_t>(size));
}

// The page gets the number the loop has now, so that it knows its own changes from those of others
esp_err_t loop_changed(httpd_req_t *req, const char *problem, uint32_t changed, const uint32_t *song = nullptr)
{
    if (problem) {
        return bad_request(req, problem);
    }
    Json j;
    j.obj().num("changed", changed);
    if (song) {
        j.num("song", *song);
    }
    j.end_obj();
    return send_json(req, j.text());
}

// The scenes and the order of the song, and which patterns have notes, see loops/README.md
esp_err_t get_scenes(httpd_req_t *req)
{
    Json j;
    return loops::song_json(j) ? send_json(req, j.text())
                               : refuse(req, "503 Service Unavailable", "The board is out of memory. Try again");
}

esp_err_t get_patterns(httpd_req_t *req)
{
    Json j;
    loops::patterns_json(j);
    return send_json(req, j.text());
}

// Notes to put in and to take out, as bytes
esp_err_t post_loop(httpd_req_t *req)
{
    if (req->content_len == 0 || req->content_len > loop_json::kMostEditBytes) {
        return bad_request(req, kNonsense);
    }
    const Buffer data = big_buffer(req->content_len);
    if (!data) {
        return refuse(req, "503 Service Unavailable", "The board is out of memory. Try again");
    }
    if (!read_body(req, data.get(), req->content_len)) {
        return ESP_FAIL;
    }
    uint32_t changed = 0;
    const char *const problem = loops::edit(data.get(), req->content_len, changed);
    return loop_changed(req, problem, changed);
}

esp_err_t post_loops(httpd_req_t *req)
{
    if (req->content_len == 0 || req->content_len > kMaxBody) {
        return bad_request(req, kNonsense);
    }
    const Buffer data = big_buffer(req->content_len);
    if (!data) {
        return refuse(req, "503 Service Unavailable", "The board is out of memory. Try again");
    }
    if (!read_body(req, data.get(), req->content_len)) {
        return ESP_FAIL;
    }
    const Parsed body = parse(data.get(), req->content_len);
    uint32_t changed = 0, song = 0;
    const char *const problem = body ? loops::change(body.get(), changed, song) : kNonsense;
    return loop_changed(req, problem, changed, &song);
}

// Refused before the body was read. It is not read at all: the connection closes, so that nobody
// can hold it with a slow body
esp_err_t refuse_unread(httpd_req_t *req, const char *status, const char *why)
{
    httpd_resp_set_hdr(req, "Connection", "close");
    const esp_err_t err = refuse(req, status, why);
    return req->content_len ? ESP_FAIL : err;
}

// A MIDI file that comes in. The answer says what is in it and where each part would go, see
// loops/song_json.h. The time it may take is that of every request, see Patience
// The song as it is written and the songs kept on the board, for the length of one request
struct FileHeld {
    FileHeld() { loops::hold_file(); }
    ~FileHeld() { loops::let_file(); }
};

esp_err_t post_song(httpd_req_t *req)
{
    if (req->content_len == 0 || req->content_len > band::kMostFile) {
        return refuse_unread(req, "413 Payload Too Large", "This is not a MIDI file, or it is larger than 512 KB");
    }
    if (!read_body(req, loops::song_file(), req->content_len)) {
        return ESP_FAIL;
    }
    Json j;
    const FileHeld held;
    const char *const problem = loops::open_song(req->content_len, j);
    return problem ? bad_request(req, problem) : send_json(req, j.text());
}

// Which part goes where. The answer says what had to be left out
esp_err_t post_song_load(httpd_req_t *req)
{
    if (req->content_len == 0 || req->content_len > kMaxBody) {
        return refuse_unread(req, "400 Bad Request", kNonsense);
    }
    const Buffer data = big_buffer(req->content_len);
    if (!data) {
        return refuse_unread(req, "503 Service Unavailable", "The board is out of memory. Try again");
    }
    if (!read_body(req, data.get(), req->content_len)) {
        return ESP_FAIL;
    }
    const Parsed body = parse(data.get(), req->content_len);
    Json j;
    const FileHeld held;
    const char *const problem = body ? loops::load_song(body.get(), j) : kNonsense;
    return problem ? bad_request(req, problem) : send_json(req, j.text());
}

// The song with all loops as a MIDI file. date: seconds since 1970, as the page knows it. It
// changes nothing on the board, so it needs no header. Sent in pieces with a time limit for the
// whole of it: each piece may wait for the socket as long as the server lets it, and a client
// that reads a little now and then would hold the only task of the server for minutes
constexpr size_t kSongPiece = 4096;
constexpr int64_t kSongSendUs = 20000000;

esp_err_t get_song(httpd_req_t *req)
{
    const FileHeld held;
    const size_t size = loops::write_song(query_number(req, "date", 0));
    if (!size) {
        return refuse(req, "507 Insufficient Storage", "A song without notes, or one larger than a MIDI file of 512 KB, can not be written");
    }
    httpd_resp_set_type(req, "audio/midi");
    httpd_resp_set_hdr(req, "Cache-Control", "no-store");
    httpd_resp_set_hdr(req, "X-Content-Type-Options", "nosniff");
    httpd_resp_set_hdr(req, "Content-Disposition", "attachment; filename=\"song.mid\"");
    const char *const data = reinterpret_cast<const char *>(loops::song_written());
    const int64_t until = esp_timer_get_time() + kSongSendUs;
    for (size_t at = 0; at < size; at += kSongPiece) {
        if (esp_timer_get_time() > until) {
            ESP_LOGW(TAG, "a song was read too slowly");
            return ESP_FAIL;  // the connection is closed
        }
        if (httpd_resp_send_chunk(req, data + at, static_cast<ssize_t>(std::min(kSongPiece, size - at))) != ESP_OK) {
            return ESP_FAIL;
        }
    }
    return httpd_resp_send_chunk(req, nullptr, 0);
}

// The songs kept on the board: {"songs": [{"name", "size", "date"}, ...], "free": bytes}
esp_err_t get_songs(httpd_req_t *req)
{
    Json j;
    {
        const FileHeld held;
        j.obj();
        loops::shelf_list(j);
        j.end_obj();
    }
    return send_json(req, j.text());
}

// Save, open, rename and so on, see Looping::shelf()
esp_err_t post_songs(httpd_req_t *req)
{
    if (req->content_len == 0 || req->content_len > kMaxBody) {
        return refuse_unread(req, "400 Bad Request", kNonsense);
    }
    const Buffer data = big_buffer(req->content_len);
    if (!data) {
        return refuse_unread(req, "503 Service Unavailable", "The board is out of memory. Try again");
    }
    if (!read_body(req, data.get(), req->content_len)) {
        return ESP_FAIL;
    }
    const Parsed body = parse(data.get(), req->content_len);
    Json j;
    j.obj();
    const FileHeld held;
    const char *const problem = body ? loops::shelf(body.get(), j) : kNonsense;
    j.end_obj();
    return problem ? bad_request(req, problem) : send_json(req, j.text());
}

// A song kept on the board as a MIDI file: ?name=, as in the list
esp_err_t get_songs_file(httpd_req_t *req)
{
    char query[160] = {}, value[160] = {};
    if (httpd_req_get_url_query_str(req, query, sizeof query) != ESP_OK ||
        httpd_query_key_value(query, "name", value, sizeof value) != ESP_OK) {
        return bad_request(req, kNonsense);
    }
    const std::string name = url_decode(value);
    cJSON *const body = cJSON_CreateObject();
    if (!body) {
        return refuse(req, "503 Service Unavailable", "The board is out of memory. Try again");
    }
    cJSON_AddStringToObject(body, "do", "read");
    cJSON_AddStringToObject(body, "name", name.c_str());
    const FileHeld held;
    Json j;
    const char *const problem = loops::shelf(body, j);
    cJSON_Delete(body);
    if (problem) {
        return refuse(req, "404 Not Found", problem);
    }
    const size_t size = loops::read_size();
    httpd_resp_set_type(req, "audio/midi");
    httpd_resp_set_hdr(req, "Cache-Control", "no-store");
    httpd_resp_set_hdr(req, "X-Content-Type-Options", "nosniff");
    httpd_resp_set_hdr(req, "Content-Disposition", "attachment; filename=\"song.mid\"");
    const char *const file = reinterpret_cast<const char *>(loops::song_file());
    const int64_t until = esp_timer_get_time() + kSongSendUs;
    for (size_t at = 0; at < size; at += kSongPiece) {
        if (esp_timer_get_time() > until) {
            return ESP_FAIL;
        }
        if (httpd_resp_send_chunk(req, file + at, static_cast<ssize_t>(std::min(kSongPiece, size - at))) != ESP_OK) {
            return ESP_FAIL;
        }
    }
    return httpd_resp_send_chunk(req, nullptr, 0);
}

// The setups of the mapper, see main_board/setups.h ------------------------------------------------

esp_err_t get_setups(httpd_req_t *req)
{
    Json j;
    j.obj();
    stage::setups_json(j);
    j.end_obj();
    return send_json(req, j.text());
}

// The name in the query, as setups.h takes it, or empty
std::string setup_name(httpd_req_t *req)
{
    char query[64], name[setups::kNameLen + 1];
    if (httpd_req_get_url_query_str(req, query, sizeof query) != ESP_OK ||
        httpd_query_key_value(query, "name", name, sizeof name) != ESP_OK || !setups::name_ok(name)) {
        return "";
    }
    return name;
}

// The text of a setup as a file. It changes nothing, so it needs no header
esp_err_t get_setup_text(httpd_req_t *req)
{
    const std::string name = setup_name(req);
    const Buffer data = big_buffer(notation::kMostBytes + 1);
    if (!data) {
        return refuse(req, "503 Service Unavailable", "The board is out of memory. Try again");
    }
    const size_t size = name.empty() ? 0 : stage::get_setup(name.c_str(), reinterpret_cast<char *>(data.get()), notation::kMostBytes + 1);
    if (!size) {
        return refuse(req, "404 Not Found", "There is no setup with that name");
    }
    char disposition[64];
    snprintf(disposition, sizeof disposition, "attachment; filename=\"%s.txt\"", name.c_str());  // only letters, digits, - and _
    httpd_resp_set_type(req, "text/plain; charset=utf-8");
    httpd_resp_set_hdr(req, "Cache-Control", "no-store");
    httpd_resp_set_hdr(req, "X-Content-Type-Options", "nosniff");
    httpd_resp_set_hdr(req, "Content-Disposition", disposition);
    return httpd_resp_send(req, reinterpret_cast<const char *>(data.get()), static_cast<ssize_t>(size));
}

// A whole text under the name in the query. Read all or nothing: the answer has its first mistakes
esp_err_t post_setup(httpd_req_t *req)
{
    const std::string name = setup_name(req);
    if (name.empty()) {
        return refuse_unread(req, "400 Bad Request", "A name has 1 to 24 letters A to Z, digits, - and _");
    }
    if (req->content_len > notation::kMostBytes) {
        return refuse_unread(req, "413 Payload Too Large", "A setup is 32 KB at most");
    }
    const Buffer data = big_buffer(req->content_len + 1);
    if (!data) {
        return refuse_unread(req, "503 Service Unavailable", "The board is out of memory. Try again");
    }
    if (req->content_len && !read_body(req, data.get(), req->content_len)) {
        return ESP_FAIL;
    }
    Json j;
    j.obj();
    const char *const problem = stage::put_setup(name.c_str(), reinterpret_cast<const char *>(data.get()), req->content_len, j);
    if (problem) {
        j.str("error", problem);
        httpd_resp_set_status(req, "400 Bad Request");
    }
    j.end_obj();
    return send_json(req, j.text());
}

const char *change_setups(const cJSON *body) { return stage::change_setups(body); }
const char *change_band(const cJSON *body) { return stage::change_band(body); }
const char *change_clock(const cJSON *body) { return stage::change_clock(body); }
const char *change_midi(const cJSON *body) { return stage::change_knobs(body, page_of(body)); }

// The two settings of this board: brightness of its light, and the band's skin. Each that is
// there must fit, and one at least must be. One that does not fit changes none of them
const char *change_settings(const cJSON *body)
{
    static constexpr Set kOurs[] = {Set::Light, Set::Skin};
    return settings::change(body, kOurs, 2);
}
