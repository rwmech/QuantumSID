/*
 * text_test.cpp
 * Description: PC test of the JSON writer and the clean-up of text and web addresses in text.cpp
 * Status: complete
 * Required: test.h, run by run.py
 *
 * Copyright (C) 2026 Robert Mech
 * SPDX-License-Identifier: GPL-3.0-or-later
 */
#include "text.h"

#include <string>

#include "test.h"

namespace {

std::string quoted(const std::string &s)
{
    Json j;
    j.str(s);
    return j.take();
}

}  // namespace

// The state goes to the page as a text message of the live connection, and a browser ends that
// connection at the first byte that is not UTF-8. The name of a network can have any bytes
TEST(json_leaves_out_what_is_not_utf8)
{
    CHECK(quoted("caf\xe9 bar") == "\"caf bar\"");            // Latin-1
    CHECK(quoted("\xff\xfe") == "\"\"");
    CHECK(quoted("end \xe2\x82") == "\"end \"");              // cut in the middle of a character
    CHECK(quoted("\xed\xa0\x80|\xc0\xaf|\xf5\x80\x80\x80") == "\"||\"");  // surrogate, overlong, too high
    CHECK(quoted("\xe2\"x") == "\"\\\"x\"");               // the quote after half a character is still escaped
}

TEST(json_keeps_every_valid_character)
{
    const std::string good = "caf\xc3\xa9 \xe2\x82\xac \xf0\x9f\x8e\xb5";
    CHECK(quoted(good) == "\"" + good + "\"");
    CHECK(quoted("a\"b\\c\n\x01\x7f") == "\"a\\\"b\\\\c\\u000a\\u0001\\u007f\"");
}
