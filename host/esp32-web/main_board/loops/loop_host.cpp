/*
 * loop_host.cpp
 * Description: the looper of the main board as a program on a PC, for the mock of the page and
 *              to try it without boards. Not part of the firmware
 * Status: complete for loops and a song as a MIDI file
 * Required: loop_json.h, song_json.h, cJSON
 *
 * Reads a line, does it, answers with one line. Times are microseconds. Started and spoken to by
 * tools/mock_loops.py:
 *   T now                    plays up to now. Answers with "time track status a b" for each message
 *   R now at                 the clock starts with beat 0 at that time
 *   H now                    and stops
 *   M now tempo beats        tempo in 1/100 beats a minute, beats in a bar
 *   K now track s a b at     a key, pressed at that time
 *   C now json               what the page asks for. Answers with nothing, or what is wrong
 *   O now hex json           a MIDI file. json: the instruments, [[track, drums, "name"], ...].
 *                            Answers with what is in it, or ! and what is wrong
 *   L now ready json         which part goes where. ready: a bit for each track with an instrument.
 *                            Answers as C does, with what was left out
 *   W now date json          the song as a MIDI file in hex. json: the name of each track or null
 *   E now bytes              the same for events, in hex
 *   P now track slot         the pattern in hex
 *   G now                    the scenes and the order as JSON, as GET /api/song
 *   F now                    which patterns have notes as JSON, as GET /api/patterns
 *   V now                    a place of the band has another instrument than before
 *   S now                    the state as JSON, with the clock
 *   N now                    a new song: no loops and no past, as Looping::shelf() makes it
 *   A now                    after a restart: the loops are back with the instruments, the rest is new
 *   B now track              an instrument leaves and takes its loops along. In hex, with a space between
 *   I now track slot bytes   one of those comes back
 *   U now                    all that the file of the song holds, as a number that changes with it: the
 *                            notes, the past, tempo and beats, as Looping::song_state(). And 1 if there
 *                            is any note, scene or entry, and why nothing could be written
 *
 * Copyright (C) 2026 Robert Mech
 * SPDX-License-Identifier: GPL-3.0-or-later
 */
#include <stdio.h>
#include <string.h>

#include <algorithm>
#include <iostream>
#include <memory>
#include <sstream>
#include <vector>

#include "loop_json.h"
#include "song_json.h"

namespace {

struct Program : band::Looper::Host, band::Looper::Keeper {
    std::unique_ptr<band::LoopStore> store{new band::LoopStore};
    band::Looper looper{*store};
    std::unique_ptr<song_json::Room> room{new song_json::Room};
    song_json::Songs songs{*room};
    band::Beat beat = {};
    uint64_t now = 0;
    std::string out;
    uint32_t brought = 0, past_brought = 0;  // changes that an instrument made by coming or going

    Program()
    {
        beat.tempo = 12000;
        beat.beats_in_bar = 4;
        looper.set_keeper(this);
    }

    // As Looping does it, without the tempo and the name, which are no steps in here
    size_t keep(uint8_t *to, size_t size) override { return songs.keep(to, size); }
    void restore(const uint8_t *in, size_t size, band::Looper::What what, uint64_t at) override
    {
        if (what >= band::Looper::What::Cell) {
            songs.restore(in, size, looper, at);
        }
    }

