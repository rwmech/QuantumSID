/*
 * song_list_test.cpp
 * Description: PC tests of the songs kept on the main board, with files in memory
 * Status: complete
 * Required: tests/main.cpp, song_list.cpp, main/text.cpp, common/qsid_crc.cpp
 *
 * Copyright (C) 2026 Robert Mech
 * SPDX-License-Identifier: GPL-3.0-or-later
 */
#include <string.h>

#include <map>
#include <string>
#include <vector>

#include "qsid_crc.h"
#include "song_list.h"
#include "test.h"

#define SAYS_IN(text, part) CHECK((text) && strstr(text, part))

using song_list::List;
using song_list::Store;

namespace {

struct Memory : Store {
    std::map<std::string, std::vector<uint8_t>> files;
    size_t total = 1 << 20;
    bool broken = false;
    int saves = 0;
    Is read(const char *path, uint8_t *to, size_t room, size_t &size) override
    {
        const auto f = files.find(path);
        if (f == files.end()) {
            return Is::None;
        }
        size = std::min(room, f->second.size());
        memcpy(to, f->second.data(), size);
        return Is::There;
    }
    bool save(const char *path, const void *data, size_t size) override
    {
        if (broken) {
            return false;
        }
        saves++;
        const uint8_t *const p = static_cast<const uint8_t *>(data);
        files[path] = std::vector<uint8_t>(p, p + size);
        return true;
    }
    bool drop(const char *path) override { return files.erase(path) == 1; }
    size_t free_bytes() override
    {
        size_t used = 0;
        for (const auto &f : files) {
            used += f.second.size();
        }
        return used < total ? total - used : 0;
    }
};

const uint8_t kSong[] = {'M', 'T', 'h', 'd', 1, 2, 3};
constexpr size_t kRoom = sizeof kSong + song_list::kCopyHead;

std::string listed(List &l)
{
    Json j;
    j.obj();
    l.list(j);
    j.end_obj();
    return j.text();
}

}  // namespace

TEST(song_names)
{
    for (const char *bad : {"", " Jam", "Jam ", ".Jam", "Jam.", "Ja\nm", "Ja\x01m", "\xff\xfe",
                            "123456789012345678901234567890123456789012345678"}) {
        CHECK(List::bad_name(bad) != nullptr);
    }
    for (const char *good : {"Jam", "A", "Jam 2", "Caf\xc3\xa9 au lait", "j.a.m", "12345678901234567890123456789012345678901234567"}) {
        CHECK(List::bad_name(good) == nullptr);
    }
    CHECK(List::bad_name(nullptr) != nullptr);
}

TEST(songs_are_saved_found_and_listed)
{
    Memory m;
    List l(&m);
    CHECK(l.save("Jam", kSong, sizeof kSong, 1, true) != nullptr);  // not loaded yet
    CHECK(l.load());
    CHECK(!l.save("Jam", kSong, sizeof kSong, 100, true));
    CHECK(!l.save("ballad", kSong, 3, 200, true));
    CHECK_EQ(l.find("JAM"), l.find("jam"));
    CHECK(l.find("jam") >= 0);
    CHECK(l.find("jAZ") < 0);  // the same first letter is not enough
    CHECK(l.save("JAM", kSong, sizeof kSong, 1, true) != nullptr);  // taken, also in other letters
    CHECK(!l.save("JAM", kSong, 4, 300, false));                    // Save: in its place
    CHECK_EQ(strcmp(l.entry(l.find("jam")).name, "JAM"), 0);
    CHECK_EQ(l.entry(l.find("jam")).size, 4u);
    CHECK(listed(l).find(R"({"songs":[{"name":"ballad","size":3,"date":200},{"name":"JAM","size":4,"date":300}],"free":)") == 0);
    // Read again after a restart
    List again(&m);
    CHECK(again.load());
    CHECK(listed(again) == listed(l));
    uint8_t back[16];
    size_t size = 0;
    CHECK(!again.read("Ballad", back, sizeof back, size));
    CHECK_EQ(size, 3u);
    CHECK(again.read("nothing", back, sizeof back, size) != nullptr);
}

