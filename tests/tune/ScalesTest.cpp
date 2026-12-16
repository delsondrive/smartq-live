#include <catch2/catch_test_macros.hpp>

#include "tune/Scales.h"

using namespace sqlive::tune;

TEST_CASE("scales give the notes of the key", "[tune]") {
    AutotuneSettings e{.key = 4, .scale = Scale::Minor};
    CHECK(scaleNotes(e) == 0x0AD5);                  // E F# G A B C D: bits 0,2,4,6,7,9,11
    CHECK(nearestNote(69.4, scaleNotes(e)) == 69);   // A
    CHECK(nearestNote(70.0, scaleNotes(e)) == 71);   // A# ties A/B: up to B
    CHECK(nearestNote(61.2, 0x0FFF) == 61);
}

TEST_CASE("major, chromatic and custom scales", "[tune]") {
    CHECK(scaleNotes({.key = 0, .scale = Scale::Major}) == 0x0AB5);   // C D E F G A B
    CHECK(scaleNotes({.key = 7, .scale = Scale::Major}) == 0x0AD5);   // G A B C D E F#, the same notes as E minor
    CHECK(scaleNotes({.key = 5, .scale = Scale::Chromatic}) == 0x0FFF);
    CHECK(scaleNotes({.scale = Scale::Custom, .notes = 0x0411}) == 0x0411);
    CHECK(nearestNote(64.4, 0) == 64.4);              // no notes allowed: left alone
    CHECK(nearestNote(60.0, 0x0411) == 60.0);          // C is in the custom set
    CHECK(nearestNote(63.0, 0x0411) == 64.0);          // E (bit 4) is nearer than C
    CHECK(nearestNote(-1.0, 0x0001) == 0.0);           // a low value still finds a C
}

TEST_CASE("voice ranges", "[tune]") {
    CHECK(rangeOf(Voice::Low).lowHz == 70.0);
    CHECK(rangeOf(Voice::Low).highHz == 400.0);
    CHECK(rangeOf(Voice::Mid).lowHz == 100.0);
    CHECK(rangeOf(Voice::Mid).highHz == 700.0);
    CHECK(rangeOf(Voice::High).lowHz == 150.0);
    CHECK(rangeOf(Voice::High).highHz == 1100.0);
}