    void send(int track, const uint8_t msg[3], uint64_t clock) override
    {
        char line[80];
        snprintf(line, sizeof line, "%llu %d %02x %d %d;", static_cast<unsigned long long>(clock), track, msg[0], msg[1], msg[2]);
        out += line;
    }
    void run_clock(uint64_t beat_0) override
    {
        beat.running = true;
        beat.number = 0;
        beat.clock = beat_0;
        looper.beat(beat, now, *this);
    }
    // As Looping::let_go(): the note that the page wanted to hear ends by itself
    uint64_t heard_until = 0;
    int heard_track = 0;
    uint8_t heard[3] = {};
    void let_go()
    {
        if (heard_until) {
            heard_until = 0;
            heard[0] = static_cast<uint8_t>(0x80 | (heard[0] & 15));
            heard[2] = 0;
            send(heard_track, heard, now);
        }
    }
    const char *hear(const cJSON *body)
    {
        uint8_t msg[3];
        const char *const wrong = loop_json::hear(looper, body, msg);
        if (!wrong) {
            let_go();
            heard_until = now + loop_json::kHeardUs;
            heard_track = cJSON_GetObjectItemCaseSensitive(body, "track")->valueint;
            memcpy(heard, msg, sizeof heard);
            send(heard_track, msg, now);
        }
        return wrong;
    }
    void halt()
    {
        beat.running = false;
        beat.number = 0;
        looper.beat(beat, now, *this);
    }
    // Goes on from where it is in the beat, as Clock::set_tempo() does
    void tempo(int to)
    {
        const uint64_t old = beat.tempo;
        if (beat.running && now > beat.clock) {
            const uint64_t beats = (now - beat.clock) * old / 6000000000ULL;
            beat.number += static_cast<uint32_t>(beats);
            beat.clock += beats * 6000000000ULL / old;
            beat.clock = now - (now - beat.clock) * old / static_cast<uint64_t>(to);
        }
        beat.tempo = static_cast<uint16_t>(to);
        looper.beat(beat, now, *this);
    }
};

int digit(char c) { return c >= '0' && c <= '9' ? c - '0' : c >= 'a' && c <= 'f' ? c - 'a' + 10 : 0; }

std::string hex_of(const uint8_t *data, size_t size)
{
    static const char kDigits[] = "0123456789abcdef";
    std::string out(size * 2, '0');
    for (size_t i = 0; i < size; i++) {
        out[2 * i] = kDigits[data[i] >> 4];
        out[2 * i + 1] = kDigits[data[i] & 15];
    }
    return out;
}

bool is(const cJSON *body, const char *what)
{
    const cJSON *const word = cJSON_GetObjectItemCaseSensitive(body, "do");
    return cJSON_IsString(word) && strcmp(word->valuestring, what) == 0;
}

}  // namespace