TEST(songs_are_renamed_copied_and_deleted)
{
    Memory m;
    List l(&m);
    CHECK(l.load());
    CHECK(!l.save("Jam", kSong, sizeof kSong, 1, true));
    CHECK(!l.save("Ballad", kSong, sizeof kSong, 1, true));
    CHECK(l.rename("Jam", "ballad") != nullptr);  // that is another song
    CHECK(l.rename("Jam", " x") != nullptr);
    CHECK(!l.rename("Jam", "JAM"));  // the same one in other letters
    CHECK(!l.rename("jam", "Blues"));
    CHECK(l.find("Jam") < 0 && l.find("blues") >= 0);
    char made[song_list::kName];
    static uint8_t work[1024];
    CHECK(!l.duplicate("Blues", made, work, sizeof work));
    CHECK_EQ(strcmp(made, "Blues 2"), 0);
    CHECK(!l.duplicate("blues", made, work, sizeof work));
    CHECK_EQ(strcmp(made, "Blues 3"), 0);
    CHECK(l.entry(l.find("Blues 2")).place != l.entry(l.find("Blues")).place);
    const std::string long_name(46, 'x');
    CHECK(l.save((long_name + "\xc3\xa9").c_str(), kSong, sizeof kSong, 1, true) != nullptr);  // 48 bytes: too long
    CHECK(!l.save((std::string(44, 'y') + "\xc3\xa9").c_str(), kSong, sizeof kSong, 1, true));
    CHECK(!l.duplicate((std::string(44, 'y') + "\xc3\xa9").c_str(), made, work, sizeof work));
    CHECK(std::string(made) == std::string(44, 'y') + " 2");  // cut before the character
    const size_t files = m.files.size();
    CHECK(!l.remove("BLUES"));
    CHECK_EQ(m.files.size(), files - 1);
    CHECK(l.remove("Blues") != nullptr);
    List again(&m);
    CHECK(again.load());
    CHECK(again.find("Blues") < 0 && again.find("Blues 2") >= 0 && again.find("Ballad") >= 0);
}

TEST(the_board_keeps_64_songs_and_room_for_two_copies)
{
    Memory m;
    List l(&m);
    CHECK(l.load());
    for (int i = 0; i < 64; i++) {
        CHECK(!l.save(("Song " + std::to_string(i)).c_str(), kSong, sizeof kSong, 1, true));
    }
    SAYS_IN(l.save("One more", kSong, sizeof kSong, 1, true), "64 songs");
    CHECK(!l.save("Song 7", kSong, sizeof kSong, 2, false));  // in its place
    CHECK(!l.remove("Song 3"));
    CHECK(!l.save("One more", kSong, sizeof kSong, 1, true));
    Memory small;
    small.total = 35000;
    List s(&small);
    CHECK(s.load());
    static uint8_t big[9000];
    CHECK(!s.save("Big", big, sizeof big, 1, true));
    SAYS_IN(s.save("Bigger", big, sizeof big, 1, true), "full");  // 2 copies would not fit after it
    CHECK(!s.save("Big", big, 5000, 1, false));  // smaller in its own place
    small.broken = true;
    CHECK(s.save("Other", kSong, sizeof kSong, 1, true) != nullptr);
    small.broken = false;
    CHECK(s.find("Other") < 0);
}