int main()
{
    Program p;
    std::string line;
    while (std::getline(std::cin, line)) {
        std::istringstream in(line);
        char what = 0;
        in >> what >> p.now;
        p.out.clear();
        const char *wrong = nullptr;
        uint32_t changed = 0;  // of the loop after a change, for the page
        if (p.heard_until && ((what == 'T' && p.now >= p.heard_until) || what == 'R')) {  // not with a question that has no messages in its answer
            p.let_go();
        }
        if (what == 'T') {
            p.looper.tick(p.now, p);
        } else if (what == 'R') {
            uint64_t at = 0;
            in >> at;
            p.run_clock(at);
        } else if (what == 'H') {
            p.halt();
        } else if (what == 'M') {
            int tempo = 0, beats = 0;
            in >> tempo >> beats;
            if (!p.beat.running) {
                p.beat.beats_in_bar = static_cast<uint8_t>(std::clamp(beats, 1, 9));
            }
            p.tempo(std::clamp(tempo, 3000, 30000));
        } else if (what == 'K') {
            int track = 0, status = 0, a = 0, b = 0;
            uint64_t at = 0;
            in >> track >> status >> a >> b >> at;
            const uint8_t msg[3] = {static_cast<uint8_t>(status), static_cast<uint8_t>(a), static_cast<uint8_t>(b)};
            p.looper.key(track, msg, at, p);
        } else if (what == 'C') {
            std::string json;
            std::getline(in, json);
            cJSON *const body = cJSON_Parse(json.c_str());
            const bool edits = song_edit::is_edit(body), song = is(body, "song"), hears = is(body, "hear");
            wrong = edits   ? p.songs.edit(body, p.looper, p.now)
                    : song  ? p.songs.change(body, p.looper, p.now)
                    : hears ? p.hear(body)
                            : loop_json::change(p.looper, p, body, p.now);
            const cJSON *const track = cJSON_GetObjectItemCaseSensitive(body, "track");
            if (edits) {
                changed = p.songs.changed();
            } else if (!wrong && !song && !hears && !is(body, "options") && cJSON_IsNumber(track) && band::Looper::valid(track->valueint)) {
                changed = loop_json::answer(p.looper, body, track->valueint);
            }
            cJSON_Delete(body);
        } else if (what == 'E') {
            std::string hex;
            in >> hex;
            std::vector<uint8_t> data(hex.size() / 2);
            for (size_t i = 0; i < data.size(); i++) {
                data[i] = static_cast<uint8_t>(digit(hex[2 * i]) << 4 | digit(hex[2 * i + 1]));
            }
            wrong = loop_json::edit(p.looper, data.data(), data.size());
            if (!wrong) {
                changed = p.looper.changed(data[0], data[1]);
            }
        } else if (what == 'O') {
            std::string hex, json;
            in >> hex;
            std::getline(in, json);
            const size_t size = std::min(hex.size() / 2, band::kMostFile);
            uint8_t *const file = p.songs.file();
            for (size_t i = 0; i < size; i++) {
                file[i] = static_cast<uint8_t>(digit(hex[2 * i]) << 4 | digit(hex[2 * i + 1]));
            }
            cJSON *const body = cJSON_Parse(json.c_str());
            band::MidiReader::Instrument list[band::kTracks];
            int count = 0;
            for (const cJSON *one = cJSON_IsArray(body) ? body->child : nullptr; one && count < band::kTracks; one = one->next) {
                const cJSON *const track = cJSON_GetArrayItem(one, 0), *const name = cJSON_GetArrayItem(one, 2);
                if (cJSON_IsNumber(track) && band::Looper::valid(track->valueint) && cJSON_IsString(name)) {
                    list[count++] = {static_cast<uint8_t>(track->valueint), cJSON_IsTrue(cJSON_GetArrayItem(one, 1)) != 0, name->valuestring};
                }
            }
            const char *const problem = p.songs.open(hex.size() / 2, list, count);  // too large is its to say
            Json j;
            if (!problem) {
                p.songs.offer(j);
            }
            cJSON_Delete(body);
            p.out = problem ? std::string("!") + problem : j.take();
        } else if (what == 'L') {
            int ready = 0;
            std::string json;
            in >> ready;
            std::getline(in, json);
            cJSON *const body = cJSON_Parse(json.c_str());
            uint8_t voices[band::kTracks];
            for (int i = 0; i < band::kTracks; i++) {
                voices[i] = p.looper.settings(i).voices;
            }
            const uint16_t there = static_cast<uint16_t>(ready);
            wrong = body ? p.songs.stage(body, voices, there) : "That request makes no sense";
            if (!wrong) {
                p.songs.swap_in(there, p.looper, p, p.now);
            }
            cJSON_Delete(body);
            Json j;
            if (!wrong) {
                p.songs.left(j);
            }
            std::cout << p.out << "\t" << (wrong ? wrong : "") << "\t" << (wrong ? "" : j.take()) << std::endl;
            continue;
        } else if (what == 'W') {
            long long date = 0;
            std::string json;
            in >> date;
            std::getline(in, json);
            cJSON *const body = cJSON_Parse(json.c_str());
            const char *names[band::kTracks] = {};
            for (int i = 0; i < band::kTracks; i++) {
                const cJSON *const name = cJSON_GetArrayItem(body, i);
                names[i] = cJSON_IsString(name) ? name->valuestring : nullptr;
            }
            p.songs.prepare(p.looper, date, names, p.beat.tempo, p.beat.beats_in_bar);
            for (int track = 0; track < band::kTracks; track++) {
                for (int slot = 0; slot < band::kSlots; slot++) {
                    p.songs.copy(p.looper, track, slot);
                }
            }
            const size_t size = p.songs.write();
            cJSON_Delete(body);
            p.out = hex_of(p.songs.written(), size);
        } else if (what == 'P') {
            int track = 0, slot = 0;
            in >> track >> slot;
            std::vector<uint8_t> data(loop_json::kMostBytes);
            data.resize(loop_json::pattern(p.looper, track, slot, data.data(), data.size()));
            for (const uint8_t b : data) {
                char two[3];
                snprintf(two, sizeof two, "%02x", b);
                p.out += two;
            }
        } else if (what == 'G') {
            Json j;
            song_edit::json(j, p.songs.song(), p.songs.changed());
            p.out = j.take();
        } else if (what == 'F') {
            Json j;
            j.obj().num("changed", p.looper.changes()).num("beats", p.beat.beats_in_bar).arr("tracks");
            for (int track = 0; track < band::kTracks; track++) {
                loop_json::Filled f;
                loop_json::filled(p.looper, track, f);
                loop_json::state(j, f);
            }
            j.end_arr().end_obj();
            p.out = j.take();
        } else if (what == 'V') {
            p.songs.touch();
        } else if (what == 'Z') {  // before all else, as Looping::count_from()
            uint32_t from = 0;
            in >> from;
            p.looper.count_from(from);
            p.songs.count_from(from);
        } else if (what == 'N') {
            p.looper.clear_all(p.now, p);
            p.songs.clear();
        } else if (what == 'A') {
            const std::unique_ptr<band::LoopStore> store(new band::LoopStore);
            const std::unique_ptr<band::Looper> kept(new band::Looper(*store));
            for (int track = 0; track < band::kTracks; track++) {
                for (int slot = 0; slot < band::kSlots; slot++) {
                    kept->put(track, slot, p.looper.pattern(track, slot));
                }
            }
            p.halt();
            p.looper.clear_all(p.now, p);
            p.songs.clear();
            for (int track = 0; track < band::kTracks; track++) {
                for (int slot = 0; slot < band::kSlots; slot++) {
                    p.looper.put(track, slot, kept->pattern(track, slot));
                }
            }
        } else if (what == 'B') {
            int track = 0;
            in >> track;
            std::string all;  // after what the looper sends to end its notes
            std::vector<uint8_t> data(loop_json::kMostBytes);
            for (int slot = 0; slot < band::kSlots && band::Looper::valid(track); slot++) {
                const size_t size = p.looper.pattern(track, slot).empty() ? 0 : loop_json::pattern(p.looper, track, slot, data.data(), data.size());
                all += (slot ? " " : "") + (size ? hex_of(data.data(), size) : std::string("-"));
            }
            const uint32_t was = p.looper.changes(), past = p.looper.song_steps();
            p.looper.empty(track, p.now, p);
            p.brought += p.looper.changes() - was;
            p.past_brought += p.looper.song_steps() - past;
            p.out += all;
        } else if (what == 'I') {
            int track = 0, slot = 0;
            std::string hex;
            in >> track >> slot >> hex;
            std::vector<uint8_t> data(hex.size() / 2);
            for (size_t i = 0; i < data.size(); i++) {
                data[i] = static_cast<uint8_t>(digit(hex[2 * i]) << 4 | digit(hex[2 * i + 1]));
            }
            if (data.size() >= loop_json::kHead && band::Looper::valid(track) && slot >= 0 && slot < band::kSlots) {
                const std::unique_ptr<band::Pattern> one(new band::Pattern);
                one->set_bars(data[6]);
                for (size_t at = loop_json::kHead; at + band::kEventSize <= data.size(); at += band::kEventSize) {
                    band::Event e;
                    if (band::get_event(&data[at], e)) {
                        one->insert(e);
                    }
                }
                const uint32_t was = p.looper.changes(), past = p.looper.song_steps();
                p.looper.put(track, slot, *one);
                p.brought += p.looper.changes() - was;
                p.past_brought += p.looper.song_steps() - past;
            }
        } else if (what == 'U') {
            bool content = p.songs.song().scenes || p.songs.song().entries;
            uint32_t sum = 2166136261u;
            const auto add = [&](uint32_t n) { sum = (sum ^ n) * 16777619u; };
            for (int track = 0; track < band::kTracks; track++) {
                const band::Looper::Settings s = p.looper.settings(track);
                add(s.voices);
                add(static_cast<uint32_t>(s.early));
                for (int slot = 0; slot < band::kSlots; slot++) {
                    content = content || !p.looper.pattern(track, slot).empty();
                }
            }
            add(p.looper.changes() - p.brought);
            add(p.looper.song_steps() - p.past_brought);
            add(p.beat.tempo);
            add(p.beat.beats_in_bar);
            p.out = std::to_string(sum) + (content ? " 1" : " 0");
        } else if (what == 'S') {
            loop_json::View v;
            loop_json::look(p.looper, p.now, v);
            p.songs.look(p.looper, p.now, v);
            Json j;
            j.obj().flag("running", p.beat.running).num("tempo", p.beat.tempo).num("beats", p.beat.beats_in_bar).num("beat", p.beat.number);
            j.num("since", p.beat.running ? static_cast<long long>(p.now - p.beat.clock) : 0);
            loop_json::state(j, "loops", v);
            j.end_obj();
            p.out = j.take();
        }
        // What was sent because of a request comes before its answer
        std::cout << (what == 'C' || what == 'E' ? p.out + "\t" + (wrong ? wrong : "") + "\t" + std::to_string(changed) + "\t" + std::to_string(p.songs.changed()) : p.out) << std::endl;
    }
    return 0;
}