TEST(a_broken_list_of_songs)
{
    Memory m;
    List l(&m);
    CHECK(l.load());
    CHECK(!l.save("Jam", kSong, sizeof kSong, 1, true));
    CHECK(!l.save("Blues", kSong, sizeof kSong, 1, true));
    const std::vector<uint8_t> good = m.files[List::kList];
    for (size_t cut = 0; cut < good.size(); cut++) {  // cut short
        m.files[List::kList] = std::vector<uint8_t>(good.begin(), good.begin() + static_cast<long>(cut));
        List b(&m);
        CHECK(b.load() && b.lost() && b.find("Blues") < 0);
    }
    for (size_t i = 0; i < good.size(); i++) {  // any byte changed
        m.files[List::kList] = good;
        m.files[List::kList][i] ^= 0x41;
        List b(&m);
        CHECK(b.load() && b.lost() && b.find("Jam") < 0);
    }
    m.files[List::kList] = good;
    List b(&m);
    CHECK(b.load() && !b.lost() && b.find("Blues") >= 0);
    m.files[List::kList][0] = 'X';
    List c(&m);  // a new list over a lost one
    CHECK(c.load() && c.lost());
    CHECK(!c.save("New", kSong, sizeof kSong, 1, true));
    List d(&m);
    CHECK(d.load() && !d.lost() && d.find("New") >= 0);
    m.broken = true;  // a store that is not ready
    struct NotYet : Memory {
        Is read(const char *, uint8_t *, size_t, size_t &) override { return Is::Broken; }
    } not_yet;
    List e(&not_yet);
    CHECK(!e.load() && !e.loaded());
    SAYS_IN(e.save("Jam", kSong, sizeof kSong, 1, true), "still being read");
    CHECK(listed(e).find("error") == std::string::npos);
    // One that never can be read is given up after a while, and the page hears why
    int tries = 1;
    do {
        tries++;
    } while (!e.load() && tries < 100);
    CHECK_EQ(tries, List::kTries);
    CHECK(e.loaded() && e.unread() && e.find("Jam") < 0);
    CHECK(listed(e).find("could not be read") != std::string::npos);
    CHECK(!e.save("Jam", kSong, sizeof kSong, 1, true));
    CHECK(listed(e).find("Jam") != std::string::npos);
}

// An entry that is left out leaves nothing behind: a good one at place 0 after it stays, and its
// file is not written over by the next save
TEST(a_bad_entry_does_not_hide_a_good_one)
{
    Memory m;
    std::vector<uint8_t> raw = {'Q', 'S', 'L', '1', 2};
    const auto entry = [&](uint8_t place, const char *name) {
        raw.push_back(place);
        const uint8_t numbers[8] = {sizeof kSong, 0, 0, 0, 1, 0, 0, 0};  // size and date
        raw.insert(raw.end(), numbers, numbers + 8);
        raw.push_back(static_cast<uint8_t>(strlen(name)));
        raw.insert(raw.end(), name, name + strlen(name));
    };
    entry(3, " Bad");  // no name begins with a space
    entry(0, "Jam");
    const uint32_t crc = qsid::crc32(raw.data(), raw.size());
    for (int i = 0; i < 4; i++) {
        raw.push_back(static_cast<uint8_t>(crc >> (8 * i)));
    }
    m.files[List::kList] = raw;
    const std::vector<uint8_t> jam(kSong, kSong + sizeof kSong);
    m.files["/fs/s/0.mid"] = jam;
    List l(&m);
    CHECK(l.load() && !l.lost() && l.find("Jam") >= 0 && l.find(" Bad") < 0);
    const uint8_t other[] = {'M', 'T', 'h', 'd', 9, 9};
    CHECK(!l.save("Other", other, sizeof other, 1, true));
    CHECK(m.files["/fs/s/0.mid"] == jam);
    List after(&m);
    CHECK(after.load() && after.find("Jam") >= 0 && after.find("Other") >= 0);
}

TEST(a_recovery_copy)
{
    Memory m;
    List l(&m);
    CHECK(l.load());
    CHECK(!l.copy(0).id && !l.copy(1).id);
    uint8_t data[kRoom];
    const auto song = [&](uint8_t last) {
        memcpy(data, kSong, sizeof kSong);
        data[sizeof kSong - 1] = last;
        return data;
    };
    CHECK(l.keep_copy(0, "Jam", song(3), sizeof kSong));
    CHECK(memcmp(data, kSong, sizeof kSong) == 0);  // as it was
    CHECK(l.copy(0).id && strcmp(l.copy(0).name, "Jam") == 0 && !l.copy(1).id);
    CHECK(l.keep_copy(1, "", song(4), sizeof kSong));  // one without a name, beside it
    CHECK(l.copy(1).id > l.copy(0).id);
    CHECK_EQ(m.files.size(), 2u);  // a copy is one file, so its name can not be that of another
    List after(&m);  // a restart
    CHECK(after.load());
    CHECK(after.copy(0).id == l.copy(0).id && after.copy(1).id == l.copy(1).id);
    CHECK(strcmp(after.copy(0).name, "Jam") == 0 && !*after.copy(1).name);
    uint8_t back[kRoom];
    size_t size = 0;
    CHECK(after.read_copy(0, back, sizeof back, size) && size == sizeof kSong && back[6] == 3);
    CHECK(after.read_copy(1, back, sizeof back, size) && size == sizeof kSong && back[6] == 4);
    // Written again it is the newest one
    const uint32_t other = after.copy(1).id;
    CHECK(after.keep_copy(0, "Jam", song(5), sizeof kSong) && after.copy(0).id > other);
    CHECK(after.keep_copy(1, "", song(4), sizeof kSong) && after.copy(1).id > after.copy(0).id);
    CHECK(after.keep_copy(0, "Tail", song(6), sizeof kSong) && after.copy(0).id > after.copy(1).id);
    m.broken = true;
    CHECK(!after.keep_copy(0, "Jam", song(7), sizeof kSong) && strcmp(after.copy(0).name, "Tail") == 0);
    CHECK(after.read_copy(0, back, sizeof back, size) && back[6] == 6);
    m.broken = false;
    after.drop_copy(0);
    CHECK(!after.copy(0).id && after.copy(1).id && m.files.count(List::kCopy) == 0 && m.files.size() == 1);
    // Room: what is left is known without asking for it, also once something has gone
    CHECK(after.room_for_copy(1000) && !after.room_for_copy(m.total));
    m.total = 200;
    CHECK(!after.keep_copy(0, "Jam", song(3), sizeof kSong));
    CHECK(!after.room_for_copy(1));
    m.total = 1 << 20;
    after.drop_copy(1);
    CHECK(after.room_for_copy(1000));
}

// Whatever is in the file of a copy: nothing that is not there is read, and a cut one is none
TEST(the_song_that_is_open_is_known_after_a_restart)
{
    Memory m;
    List l(&m);
    uint8_t data[kRoom];
    memcpy(data, kSong, sizeof kSong);
    CHECK(l.load() && l.was_open() == -1);
    CHECK(!l.save("Jam", data, sizeof kSong, 1000, true) && !l.save("Tail", data, sizeof kSong, 1000, true));
    l.set_open("jam");
    CHECK_EQ(m.files.count(List::kOpen), 1u);
    const auto kept = m.files[List::kOpen];
    const auto found = [&] {
        List after(&m);
        CHECK(after.load());
        return after.was_open() < 0 ? std::string() : std::string(after.entry(after.was_open()).name);
    };
    CHECK(found() == "Jam");
    // Written only if it is another one
    const int saves = m.saves;
    l.set_open("Jam");
    CHECK_EQ(m.saves, saves);
    l.set_open("Tail");
    CHECK(m.saves == saves + 1 && found() == "Tail");
    // Another song was saved under the name since
    CHECK(!l.save("Tail", data, sizeof kSong, 2000, false));
    CHECK(found().empty());
    l.set_open("Tail");
    CHECK(found() == "Tail");
    CHECK(!l.remove("Tail"));
    CHECK(found().empty());
    l.set_open("");
    CHECK(found().empty());
    l.set_open("Nobody");
    CHECK(found().empty());
    // Anything can be in the file
    m.files[List::kOpen] = kept;
    CHECK(found() == "Jam");
    for (size_t i = 0; i < kept.size(); i++) {
        m.files[List::kOpen] = kept;
        m.files[List::kOpen][i] ^= 0x41;
        CHECK(found().empty());
        m.files[List::kOpen] = kept;
        m.files[List::kOpen].resize(i);
        CHECK(found().empty());
    }
    m.files[List::kOpen].assign(300, 0xff);
    CHECK(found().empty());
    // It could not be written, and is tried again the next time
    m.files.erase(List::kOpen);
    List again(&m);
    CHECK(again.load());
    m.broken = true;
    again.set_open("Jam");
    m.broken = false;
    CHECK(found().empty());
    again.set_open("Jam");
    CHECK(found() == "Jam");
}

TEST(how_the_open_song_sounded_is_kept_with_it)
{
    Memory m;
    List l(&m);
    uint8_t data[kRoom];
    memcpy(data, kSong, sizeof kSong);
    CHECK(l.load() && l.open_sound(0) == List::kUnknown);
    CHECK(!l.save("Jam", data, sizeof kSong, 1000, true) && !l.save("Tail", data, sizeof kSong, 1000, true));
    uint32_t sound[band::kTracks];
    for (int i = 0; i < band::kTracks; i++) {
        sound[i] = i ? 0x20000 + static_cast<uint32_t>(i) : List::kUnknown;
    }
    const auto kept = [&](const uint32_t *wanted) {
        List after(&m);
        bool same = after.load();
        for (int i = 0; i < band::kTracks; i++) {
            same = same && after.open_sound(i) == (wanted ? wanted[i] : List::kUnknown);
        }
        return same;
    };
    l.set_open("Jam", sound);
    CHECK(kept(sound));
    const int saves = m.saves;
    l.set_open("Jam", sound);
    CHECK_EQ(m.saves, saves);
    sound[band::kTracks - 1]++;
    l.set_open("Jam", sound);
    CHECK(m.saves == saves + 1 && kept(sound));
    l.set_open("Tail");  // another name, and nothing else
    CHECK(kept(sound));
    l.set_open("");
    CHECK(kept(nullptr));
    l.set_open("Jam");  // none is left over from before
    CHECK(kept(nullptr));
    // As the firmware before wrote it
    std::vector<uint8_t> &file = m.files[List::kOpen];
    file.resize(12 + song_list::kName);
    memcpy(file.data(), "QSO1", 4);
    const uint32_t sum = qsid::crc32(file.data(), file.size());
    for (int i = 0; i < 4; i++) {
        file.push_back(static_cast<uint8_t>(sum >> (8 * i)));
    }
    List after(&m);
    CHECK(after.load() && after.was_open() == -1);
    CHECK(kept(nullptr));
}

TEST(any_file_as_a_recovery_copy)
{
    Memory m;
    List l(&m);
    uint8_t data[kRoom], back[kRoom];
    size_t size = 0;
    memcpy(data, kSong, sizeof kSong);
    CHECK(l.load() && l.keep_copy(1, "Jam", data, sizeof kSong));
    const std::vector<uint8_t> good = m.files[List::kCopy2];
    for (size_t n = 0; n < good.size(); n++) {
        m.files[List::kCopy2].assign(good.begin(), good.begin() + static_cast<long>(n));
        List cut(&m);
        CHECK(cut.load() && !cut.read_copy(1, back, sizeof back, size));
    }
    for (size_t at = 0; at < song_list::kCopyHead; at++) {
        std::vector<uint8_t> bad = good;
        bad[at] ^= 0x40;
        m.files[List::kCopy2] = bad;
        List one(&m);
        CHECK(one.load() && !one.copy(1).id);
    }
    std::vector<uint8_t> named = good;  // nonsense comes back without a name
    named[13] = ' ';
    const uint32_t crc = qsid::crc32(named.data(), song_list::kCopyHead - 4);
    for (int i = 0; i < 4; i++) {
        named[song_list::kCopyHead - 4 + static_cast<size_t>(i)] = static_cast<uint8_t>(crc >> (8 * i));
    }
    m.files[List::kCopy2] = named;
    List nameless(&m);
    CHECK(nameless.load() && nameless.copy(1).id && !*nameless.copy(1).name);
}

// One that a board made before there were two places, with its name in a file of its own
TEST(a_recovery_copy_from_before_there_were_two)
{
    Memory m;
    m.files[List::kCopy].assign(kSong, kSong + sizeof kSong);
    m.files[List::kCopyName] = {'J', 'a', 'm'};
    List l(&m);
    CHECK(l.load() && l.copy(0).id && strcmp(l.copy(0).name, "Jam") == 0 && !l.copy(1).id);
    uint8_t back[kRoom];
    size_t size = 0;
    CHECK(l.read_copy(0, back, sizeof back, size) && size == sizeof kSong && memcmp(back, kSong, size) == 0);
    memcpy(back, kSong, sizeof kSong);
    CHECK(l.keep_copy(1, "", back, sizeof kSong) && l.copy(1).id > l.copy(0).id);
    CHECK(l.keep_copy(0, "Tail", back, sizeof kSong) && !m.files.count(List::kCopyName));
    List after(&m);
    CHECK(after.load() && strcmp(after.copy(0).name, "Tail") == 0);
    m.files[List::kCopy].assign(kSong, kSong + sizeof kSong);
    m.files[List::kCopyName] = {'J', 'a', 'm'};
    List third(&m);
    CHECK(third.load());
    third.drop_copy(0);
    CHECK(!m.files.count(List::kCopy) && !m.files.count(List::kCopyName));
}
