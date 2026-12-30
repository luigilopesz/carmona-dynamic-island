// The logic's behaviour, as tests. One line per failure, exit code 1 on any failure.
#include "asks.h"   // withRequests: the header alone
#include "logic.h"
#include "shape.h"
#include <algorithm>
#include <atomic>
#include <chrono>
#include <cmath>
#include <cstdio>
#include <functional>
#include <string>
#include <thread>
#undef near   // shape.h brings windows.h, which still defines these two
#undef NEAR

namespace {

int failures = 0;
const char* test = "";

void check(bool ok, const char* what, int line) {
    if (ok) return;
    ++failures;
    std::printf("FAIL %s (line %d): %s\n", test, line, what);
}
void near(double got, double want, double tolerance, const char* what, int line) {
    if (std::abs(got - want) <= tolerance) return;
    ++failures;
    std::printf("FAIL %s (line %d): %s is %g, wanted %g\n", test, line, what, got, want);
}
#define CHECK(c) check((c), #c, __LINE__)
#define NEAR(got, want, tolerance) near((got), (want), (tolerance), #got, __LINE__)

// A logic and its clock, stepped like a 60 Hz screen.
struct Sim {
    Logic logic;
    double t = 0;
    Frame f = logic.step(0);

    const Frame& to(double when) {
        while (t + 1.0 / 60 < when) logic.step(t += 1.0 / 60);
        return f = logic.step(t = when);
    }
    const Frame& wait(double seconds) { return to(t + seconds); }
    // the pointer arrives (from nowhere) or moves to x, y
    void point(float x, float y) { logic.pointer(x, y, t); f = logic.step(t); }
    void gone() { logic.pointerGone(t); f = logic.step(t); }
    void play(bool hasLyrics = true) { logic.music(Music::Playing, hasLyrics, t); f = logic.step(t); }
    void pause() { logic.music(Music::Paused, true, t); f = logic.step(t); }
    void tell(const std::vector<Session>& s) { logic.sessions(s, t); f = logic.step(t); }
    void press(float x, float y) { logic.press(x, y, t); f = logic.step(t); }
    void keys(bool ctrl, bool alt = false) { logic.keys(ctrl, alt, t); f = logic.step(t); }
    void wheel(int delta = 120) { logic.wheel(delta, t); f = logic.step(t); }
    void swipe(int delta) { logic.wheel(delta, t, true); f = logic.step(t); }   // a step of a touchpad's
    void heldWheel(int delta = 120) { logic.wheel(delta, t, false, true); f = logic.step(t); }   // Ctrl, Alt or a button
    void release(float x, float y) { logic.release(x, y, t); f = logic.step(t); }
    void cancel() { logic.cancel(t); f = logic.step(t); }   // the press will have no release
    // move there, then a quick press and release; returns what the click asked for
    std::vector<Action> click(float x, float y) {
        point(x, y);
        wait(.05);
        logic.actions();
        press(x, y);
        release(x, y);
        return logic.actions();
    }
    // on Claude's pill: a click opens the card, and its arrow goes to the session
    std::vector<Action> arrow() {
        click(0, 29);
        wait(1);
        return click(158, 52.8f);
    }
    // rest on the pill's cover until the large look is up and still
    void openOn(float x = -70, float y = 29) {
        point(x, y);
        wait(2);
    }
};

Session session(const char* id, ClaudeState state, double since) {
    Session s;
    s.id = id;
    s.state = state;
    s.since = since;
    return s;
}
const auto Working = ClaudeState::Working;
const auto Needs = ClaudeState::Needs;
const auto Done = ClaudeState::Done;

// ---------------------------------------------------------------- looks

void nothing_on_is_the_pill() {
    Sim s;
    s.to(2);
    CHECK(s.f.look == Look::Slim);
    CHECK(s.f.front == Front::None);
    NEAR(s.f.w, 193, .01);
    NEAR(s.f.h, 36.7, .01);
    NEAR(s.f.top, 11.3, .01);
    NEAR(s.f.left, -96.5, .01);
    NEAR(s.f.rTop, 18.35, .01);
    NEAR(s.f.rBottom, 18.35, .01);
}

void pointer_in_the_top_zone_shows_the_empty_pill() {
    Sim s;
    s.logic.fullScreen(true, 0);  // the line
    s.point(81, 5);
    s.wait(1);
    CHECK(s.f.look == Look::Strip);  // beside the zone
    s.point(70, 11);
    s.wait(1);
    CHECK(s.f.look == Look::Strip);  // below it
    s.point(70, 8);
    s.wait(2);
    CHECK(s.f.look == Look::Slim);
    CHECK(s.f.front == Front::None);
    NEAR(s.f.w, 193, .01);
    NEAR(s.f.h, 36.7, .01);
    NEAR(s.f.top, 11.3, .01);
    CHECK(s.f.slimNone.opacity > .99f);
}

void playing_is_the_slim_pill() {
    Sim s;
    s.play();
    s.to(2);
    CHECK(s.f.look == Look::Slim);
    CHECK(s.f.front == Front::Music);
    CHECK(s.f.music == Music::Playing);
    NEAR(s.f.w, 193, .01);
    NEAR(s.f.h, 36.7, .01);
    NEAR(s.f.top, 11.3, .01);
    NEAR(s.f.left, -96.5, .01);
    NEAR(s.f.rTop, 18.35, .01);
    NEAR(s.f.rBottom, 18.35, .01);
    CHECK(s.f.slimMusic.opacity > .99f && s.f.shared.opacity > .99f);
    CHECK(!s.f.lyrics && s.f.hasLyrics);
}

void lyric_pill_is_as_wide_as_the_longest_line() {
    struct { float line, width; } cases[] = {{100, 272.8f}, {300, 420}, {5, 193}};
    for (auto c : cases) {
        Sim s;
        Metrics m;
        m.widestLine = c.line;
        s.logic.metrics(m);
        s.logic.mode(true);
        s.play();
        s.to(3);
        NEAR(s.f.w, c.width, .02);
        CHECK(s.f.lyrics);
        NEAR(s.f.lm, 1, .001);
        NEAR(s.f.ly, 1, .001);
    }
    Sim s;  // a song without lyrics stays narrow
    Metrics m;
    m.widestLine = 300;
    s.logic.metrics(m);
    s.logic.mode(true);
    s.play(false);
    s.to(3);
    NEAR(s.f.w, 193, .02);
    CHECK(!s.f.lyrics && !s.f.hasLyrics);
}

void a_new_width_is_animated_even_after_a_long_rest() {
    Sim s;
    s.logic.mode(true);
    s.play();
    s.to(3);
    s.logic.step(60);  // the loop slept
    Metrics m;
    m.widestLine = 200;
    s.logic.metrics(m);
    CHECK(s.logic.nextWake(60) == 0);
    s.t = 60;
    s.f = s.logic.step(63);
    s.t = 63;
    NEAR(s.f.w, 193, .02);  // the change starts when the logic first hears of it, not 60 s ago
    s.wait(2);
    NEAR(s.f.w, 372.8, .05);
}

void paused_music_lingers_30_seconds() {
    Sim s;
    s.play();
    s.to(5);
    s.pause();
    s.to(34.9);
    CHECK(s.f.look == Look::Slim && s.f.front == Front::Music);
    s.to(35.1);
    CHECK(s.f.look == Look::Slim && s.f.front == Front::None);
}

void lingering_music_gives_way_to_claude() {
    Sim s;
    s.play();
    s.tell({session("a", Working, 0)});
    s.to(5);
    s.pause();
    s.to(34.9);
    CHECK(s.f.look == Look::Slim && s.f.front == Front::Music);
    NEAR(s.f.split, 1, .01);
    s.to(37);
    CHECK(s.f.look == Look::Slim && s.f.front == Front::Claude);
    NEAR(s.f.w, 230, .05);
    NEAR(s.f.split, 1, .001);  // the song stays beside it
}

void hover_brings_the_paused_song_back() {
    Sim s;
    s.logic.fullScreen(true, 0);  // the line
    s.play();
    s.pause();
    s.to(40);
    CHECK(s.f.look == Look::Strip);
    s.point(-20, 5);
    s.wait(.2);
    CHECK(s.f.look == Look::Slim && s.f.front == Front::Music);
    s.gone();
    s.wait(2);
    CHECK(s.f.look == Look::Strip);
}

void hover_with_a_session_keeps_claude_in_front_and_shows_the_song_in_the_circle() {
    Sim s;
    s.play();
    s.tell({session("a", Working, 0)});
    s.pause();
    s.to(40);
    s.point(-100, 29);  // on Claude's slim pill
    s.wait(.2);
    CHECK(s.f.front == Front::Claude);
    s.wait(.04);
    CHECK(s.f.look == Look::Slim);
    s.gone();
    s.point(110, 29);
    s.gone();
    s.wait(.2);
    NEAR(s.f.circleCover, 1, .001);
    CHECK(s.f.split > .3f);
}

void large_sizes() {
    Sim s;
    s.play();
    s.to(2);
    s.point(-70, 29);
    s.wait(2);
    CHECK(s.f.look == Look::Large && s.f.front == Front::Music);
    NEAR(s.f.w, 408, .05);
    NEAR(s.f.h, 200.5, .05);
    NEAR(s.f.left, -204, .05);
    NEAR(s.f.rTop, 44, .01);
    NEAR(s.f.p, 1, .001);
    CHECK(s.f.largeMusic.opacity > .99f && s.f.largeMusic.blur < .01f);

    Sim l;
    l.logic.mode(true);
    l.play();
    l.to(2);
    l.point(-70, 29);
    l.wait(2);
    NEAR(l.f.h, 250.5, .05);

    Sim c;
    Metrics m;
    m.claudeLarge = 222;
    c.logic.metrics(m);
    c.tell({session("a", Working, 0)});
    c.to(2);
    c.point(-100, 29);
    c.wait(2);
    CHECK(c.f.look == Look::Large && c.f.front == Front::Claude);
    NEAR(c.f.w, 408, .05);
    NEAR(c.f.h, 222, .05);
    NEAR(c.f.p, 0, .001);
    CHECK(c.f.largeClaude.opacity > .99f);
}

void full_screen_is_the_strip_until_hovered() {
    Sim s;
    s.logic.fullScreen(true, 0);
    s.play();
    s.tell({session("a", Needs, 0), session("b", Done, 0)});
    for (double t = .5; t < 25; t += .5) {
        s.to(t);
        CHECK(s.f.look == Look::Strip);
    }
    s.point(-50, 5);
    s.wait(.1);
    CHECK(s.f.look == Look::Slim);
    s.wait(.5);
    CHECK(s.f.look == Look::Large);
    s.gone();
    s.wait(1);
    CHECK(s.f.look == Look::Strip);
}

// ---------------------------------------------------------------- Claude

std::string order(const Logic& logic) {
    std::string out;
    for (const auto& s : logic.shown()) out += s.id;
    return out;
}

void needs_first_oldest_then_done_and_working_newest_first_at_most_five() {
    Sim s;
    s.tell({session("a", Working, 1), session("b", Done, 2), session("c", Needs, 4), session("d", Working, 9),
            session("e", Needs, 3), session("f", Done, 8)});
    s.to(5);
    CHECK(order(s.logic) == "ecdfb");
}

// A sim with music playing and one working session, settled at t = 5.
Sim busy(bool music = true) {
    Sim s;
    if (music) s.play();
    s.tell({session("a", Working, 0)});
    s.to(5);
    return s;
}

// a spark starts at `when`, and none in the 4 s before it
void sparksAt(Sim& s, double when, int line) {
    s.to(when - .001);
    check(s.f.spark >= .9f, "no spark just before", line);
    s.to(when + .001);
    near(s.f.spark, .001, .001, "the spark that starts here", line);
}
#define SPARKS_AT(s, when) sparksAt((s), (when), __LINE__)

void needs_takes_the_pill_after_the_spark_for_8_seconds() {
    Sim s = busy();
    CHECK(s.f.front == Front::Music && s.f.spark >= .9f);
    s.tell({session("a", Needs, 5)});
    NEAR(s.f.spark, 0, .001);
    s.to(5.89);
    CHECK(s.f.front == Front::Music);
    CHECK(s.logic.shown()[0].state == Working);  // the light runs first, then the pill opens with the message
    NEAR(s.f.spark, .89, .001);
    s.to(5.91);
    CHECK(s.f.front == Front::Claude);
    CHECK(s.logic.shown()[0].state == Needs);
    CHECK(s.f.spark >= .9f);
    s.to(13.89);
    CHECK(s.f.front == Front::Claude);
    s.to(13.91);
    CHECK(s.f.front == Front::Music);
    s.to(20);
    NEAR(s.f.split, 1, .001);
    NEAR(s.f.circleCover, 0, .001);
}

void needs_without_music_simply_stays() {
    Sim s;
    s.tell({session("a", Needs, 0)});
    s.to(.5);
    CHECK(s.f.look == Look::Slim && s.logic.shown().empty());  // only the spark, on the pill
    NEAR(s.f.spark, .5, .001);
    s.to(1);
    CHECK(s.f.look == Look::Slim && s.f.front == Front::Claude);
    s.to(100);
    CHECK(s.f.look == Look::Slim && s.f.front == Front::Claude);
}

void done_takes_the_pill_for_8_seconds_and_leaves_the_circle() {
    Sim s = busy();
    s.tell({session("a", Done, 5)});
    s.to(5.91);
    CHECK(s.f.front == Front::Claude);
    s.to(13.89);
    CHECK(s.f.front == Front::Claude);
    s.to(13.91);
    CHECK(s.f.front == Front::Music);
    s.to(1000);
    CHECK(s.f.front == Front::Music);
    NEAR(s.f.split, 1, .001);
    CHECK(s.logic.shown().size() == 1);
}

// whichever window is in front: the logic is not even told
void a_finish_sparks_and_takes_the_pill_whatever_window_is_in_front() {
    Sim s = busy();
    s.tell({session("a", Done, 5)});
    NEAR(s.f.spark, 0, .001);
    s.to(5.91);
    CHECK(s.f.front == Front::Claude);
}

void an_answer_ends_the_alert_at_once() {
    Sim s = busy();
    s.tell({session("a", Needs, 5)});
    s.to(8);
    CHECK(s.f.front == Front::Claude);
    s.tell({session("a", Working, 8)});
    CHECK(s.f.front == Front::Music);
    CHECK(s.logic.shown()[0].state == Working);

    Sim early = busy();
    early.tell({session("a", Needs, 5)});
    early.to(5.4);
    early.tell({session("a", Working, 5.4)});
    for (double t = 5.5; t < 16; t += .1) {
        early.to(t);
        CHECK(early.f.front == Front::Music);
    }
}

void two_needs_a_second_apart_are_one_takeover() {
    Sim s = busy();
    s.tell({session("a", Needs, 5), session("b", Working, 0)});
    s.to(6);
    s.tell({session("a", Needs, 5), session("b", Needs, 6)});
    NEAR(s.f.spark, 0, .001);
    for (double t = 6.05; t < 14.89; t += .05) {
        s.to(t);
        CHECK(s.f.front == Front::Claude);
    }
    s.to(14.91);
    CHECK(s.f.front == Front::Music);
}

void the_same_state_told_again_is_not_a_new_alert() {
    Sim s = busy();
    s.tell({session("a", Needs, 5)});
    s.to(14);
    s.tell({session("a", Needs, 5)});
    CHECK(s.f.spark >= .9f);
    SPARKS_AT(s, 15);  // the rhythm has not moved
    s.to(17);
    CHECK(s.f.front == Front::Music);
}

void full_screen_sparks_once_for_done_and_every_5_seconds_for_needs() {
    Sim s = busy();
    s.logic.fullScreen(true, s.t);
    s.tell({session("a", Done, 5)});
    NEAR(s.f.spark, 0, .001);
    for (double t = 6; t < 40; t += .25) {
        s.to(t);
        CHECK(s.f.spark >= .9f && s.f.look == Look::Strip);
    }
    s.tell({session("a", Needs, s.t)});
    const double asked = s.t;
    for (int i = 0; i < 4; ++i) {
        s.to(asked + 5 * i + .001);
        NEAR(s.f.spark, .001, .001);
        s.to(asked + 5 * i + 4.99);
        CHECK(s.f.spark >= .9f && s.f.look == Look::Strip);
    }
    s.tell({session("a", Working, s.t)});
    s.to(asked + 20.1);
    CHECK(s.f.spark >= .9f);
}

// never two within less than 5 s but for a new alert: going full screen and back is none
void full_screen_and_back_leave_the_rhythm_alone() {
    Sim s = busy();
    s.tell({session("a", Needs, 5)});
    s.to(12);
    s.logic.fullScreen(true, 12);
    s.f = s.logic.step(12);
    CHECK(s.f.spark >= .9f);
    SPARKS_AT(s, 15);
    s.to(17);
    s.logic.fullScreen(false, 17);
    s.f = s.logic.step(17);
    CHECK(s.f.spark >= .9f);
    SPARKS_AT(s, 20);
}

// ---------------------------------------------------------------- the spark that comes back

void needs_sparks_every_5_seconds_until_answered() {
    Sim s = busy();
    s.tell({session("a", Needs, 5)});
    NEAR(s.f.spark, 0, .001);
    for (int i = 1; i <= 6; ++i) SPARKS_AT(s, 5 + 5 * i);
    s.to(37);
    s.tell({session("a", Working, 37)});
    for (double t = 37.1; t < 60; t += .1) {
        s.to(t);
        CHECK(s.f.spark >= .9f);
    }
}

void the_pause_ends_with_a_spark_and_then_every_5_seconds() {
    Sim s = busy();
    s.tell({session("a", Needs, 5)});
    s.to(6);
    s.logic.pauseIsland(true, 6);
    for (double t = 6.1; t < 18; t += .1) {
        s.to(t);
        CHECK(s.f.spark >= .9f);
    }
    s.logic.pauseIsland(false, s.t);
    const double woke = s.t;
    s.f = s.logic.step(woke);
    NEAR(s.f.spark, 0, .001);
    SPARKS_AT(s, woke + 5);
    SPARKS_AT(s, woke + 10);
}

void after_a_sleep_or_a_late_loop_one_spark_and_no_catching_up() {
    Sim s;
    s.tell({session("a", Needs, 0)});
    s.to(2);
    const double woke = 8 * 3600 + 2.3;  // the PC slept
    s.f = s.logic.step(s.t = woke);
    NEAR(s.f.spark, 0, .001);
    SPARKS_AT(s, woke + 5);
    SPARKS_AT(s, woke + 10);
    const double late = woke + 22;  // two sparks overdue
    s.f = s.logic.step(s.t = late);
    NEAR(s.f.spark, 0, .001);
    SPARKS_AT(s, late + 5);
    s.f = s.logic.step(s.t = late + 10.05);  // a few frames late is not late: the rhythm stands
    NEAR(s.f.spark, .05, .001);
    SPARKS_AT(s, late + 15);
}

// ---------------------------------------------------------------- hover

bool one(const std::vector<Action>& a, Action::Kind kind, const char* id = "") {
    return a.size() == 1 && a[0].kind == kind && a[0].session == id;
}
float circleX(const Frame& f) { return f.left + f.w - 18.35f + 44.2f * f.split; }

Sim playing() {
    Sim s;
    s.play();
    s.to(2);
    return s;
}
// lyrics mode with a pill wider than the card
Sim wideLyrics(bool withSession) {
    Sim s;
    Metrics m;
    m.widestLine = 300;
    s.logic.metrics(m);
    s.logic.mode(true);
    s.play();
    if (withSession) s.tell({session("a", Working, 0)});
    s.to(2);
    return s;
}

void rest_250_ms_opens_and_300_ms_away_closes() {
    Sim s = playing();
    s.point(-70, 29);
    s.to(2.249);
    CHECK(s.f.look == Look::Slim);
    s.to(2.251);
    CHECK(s.f.look == Look::Large);
    s.to(4);
    s.point(0, 300);
    s.to(4.299);
    CHECK(s.f.look == Look::Large);
    s.to(4.301);
    CHECK(s.f.look == Look::Slim);
}

void resting_on_a_button_or_beside_the_pill_never_opens() {
    Sim s = playing();
    s.point(0, 29);  // pause
    s.wait(2);
    CHECK(s.f.look == Look::Slim);
    s.point(-110, 29);  // beside the pill
    s.wait(2);
    CHECK(s.f.look == Look::Slim);
    s.point(-70, 29);
    s.wait(.2);
    s.point(0, 29);  // onto the button before the rest is over
    s.wait(2);
    CHECK(s.f.look == Look::Slim);
}

void on_the_island_means_where_it_will_be() {
    Sim s = playing();
    s.point(-70, 29);
    s.wait(.26);
    CHECK(s.f.look == Look::Large && s.f.h < 60);
    s.point(180, 190);  // inside the card that is not drawn yet
    s.wait(2);
    CHECK(s.f.look == Look::Large);
}

void the_lyric_pill_it_opened_from_still_counts() {
    Sim s = wideLyrics(false);
    s.point(-208, 29);  // on the pill, beyond the 408 card
    s.wait(5);
    CHECK(s.f.look == Look::Large);
    s.point(-208, 100);  // below the pill's place and beside the card
    s.wait(1);
    CHECK(s.f.look == Look::Slim);
}

void a_shape_passing_under_a_still_pointer_never_opens_it() {
    Sim s;
    s.point(-70, 29);  // nothing there yet
    s.play();
    s.wait(5);
    CHECK(s.f.look == Look::Slim);
    s.logic.pointerGone(s.t);  // the window under it changed
    s.point(-70, 29);          // and reports the same place again
    s.wait(5);
    CHECK(s.f.look == Look::Slim);
    s.point(-68, 29);  // it moves
    s.wait(.3);
    CHECK(s.f.look == Look::Large);
}

// The pointer can get somewhere while nothing is read. The program then says where it lies before a shape changes under
// it, and Windows' report of that same place, which follows the change, is not a move.
void a_pill_that_comes_up_or_widens_under_a_pointer_nothing_had_read_does_not_open() {
    Sim s;  // the program starts with the pointer resting where the pill will be
    s.logic.pointerSeen(-70, 29);
    s.play();
    s.point(-70, 29);
    s.wait(5);
    CHECK(s.f.look == Look::Slim);
    s.point(-68, 29);  // it moves
    s.wait(.3);
    CHECK(s.f.look == Look::Large);

    Sim w = playing();
    w.point(0, 300);  // the last place the logic heard of
    w.wait(2);
    w.logic.pointerSeen(-150, 29);  // beside the pill, got there unread
    Metrics m;
    m.widestLine = 300;
    w.logic.metrics(m);
    w.logic.mode(true);
    w.play();  // the next song: the pill widens over it
    w.wait(.1);
    w.point(-150, 29);
    w.wait(5);
    CHECK(w.f.look == Look::Slim && w.f.w > 400);
    w.point(-148, 29);
    w.wait(.3);
    CHECK(w.f.look == Look::Large);
}

// While the island is in use the program reads the pointer, and a change of shape must not swallow a move.
void a_move_off_a_shrinking_card_counts_even_when_the_window_saw_it_first() {
    Sim s = wideLyrics(false);
    s.openOn(-100, 29);
    s.click(163.4f, 91.3f);            // back to wave: the card shrinks and stays
    s.logic.pointerSeen(160.8f, 240);  // off the card while it shrinks: the window says so before the next read
    s.point(160.8f, 240);
    s.wait(1);
    CHECK(s.f.look == Look::Slim);
}

void moving_onto_a_closing_island_reopens_it_at_once() {
    Sim s = playing();
    s.openOn();
    s.point(0, 300);
    s.wait(.36);
    CHECK(s.f.look == Look::Slim && s.f.h > 60);
    const Frame before = s.f;
    s.point(-70, 29);
    CHECK(s.f.look == Look::Large);  // no second rest
    NEAR(s.f.h, before.h, .01);      // from the size it has
    s.logic.step(s.t += .004);
    s.f = s.logic.step(s.t);
    CHECK(s.f.h < before.h);         // and from the speed it has: still shrinking for a moment
}

void moving_back_onto_what_still_shows_reopens_a_closing_island() {
    Sim s = playing();
    s.openOn();
    s.point(0, 300);
    s.wait(.36);
    CHECK(s.f.look == Look::Slim && s.f.h > 100);
    const Frame before = s.f;
    s.point(0, s.f.top + s.f.h + 5);  // under it
    CHECK(s.f.look == Look::Slim);
    s.point(0, s.f.top + s.f.h - 5);  // onto it, far below the slim pill's place
    CHECK(s.f.look == Look::Large);
    NEAR(s.f.h, before.h, .01);       // from the size it has
    s.wait(5);
    CHECK(s.f.look == Look::Large);

    Sim p;  // a paused song only shows for a pointer, so leaving takes it away altogether
    p.logic.fullScreen(true, 0);  // the line
    p.play();
    p.pause();
    p.to(40);
    p.point(-70, 5);
    p.wait(2);
    p.point(0, 300);
    p.wait(.36);
    CHECK(p.f.look == Look::Strip && p.f.h > 60);
    p.point(0, p.f.top + p.f.h - 5);
    CHECK(p.f.look == Look::Large && p.f.front == Front::Music);

    Sim g;  // the last session ends while its card closes: nothing is left to come back to
    g.tell({session("a", Working, 0)});
    g.to(2);
    g.openOn(-100, 29);
    g.point(0, 300);
    g.wait(.36);
    g.tell({});
    CHECK(g.f.h > 60);
    g.point(0, g.f.top + g.f.h - 5);
    CHECK(g.f.look == Look::Slim);

    Sim l = wideLyrics(false);  // the closing card grows as wide as the lyric pill, over a pointer beside it
    l.openOn(-100, 29);
    l.point(-206, 60);
    l.wait(.45);
    CHECK(l.f.look == Look::Slim && l.f.left < -207 && l.f.top + l.f.h > 65);
    l.point(-206.5f, 60);  // moved, but not from outside: it was on the shape already
    CHECK(l.f.look == Look::Slim);
}

// move in a straight line at `speed`, reported 120 times a second; how often the large look came up on the way
int travel(Sim& s, float x, float y, float toX, float toY, double speed) {
    const int n = static_cast<int>(std::ceil(std::hypot(toX - x, toY - y) / speed * 120));
    int opens = 0;
    Look was = s.f.look;
    const auto count = [&] {  // after every step: it could close and come up again within one report
        opens += was != Look::Large && s.f.look == Look::Large;
        was = s.f.look;
    };
    for (int i = 1; i <= n; ++i) {
        s.wait(1.0 / 120);
        count();
        s.point(x + (toX - x) * i / n, y + (toY - y) * i / n);
        count();
    }
    return opens;
}

void leaving_through_any_edge_never_reopens_and_coming_back_does() {
    struct Way { float x, y, toX, toY; };  // from inside the card to outside it: left, right, bottom, top
    const Way ways[] = {{-150, 120, -284, 120}, {150, 120, 284, 120}, {0, 190, 0, 340}, {-70, 40, -70, 0}};
    for (const Sim& start : {playing(), wideLyrics(true)})
        for (const Way& w : ways)
            for (double speed : {100, 400, 2000})
                for (double wait : {0.0, .35, .5, 1.0}) {
                    Sim s = start;
                    s.openOn();
                    s.point(w.x, w.y);
                    CHECK(s.f.look == Look::Large);
                    int opens = travel(s, w.x, w.y, w.toX, w.toY, speed);
                    for (const double end = s.t + wait; s.t < end - 1e-9;) {
                        const Look was = s.f.look;
                        s.wait(1.0 / 120);
                        opens += was != Look::Large && s.f.look == Look::Large;
                    }
                    CHECK(opens == 0);
                    CHECK(wait < .35 || s.f.look == Look::Slim);
                    CHECK(travel(s, w.toX, w.toY, -70, 29, speed) <= 1);
                    s.wait(.3);
                    CHECK(s.f.look == Look::Large);
                }
}

// ---------------------------------------------------------------- clicks

void a_click_that_shrinks_the_open_island_keeps_it_open_until_the_pointer_moves_away() {
    Sim s = wideLyrics(false);
    s.openOn(-100, 29);
    NEAR(s.f.h, 250.5, .05);
    CHECK(one(s.click(163.4f, 91.3f), Action::ModeChanged));
    s.wait(5);
    CHECK(s.f.look == Look::Large && !s.f.lyrics);  // the switch back to wave leaves it open
    NEAR(s.f.h, 200.5, .05);
    s.point(164.2f, 91.3f);  // a tremble of one pixel is not moving away
    s.wait(5);
    CHECK(s.f.look == Look::Large);
    s.point(200, 260);
    s.wait(.29);
    CHECK(s.f.look == Look::Large);
    s.wait(.02);
    CHECK(s.f.look == Look::Slim);
}

void a_press_and_release_on_one_control_is_one_action() {
    Sim s = playing();
    CHECK(one(s.click(0, 29), Action::Toggle));
    CHECK(one(s.click(40, 29), Action::Next));
    s.press(0, 29);
    s.release(40, 29);
    CHECK(s.logic.actions().empty());
    s.press(40, 29);
    CHECK(s.f.pressed == Control::Next);
    s.release(40, 29);
    CHECK(s.f.pressed == Control::None);
    CHECK(s.logic.actions().size() == 1);
    CHECK(s.logic.actions().empty());

    s.openOn();
    CHECK(one(s.click(-80, 168.7f), Action::Prev));
    CHECK(one(s.click(0, 168.7f), Action::Toggle));
    CHECK(one(s.click(80, 168.7f), Action::Next));
    CHECK(one(s.click(163.4f, 91.3f), Action::ModeChanged));
}

void a_press_on_a_button_never_opens_large() {
    Sim s = playing();
    s.point(-70, 29);
    s.wait(.1);
    s.press(0, 29);
    s.wait(3);
    CHECK(s.f.look == Look::Slim);
}

void after_a_slim_click_the_pointer_must_move_before_resting_counts() {
    Sim s = playing();
    s.click(-70, 29);  // on the body, nothing to do
    s.wait(5);
    CHECK(s.f.look == Look::Slim);
    s.point(-68, 29);  // under 4 DIP
    s.wait(5);
    CHECK(s.f.look == Look::Slim);
    s.point(-60, 29);
    s.wait(.3);
    CHECK(s.f.look == Look::Large);
}

void the_mode_button_is_dead_without_lyrics() {
    Sim s;
    s.play(false);
    s.to(2);
    CHECK(s.click(-40, 29).empty());
    s.openOn();
    CHECK(s.click(163.4f, 91.3f).empty());
}

void claude_pill_open_button_and_rows_open_a_session() {
    Sim s;
    s.tell({session("work", Working, 1), session("ask", Needs, 2), session("done", Done, 3)});
    s.to(3);
    CHECK(s.click(0, 29).empty());  // a click on the pill asks for no session: it opens the card
    s.wait(1);
    CHECK(s.f.look == Look::Large);
    // two rows at the bottom of the 200 DIP card: done, then work
    CHECK(one(s.click(0, 11.3f + 200 - 14 - 45), Action::OpenSession, "done"));
    s.wait(1);
    CHECK(order(s.logic) == "askwork");  // opening a done one takes its mark away
    CHECK(one(s.click(0, 11.3f + 200 - 14 - 15), Action::OpenSession, "work"));
    s.wait(.5);  // not the second half of a double click
    CHECK(one(s.click(158, 52.8f), Action::OpenSession, "ask"));  // the arrow
    s.wait(5);
    CHECK(s.f.look == Look::Slim);  // and the island gets out of the way while the pointer stays
}

void an_opened_done_session_stays_away_until_it_works_again() {
    Sim s = busy();
    s.tell({session("a", Done, 5)});
    s.to(8);
    CHECK(s.click(70, 29).empty());  // OK
    CHECK(s.f.front == Front::Music);  // the takeover ends with the click
    CHECK(s.logic.shown().empty());
    s.tell({session("a", Done, 5)});
    CHECK(s.logic.shown().empty());
    s.tell({session("a", Working, 9)});
    CHECK(s.logic.shown().size() == 1);
}

void an_opened_done_that_then_asks_shows_nothing_green_first() {
    Sim s = busy();
    s.tell({session("a", Done, 5)});
    s.to(8);
    CHECK(s.click(70, 29).empty());  // OK
    s.tell({session("a", Needs, s.t)});
    const double asked = s.t;
    s.to(asked + .5);  // the spark still runs
    CHECK(s.logic.shown().empty());
    CHECK(s.f.front == Front::Music);
    s.to(asked + .91);
    CHECK(s.f.front == Front::Claude);
    CHECK(order(s.logic) == "a" && s.logic.shown()[0].state == Needs);
}

void an_alert_waits_for_the_open_player_to_close() {
    for (ClaudeState state : {Needs, Done}) {
        Sim s = busy();
        s.openOn(-100, 29);
        s.tell({session("a", state, s.t)});
        NEAR(s.f.spark, 0, .001);
        s.wait(30);
        CHECK(s.f.look == Look::Large && s.f.front == Front::Music);
        CHECK(s.logic.shown()[0].state == state);
        s.point(0, 300);
        s.wait(.31);
        CHECK(s.f.look == Look::Slim && s.f.front == Front::Claude);
        const double closed = s.t - .01;
        s.to(closed + 7.95);
        CHECK(s.f.front == Front::Claude);
        s.to(closed + 8.05);
        CHECK(s.f.front == Front::Music);
    }
}

void a_takeover_does_not_end_under_the_pointer() {
    Sim s = busy();
    s.tell({session("a", Done, 5)});
    s.to(8);
    s.point(0, 29);
    s.wait(.02);
    CHECK(s.f.front == Front::Claude);
    s.press(0, 29);  // held down: no large look, but still hovering
    s.wait(30);
    CHECK(s.f.front == Front::Claude);
    s.release(0, 300);
    s.point(0, 300);
    s.wait(1);
    CHECK(s.f.front == Front::Music);
}

void the_circle_swaps_and_stays_put_until_the_pointer_leaves() {
    Sim s = busy();
    NEAR(s.f.split, 1, .001);
    const float x = circleX(s.f), y = 29.65f;
    CHECK(s.click(x, y).empty());
    s.wait(2);
    CHECK(s.f.front == Front::Claude);
    NEAR(s.f.w, 230, .05);
    NEAR(circleX(s.f), x, .05);
    NEAR(s.f.circleCover, 1, .001);
    s.click(x, y);
    s.wait(.1);
    NEAR(circleX(s.f), x, .05);  // on the way back too
    s.wait(2);
    CHECK(s.f.front == Front::Music);
    s.click(x, y);
    s.wait(2);
    s.point(0, 300);
    s.wait(3);
    CHECK(s.f.front == Front::Claude);  // the choice holds
    NEAR(circleX(s.f), (230 + 44.2) / 2 - 18.35, .05);  // and the pair is centred again
    s.tell({session("a", Needs, s.t)});
    s.tell({session("a", Working, s.t)});
    s.wait(2);
    CHECK(s.f.front == Front::Music);  // until Claude's state changes
}

void the_open_claude_card_keeps_its_order_until_it_closes() {
    Sim s;
    auto a = session("a", Working, 1), b = session("b", Working, 2);
    s.tell({a, b});
    s.to(3);
    s.openOn(-100, 29);
    CHECK(order(s.logic) == "ba");

    a = session("a", Needs, s.t);  // would jump to the front
    s.tell({a, b});
    NEAR(s.f.spark, 0, .001);
    s.wait(2);
    CHECK(order(s.logic) == "ba");
    CHECK(s.logic.shown()[1].state == Needs);  // in place

    const auto c = session("c", Needs, s.t), d = session("d", Working, s.t), e = session("e", Done, s.t),
               f = session("f", Needs, s.t);
    s.tell({a, b, c});
    s.wait(2);
    s.tell({a, b, c, d});
    s.wait(2);
    CHECK(order(s.logic) == "bacd");  // new ones at the end, in the order they came
    s.tell({a, b, c, d, e});
    s.wait(2);
    s.tell({a, b, c, d, e, f});
    s.wait(2);
    CHECK(order(s.logic) == "bacde");  // no room for a sixth, however urgent
    s.tell({a, c, d, e, f});
    s.wait(2);
    CHECK(order(s.logic) == "acdef");  // one ended: it goes, and there is room again

    s.point(0, 300);
    s.wait(.31);
    CHECK(s.f.look == Look::Slim && s.f.h > 100);
    CHECK(order(s.logic) == "acdef");  // closing is not closed: moving back still finds the rows where they were
    s.wait(2);
    CHECK(order(s.logic) == "acfde");  // closed: the normal order
}

// off the card long enough for it to start closing, and back onto it while moving back still reopens it
void a_claude_card_reopened_before_it_has_closed_keeps_its_order() {
    Sim s;
    auto a = session("a", Working, 1), b = session("b", Working, 2);
    s.tell({a, b});
    s.to(3);
    s.openOn(-100, 29);
    a = session("a", Needs, s.t);
    s.tell({a, b});
    s.wait(2);
    CHECK(order(s.logic) == "ba");
    for (double away : {.32, .4, .5, .57}) {
        Sim r = s;
        r.point(0, 300);
        r.wait(away);
        CHECK(r.f.look == Look::Slim && r.f.h > 45);
        CHECK(order(r.logic) == "ba");
        r.point(0, r.f.top + r.f.h - 5);
        CHECK(r.f.look == Look::Large && r.f.front == Front::Claude);
        r.wait(2);
        CHECK(order(r.logic) == "ba");
        CHECK(one(r.click(0, 182), Action::OpenSession, "a"));  // the row under the pointer
    }
}

// the question was answered while the card was open: a slip of the pointer must not bring back the player instead
void a_claude_card_reopened_before_it_has_closed_is_not_the_player() {
    Sim s = busy();
    s.tell({session("a", Needs, 5), session("b", Working, 4)});
    s.to(8);
    s.openOn(-120, 29);
    s.tell({session("a", Working, s.t), session("b", Working, 4)});
    s.wait(2);
    CHECK(s.f.look == Look::Large && s.f.front == Front::Claude);
    s.point(0, 300);
    s.wait(.35);
    CHECK(s.f.look == Look::Slim && s.f.front == Front::Music && s.f.h > 45);
    s.point(0, s.f.top + s.f.h - 5);
    CHECK(s.f.look == Look::Large && s.f.front == Front::Claude);
    s.wait(2);
    CHECK(one(s.click(0, 182), Action::OpenSession, "b"));
    // once it has closed, the island is free again: the next look is the player's
    s.point(0, 300);
    s.wait(2);
    s.openOn(-100, 29);  // the cover
    CHECK(s.f.look == Look::Large && s.f.front == Front::Music);
}

// a player that took the card's place would take the click meant for a session
void the_open_claude_card_is_not_swapped_for_the_player() {
    Sim s = busy();
    s.tell({session("a", Needs, 5)});
    s.to(8);
    s.openOn(-120, 29);
    CHECK(s.f.look == Look::Large && s.f.front == Front::Claude);
    s.tell({session("a", Working, s.t)});  // answered: the takeover ends
    s.wait(2);
    CHECK(s.f.look == Look::Large && s.f.front == Front::Claude);
    s.point(0, 300);
    s.wait(1);
    CHECK(s.f.look == Look::Slim && s.f.front == Front::Music);
}

// ---------------------------------------------------------------- Claude's pill: two ways in

// a resting mouse opens it from anywhere on it (-115 to 115 with no song beside it), not from the song's circle beside it
void claudes_pill_opens_from_anywhere_on_it_and_not_from_the_songs_circle() {
    for (const ClaudeState state : {Working, Needs, Done}) {
        for (const float x : {-114.f, -96.f, -40.f, 0.f, 60.f, 110.f}) {  // the logo, the name, the state
            if (state == Done && x > 50) continue;  // its OK, where resting opens nothing
            Sim s;
            s.tell({session("a", state, 0)});
            s.to(2);
            s.point(x, 29);
            s.wait(.2);
            CHECK(s.f.look == Look::Slim && s.f.front == Front::Claude);
            s.wait(.1);
            CHECK(s.f.look == Look::Large && s.f.front == Front::Claude);
        }
    }
    // in the 8 s in which Claude takes the pill from the song: the pill ends at 92.9, the circle begins at 100.4
    for (const float x : {96.f, 118.75f}) {  // the gap, the circle
        Sim s = busy();
        s.tell({session("a", Needs, 5)});
        s.to(7);
        s.point(x, 29);
        s.wait(5);
        CHECK(s.f.look == Look::Slim && s.f.front == Front::Claude);
        s.point(-40, 29);  // the name
        s.wait(.3);
        CHECK(s.f.look == Look::Large && s.f.front == Front::Claude);
    }
}

void a_click_on_claudes_pill_opens_the_card_and_its_arrow_the_session() {
    for (const float x : {-100.f, -40.f, 0.f, 110.f}) {  // the logo, the name, the state
        Sim s;
        s.tell({session("a", Needs, 0)});
        s.to(2);
        CHECK(s.click(x, 29).empty());
        s.wait(5);  // under a mouse that does not move it stays
        CHECK(s.f.look == Look::Large && s.f.front == Front::Claude);
        CHECK(one(s.click(158, 52.8f), Action::OpenSession, "a"));
    }
    Sim s;  // and closes by the usual rule
    s.tell({session("a", Working, 0)});
    s.to(2);
    s.click(0, 29);
    s.wait(1);
    s.point(0, 300);
    s.wait(.25);
    CHECK(s.f.look == Look::Large);
    s.wait(.1);
    CHECK(s.f.look == Look::Slim);
}

// with Claude the song's circle stays however long it has been paused and wherever the mouse is; without Claude, the line
void a_song_paused_for_an_hour_keeps_its_circle_beside_claude() {
    Sim s = busy();
    s.pause();
    s.to(3600);
    CHECK(s.f.look == Look::Slim && s.f.front == Front::Claude);
    NEAR(s.f.split, 1, .001);
    NEAR(s.f.circleCover, 1, .001);
    s.tell({});  // the session ends: the 30 s are long over
    s.wait(2);
    CHECK(s.f.look == Look::Slim && s.f.front == Front::None);

    Sim w = playing();
    w.pause();
    w.to(3600);
    CHECK(w.f.look == Look::Slim && w.f.front == Front::None);
}

// tucked into the line, the song paused: the mouse in the middle brings the pill out, crossing it opens nothing, and the
// circle beside it gives the player, where play can be pressed
void out_of_the_line_crossing_the_middle_opens_nothing_and_the_circle_shows_the_player() {
    Sim s = busy();
    s.pause();
    s.to(60);
    s.logic.fullScreen(true, s.t);  // only the line
    s.wait(2);
    s.point(0, 2);
    s.wait(.1);
    s.point(0, 29);
    s.wait(.2);
    CHECK(s.f.look == Look::Slim && s.f.front == Front::Claude);
    CHECK(s.click(118.75f, 29.65f).empty());  // the circle
    s.wait(2);
    CHECK(s.f.look == Look::Slim && s.f.front == Front::Music);
    CHECK(one(s.click(s.f.left + s.f.w / 2, 29), Action::Toggle));
}

// the mouse moves onto the song's pill just as Claude takes it: Claude's is under it now, but it has not moved onto that
void claude_taking_the_pill_under_a_still_mouse_opens_nothing() {
    Sim s = busy();
    s.tell({session("a", Needs, 5)});
    s.to(5.8);          // the spark runs, the song is still in front
    s.point(-105, 29);  // on its cover, where Claude's pill will be
    s.wait(2);
    CHECK(s.f.look == Look::Slim && s.f.front == Front::Claude);
}

// 83 with nothing below the arrow's part: as much under the logo as above it. Under a question's last line or the last row
// there is about as much as at the sides (23.5); the rows are clicked where that height puts them.
void the_claude_card_is_as_high_as_what_is_on_it() {
    NEAR(claudeHeight(0, 0), 83, 0);
    NEAR(claudeHeight(1, 0), 119, 0);  // a question of one line: 81 + 19 + 10, and 9
    NEAR(claudeHeight(3, 0), 157, 0);
    NEAR(claudeHeight(0, 1), 127, 0);  // 83, a row of 30, and 14
    NEAR(claudeHeight(2, 4), 263, 0);
    for (const int others : {0, 2}) {
        Sim s;
        Metrics m;
        m.claudeLarge = claudeHeight(0, others);
        s.logic.metrics(m);
        std::vector<Session> list = {session("a", Working, 3)};
        for (int i = 0; i < others; ++i) list.push_back(session(i ? "c" : "b", Working, 2 - i));
        s.tell(list);
        s.to(2);
        s.click(0, 29);
        s.wait(2);
        NEAR(s.f.h, m.claudeLarge, .05);
        NEAR(s.f.rTop, others ? 44 : 41.5, .01);  // never rounder than half its height
        NEAR(s.f.rBottom, s.f.rTop, .01);
        for (int i = 0; i < others; ++i) {
            s.wait(.5);  // not the second half of a double click
            CHECK(one(s.click(0, 11.3f + claudeRows(0) + 30 * i + 15), Action::OpenSession, i ? "c" : "b"));
        }
    }
}

// ---------------------------------------------------------------- the mouse on a button

// the slim pill's buttons: x -40, 0 and 40, centre y 29.65, 36 wide
void the_button_under_the_mouse_is_lit() {
    Sim s = playing();
    CHECK(s.f.lit == Control::None);
    s.point(0, 29);
    CHECK(s.f.lit == Control::Toggle);
    s.point(40, 29);
    CHECK(s.f.lit == Control::Next);
    s.point(-40, 29);
    CHECK(s.f.lit == Control::Mode);
    s.point(-70, 29);  // the cover is no button
    s.wait(.2);
    CHECK(s.f.lit == Control::None);

    Sim o;  // the empty pill is no button, its card's four are
    o.point(0, 5);
    o.wait(1);
    o.point(0, 29);
    CHECK(o.f.lit == Control::None);

    Sim c = busy();  // what sits on the circle; Claude's slim pill has no button
    c.point(circleX(c.f), 29);
    CHECK(c.f.lit == Control::Circle);
    Sim q = busy(false);
    q.point(0, 29);
    CHECK(q.f.lit == Control::None);
}

// the large player's: back, pause, next at x -80, 0, 80 and y 168.7; the mode button at 160.8, 169.7
void the_large_looks_buttons_are_lit_too() {
    Sim s = playing();
    s.openOn();
    const struct { float x, y; Control is; } player[] = {{-80, 168.7f, Control::Prev}, {0, 168.7f, Control::Toggle}, {80, 168.7f, Control::Next}, {163.4f, 91.3f, Control::Mode}};
    for (auto b : player) {
        s.point(b.x, b.y);
        CHECK(s.f.lit == b.is);
    }
    Sim c;  // the card of three: the arrow, and a row for each of the others
    c.tell({session("a", Working, 1), session("b", Working, 2), session("c", Working, 3)});
    c.to(3);
    c.openOn(-100, 29);
    const float foot = c.f.top + c.f.h - 14;
    c.point(158, 52.8f);
    CHECK(c.f.lit == Control::Open);
    c.point(0, foot - 45);
    CHECK(c.f.lit == Control::Row0);
    c.point(0, foot - 15);
    CHECK(c.f.lit == Control::Row1);
}

void a_mouse_that_only_lies_there_lights_nothing() {
    Sim s;
    s.logic.pointerSeen(0, 29);  // resting where the pill comes up
    s.play();
    s.point(0, 29);              // Windows reports it again: not a move
    s.wait(2);
    CHECK(s.f.lit == Control::None);
    s.point(1, 29);
    CHECK(s.f.lit == Control::Toggle);

    Sim c;  // or it clicks
    c.logic.pointerSeen(40, 29);
    c.play();
    c.wait(2);
    c.press(40, 29);
    CHECK(c.f.lit == Control::Next);
}

void between_two_buttons_nothing_flashes() {
    Sim s = playing();
    s.point(0, 29);
    s.wait(1);
    s.point(20, 29);  // x 18..22 is nobody's
    CHECK(s.f.lit == Control::Toggle);
    s.wait(.05);
    CHECK(s.f.lit == Control::Toggle);
    s.point(40, 29);
    CHECK(s.f.lit == Control::Next);

    s.point(0, 29);
    s.point(20, 29);  // and there it stays
    const double since = s.t;
    s.to(since + .149);
    CHECK(s.f.lit == Control::Toggle);
    s.to(since + .151);
    CHECK(s.f.lit == Control::None);

    s.point(0, 29);
    s.point(19, 29);
    s.wait(.1);
    s.point(21, 29);  // moving on between them does not start the .15 s again
    s.wait(.06);
    CHECK(s.f.lit == Control::None);

    s.point(0, 29);
    s.point(0, 80);  // off the island altogether
    CHECK(s.f.lit == Control::None);
}

void when_the_buttons_slide_away_what_is_then_under_the_mouse_lights_up() {
    Sim s = playing();
    s.click(-40, 29);  // wave to lyrics: the buttons move right, nothing is left there
    s.wait(.2);
    CHECK(s.f.lyrics && s.f.lit == Control::None);

    Sim l;  // a lyric pill 272.8 wide has its mode button at x 32.4
    Metrics m;
    m.widestLine = 100;
    l.logic.metrics(m);
    l.logic.mode(true);
    l.play();
    l.to(2);
    l.point(32, 29);
    CHECK(l.f.lit == Control::Mode);
    l.click(32, 29);  // back to wave: next slides under the mouse
    l.wait(.2);
    CHECK(!l.f.lyrics && l.f.lit == Control::Next);
}

void nothing_stays_lit_once_the_island_is_no_longer_in_use() {
    Sim s = playing();
    s.openOn();
    s.point(0, 168.7f);
    s.wait(1);
    CHECK(s.f.lit == Control::Toggle);
    s.point(0, 300);
    CHECK(s.f.lit == Control::None);
    s.wait(1);
    CHECK(s.f.look == Look::Slim && s.f.lit == Control::None);

    Sim g = playing();  // the player closes over a still mouse, which then lies where the slim pill has its pause
    g.openOn();
    g.point(0, 29);
    g.gone();
    g.wait(1);
    g.point(0, 29);
    g.wait(1);
    CHECK(g.f.look == Look::Slim && g.f.lit == Control::None);
}

// "nothing jumps to white": the look stays until the music buttons can no longer be seen
void an_alert_taking_the_pill_over_keeps_the_look_while_the_buttons_fade() {
    for (bool reduced : {false, true}) {
        Sim s;
        s.logic.reducedMotion(reduced);
        s.play();
        s.to(2);
        s.point(0, 29);
        s.wait(1);
        s.tell({session("a", Needs, s.t)});
        int fading = 0;
        for (const double end = s.t + 2; s.t < end - 1e-9;) {
            s.wait(1.0 / 120);
            if (s.f.slimMusic.opacity > .01f) CHECK(s.f.lit == Control::Toggle);
            fading += s.f.front == Front::Claude && s.f.slimMusic.opacity > .01f;
        }
        CHECK(fading > 0);
        CHECK(s.f.front == Front::Claude && s.f.slimMusic.opacity == 0 && s.f.lit == Control::None);
    }
}

// 1.1, 0.84, 1.1 with the others at 50 % all the time; and while a button is held no other one reacts
void a_held_button_is_the_only_one_that_reacts() {
    Sim s = playing();
    s.point(40, 29);
    s.press(40, 29);
    CHECK(s.f.lit == Control::Next && s.f.pressed == Control::Next);
    s.release(40, 29);
    CHECK(s.f.lit == Control::Next && s.f.pressed == Control::None);
    s.wait(1);
    CHECK(s.f.lit == Control::Next);

    s.press(40, 29);
    s.point(0, 29);  // onto another button
    CHECK(s.f.lit == Control::Next);
    s.point(20, 29);  // onto none
    s.wait(1);
    CHECK(s.f.lit == Control::Next);
    s.point(0, 80);  // off the island
    s.wait(1);
    CHECK(s.f.lit == Control::Next);
    s.point(0, 29);
    s.release(0, 29);  // let go on another: that one now
    CHECK(s.f.lit == Control::Toggle);

    s.point(-70, 29);
    s.wait(.2);
    s.press(-70, 29);  // the bare pill held: a click would press no button now
    s.point(0, 29);
    CHECK(s.f.lit == Control::None);
    s.release(0, 29);
    CHECK(s.f.lit == Control::Toggle);
}

void the_mode_button_of_a_song_without_lyrics_changes_nothing() {
    Sim s;
    s.play(false);
    s.to(2);
    s.point(-40, 29);
    CHECK(s.f.lit == Control::None);
    s.point(0, 29);
    s.point(-40, 29);  // from pause onto it: as onto no button
    CHECK(s.f.lit == Control::Toggle);
    s.wait(.16);
    CHECK(s.f.lit == Control::None);
    s.press(-40, 29);
    CHECK(s.f.lit == Control::None && s.f.pressed == Control::Mode);
    s.release(-40, 29);
    CHECK(s.f.lit == Control::None);
    s.openOn();
    s.point(163.4f, 91.3f);
    CHECK(s.f.lit == Control::None);
}

// no frames for it: the logic sleeps as it does without a mouse, and wakes once if the .15 s are running
void a_mouse_resting_on_a_button_costs_nothing() {
    Sim s = wideLyrics(false);  // no wave to draw: buttons at x 106, 146, 186
    s.wait(1);
    s.point(146, 29);
    CHECK(s.f.lit == Control::Toggle && s.logic.nextWake(s.t) == INFINITY);
    s.wait(5);
    CHECK(s.f.lit == Control::Toggle && s.logic.nextWake(s.t) == INFINITY);
    s.point(126, 29);  // between two
    NEAR(s.logic.nextWake(s.t), s.t + .15, 1e-9);
    s.f = s.logic.step(s.t = s.logic.nextWake(s.t));  // exactly then
    CHECK(s.f.lit == Control::None);
}

// ---------------------------------------------------------------- shuffle, loop, the "+" and the microphone

Extras allowed(Saved saved = Saved::No) { return {false, true, Repeat::Off, true, saved}; }
// the large player, open and still; `words`: with the lyrics band
Sim opened(const Extras& e, bool words = false) {
    Sim s;
    s.logic.mode(words);
    s.logic.player(e, 0);
    s.play();
    s.to(2);
    s.openOn();
    return s;
}

void the_new_buttons_are_where_the_drawing_has_them() {
    for (const bool words : {false, true}) {
        Sim s = opened(allowed(), words);
        const float row = words ? 218.7f : 168.7f;  // the lower row moves down by 50; the "+" and the microphone stay
        CHECK(one(s.click(-160.8f, row), Action::Shuffle) && s.f.lit == Control::Shuffle);
        CHECK(one(s.click(160.8f, row), Action::Loop) && s.f.lit == Control::Loop);
        CHECK(one(s.click(122, 66.7f), Action::Save) && s.f.lit == Control::Save);
        CHECK(one(s.click(163.4f, 91.3f), Action::ModeChanged) && s.f.lit == Control::Mode);
    }
}

void a_button_that_is_not_allowed_does_nothing_and_does_not_light() {
    Sim s = opened({false, false, Repeat::Off, false, Saved::Unknown});
    const struct { float x, y; } off[] = {{-160.8f, 168.7f}, {160.8f, 168.7f}, {122, 66.7f}};
    for (auto b : off) {
        CHECK(s.click(b.x, b.y).empty());
        s.wait(.2);
        CHECK(s.f.lit == Control::None && s.f.look == Look::Large);
    }
    s.logic.player(allowed(Saved::Login), s.t);  // a click on this "+" logs in
    CHECK(one(s.click(122, 66.7f), Action::Save) && s.f.lit == Control::Save);
    s.logic.player(allowed(Saved::Off), s.t);    // no "+" at all: bare card there
    CHECK(s.click(122, 66.7f).empty());
    s.wait(.2);
    CHECK(s.f.lit == Control::None);
}

void the_frame_carries_what_the_player_says_and_a_save_starts_the_swap() {
    Sim s = playing();
    s.logic.player({true, true, Repeat::One, false, Saved::Unknown}, s.t);
    s.wait(.1);
    CHECK(s.f.extras.shuffle && s.f.extras.canShuffle && s.f.extras.loop == Repeat::One && !s.f.extras.canLoop && s.f.extras.saved == Saved::Unknown);
    s.logic.player(allowed(Saved::Yes), s.t);    // a song that is saved already: the check is simply there
    s.wait(.1);
    CHECK(s.f.saveAge >= 9);
    s.logic.player(allowed(Saved::No), s.t);     // removed: they swap
    CHECK(s.logic.nextWake(s.t) == 0);
    s.wait(.2);
    NEAR(s.f.saveAge, .2, .001);
    s.logic.player(allowed(Saved::No), s.t);     // told again: not a new swap
    s.wait(.1);
    NEAR(s.f.saveAge, .3, .001);
    s.logic.player(allowed(Saved::Yes), s.t);
    s.wait(.1);
    NEAR(s.f.saveAge, .1, .001);
    CHECK(after(Repeat::Off) == Repeat::All && after(Repeat::All) == Repeat::One && after(Repeat::One) == Repeat::Off);
}

// Spotify's news of a change comes late. A second click before it counts from what was asked; the picture waits.
void two_quick_clicks_on_shuffle_and_loop_are_two() {
    Sim s = opened(allowed());  // both off
    const auto loop = [&] {
        const auto a = s.click(160.8f, 168.7f);
        return a.size() == 1 && a[0].kind == Action::Loop ? a[0].loop : Repeat::Off;
    };
    const auto shuffle = [&] {
        const auto a = s.click(-160.8f, 168.7f);
        CHECK(one(a, Action::Shuffle));
        return !a.empty() && a[0].shuffle;
    };
    CHECK(loop() == Repeat::All);
    CHECK(loop() == Repeat::One);
    CHECK(shuffle());
    CHECK(!shuffle());
    CHECK(s.f.extras.loop == Repeat::Off && !s.f.extras.shuffle);
    Extras e = allowed();
    e.loop = Repeat::All, e.shuffle = true;  // the news of the first clicks: not yet what was asked last
    s.logic.player(e, s.t);
    CHECK(loop() == Repeat::Off);
    CHECK(shuffle());
    e.loop = Repeat::Off;  // now it is reported, so what the player says counts again, at once
    s.logic.player(e, s.t);
    e.loop = Repeat::All;  // changed in Spotify itself
    s.logic.player(e, s.t);
    CHECK(loop() == Repeat::One);
    s.wait(2.1);  // never reported: after 2 s from what the player says
    CHECK(loop() == Repeat::One);
}

// the window keeps a spot under a still mouse only for an island in use
void the_frame_says_when_the_island_is_not_in_use() {
    Sim s = playing();
    CHECK(s.f.idle);
    s.point(-70, 29);
    CHECK(!s.f.idle);
    s.wheel();  // tucked away under the mouse
    CHECK(s.f.idle);
    Sim p = playing();
    p.point(-70, 29);
    p.logic.pauseIsland(true, p.t);
    p.wait(.01);
    CHECK(p.f.idle);
    Sim q = playing();
    q.point(-70, 29);
    q.point(0, 300);
    CHECK(!q.f.idle);  // not left yet
    q.wait(.4);
    CHECK(q.f.idle);
}

// title and artist end before the "+": this one is too long for the room now, so it scrolls and must be woken for
void a_title_that_reaches_the_plus_scrolls() {
    Sim s = playing();
    Metrics m;
    m.title = 200;
    s.logic.metrics(m);
    s.pause();
    s.point(-70, 29);
    s.to(s.t + .25);
    const double opened = s.t;
    s.to(opened + 2);
    NEAR(s.logic.nextWake(s.t), opened + 2.8, 1e-9);
}

// ---------------------------------------------------------------- the time bar

Extras movable() {
    Extras e = allowed();
    e.canSeek = true;
    return e;
}
// the large player over a song of 200 s that is at 50 s
Sim onBar(bool words = false, const Extras& e = movable()) {
    Sim s = opened(e, words);
    s.logic.track(50, 200, s.t);
    s.wait(.1);
    return s;
}
// where the time `at` is on the bar: it runs from 60.5 to 343 on a card whose left is at -204
float barX(double at) { return static_cast<float>(-204 + 60.5 + 282.5 * at / 200); }
constexpr float BarY = 11.3f + 112.95f;
// the one jump that was asked for; -1: none, or more than that
double jumpedTo(const std::vector<Action>& a) { return a.size() == 1 && a[0].kind == Action::Seek ? a[0].at : -1; }

void a_press_on_the_bar_asks_for_that_place_once_when_let_go() {
    for (const bool words : {false, true}) {
        const float y = BarY + (words ? 50 : 0);
        Sim s = onBar(words);
        s.point(barX(100), y);
        s.logic.actions();
        s.press(barX(100), y);
        NEAR(s.f.pos, 100, .01);  // the dot jumps there
        s.wait(1);
        CHECK(s.logic.actions().empty());  // nothing is sent before letting go
        s.release(barX(100), y);
        NEAR(jumpedTo(s.logic.actions()), 100, .01);
        CHECK(s.logic.actions().empty());
    }
}

void the_held_dot_follows_the_mouse_and_stops_at_both_ends() {
    Sim s = onBar();
    s.press(barX(50), BarY);
    s.point(-700, 0);  // far to the left of the island
    NEAR(s.f.pos, 0, 0);
    s.point(700, 500);  // below and to the right of it
    NEAR(s.f.pos, 200, 0);  // the two times are those of the dot
    s.logic.track(51, 200, s.t);  // and stay so while the song runs on
    s.wait(3);
    NEAR(s.f.pos, 200, 0);
    s.release(700, 500);
    NEAR(jumpedTo(s.logic.actions()), 199, 1e-9);  // the latest place is 1 s before the end
    s.wait(.05);
    s.press(barX(100), BarY);
    s.point(-700, BarY);
    s.release(-700, BarY);
    NEAR(jumpedTo(s.logic.actions()), 0, 0);
}

void the_card_stays_while_the_bar_is_held_and_closes_300_ms_after_letting_go_outside() {
    Sim s = onBar();
    s.press(barX(100), BarY);
    s.point(barX(120), 400);
    s.wait(2);
    CHECK(s.f.look == Look::Large && s.f.lit == Control::Seek);
    NEAR(s.f.pos, 120, .01);
    s.release(barX(150), 400);  // outside the card it counts as well
    NEAR(jumpedTo(s.logic.actions()), 150, .01);
    CHECK(s.f.lit == Control::None);
    s.wait(.25);
    CHECK(s.f.look == Look::Large);
    s.wait(.1);
    CHECK(s.f.look == Look::Slim);
}

void the_time_under_the_mouse_is_told_on_the_whole_bar() {
    for (const bool words : {false, true}) {
        const float y = BarY + (words ? 50 : 0);
        Sim s = onBar(words);
        const double from = s.f.pos, began = s.t;
        const struct { float x, dy; double at; } on[] = {
            {barX(0), 0, 0}, {barX(100), 0, 100}, {barX(200), 0, 200},
            {54 - 204 + .1f, 0, 0}, {349 - 204 - .1f, 0, 200},  // the dot reaches past the ends
            {barX(100), -11.9f, 100}, {barX(100), 11.9f, 100},
        };
        for (const auto& c : on) {
            s.point(c.x, y + c.dy);
            CHECK(s.f.lit == Control::Seek);
            NEAR(s.f.hover, c.at, .01);
            NEAR(s.f.pos, from + s.t - began, .001);  // the dot stays where the song is
        }
        const struct { float x, dy; } off[] = {{54 - 204 - 1, 0}, {349 - 204 + 1, 0}, {barX(100), -13}, {barX(100), 13}};
        for (auto c : off) {
            s.point(c.x, y + c.dy);
            s.wait(.2);
            CHECK(s.f.lit == Control::None && s.f.hover < 0);
        }
    }
}


void every_way_a_hold_ends_without_a_jump() {
    const struct { const char* name; void (*end)(Sim&); } ways[] = {
        {"another song", [](Sim& s) { s.logic.newSong(s.t); }},
        {"the music goes", [](Sim& s) { s.logic.music(Music::None, false, s.t); }},
        {"full screen begins", [](Sim& s) { s.logic.fullScreen(true, s.t); }},
        {"the island is paused", [](Sim& s) { s.logic.pauseIsland(true, s.t); }},
        {"Windows takes the press", [](Sim& s) { s.logic.cancel(s.t); }},
        {"the pointer is gone", [](Sim& s) { s.logic.pointerGone(s.t); }},
        {"Spotify forbids it", [](Sim& s) { s.logic.player(allowed(), s.t); }},
        {"an advert, with no length", [](Sim& s) { s.logic.track(0, 0, s.t); }},
    };
    for (const auto& w : ways) {
        Sim s = onBar();
        s.press(barX(100), BarY);
        w.end(s);
        s.wait(.05);
        check(s.f.pressed != Control::Seek, w.name, __LINE__);
        s.point(barX(150), BarY);
        s.release(barX(150), BarY);
        check(s.logic.actions().empty(), w.name, __LINE__);
    }
    Sim s = opened(movable());  // in full screen already: being told so again, as the app does, ends nothing
    s.logic.track(50, 200, s.t);
    s.logic.fullScreen(true, s.t);
    s.press(barX(100), BarY);
    s.logic.fullScreen(true, s.t);
    s.wait(.05);
    s.release(barX(100), BarY);
    NEAR(jumpedTo(s.logic.actions()), 100, .01);
}

// a click at that place of the bar
void jumpTo(Sim& s, double at) {
    s.point(barX(at), BarY);
    s.logic.actions();
    s.press(barX(at), BarY);
    s.release(barX(at), BarY);
    NEAR(jumpedTo(s.logic.actions()), at, .01);
}

void after_a_jump_older_reports_do_not_move_the_dot_back() {
    Sim s = onBar();
    jumpTo(s, 100);
    const double let = s.t;
    s.wait(.3);
    s.logic.track(50.5, 200, s.t);  // what was said before the player took it
    s.wait(.1);
    NEAR(s.f.pos, 100 + s.t - let, .01);  // the dot stays, and runs on from there
    s.logic.track(101.9, 200, s.t);  // near enough: the player has taken it, and is believed again
    s.wait(.1);
    NEAR(s.f.pos, 102, .01);
    s.logic.track(50, 200, s.t);
    s.wait(.1);
    NEAR(s.f.pos, 50.1, .01);

    jumpTo(s, 150);
    s.wait(1.4);
    s.logic.track(52, 200, s.t);
    s.wait(.05);
    CHECK(s.f.pos > 150);
    s.wait(.1);
    s.logic.track(52, 200, s.t);  // after 1.5 s any report is believed
    s.wait(.05);
    NEAR(s.f.pos, 52.05, .01);

    jumpTo(s, 150);
    s.wait(.3);
    s.logic.newSong(s.t);  // the next song starts at its start: not an old report
    s.logic.track(0, 180, s.t);
    s.wait(.1);
    NEAR(s.f.pos, .1, .01);
}

void a_paused_song_is_moved_and_stays_paused() {
    Sim s = onBar();
    s.pause();
    jumpTo(s, 100);
    s.wait(1);
    NEAR(s.f.pos, 100, .01);
    CHECK(s.f.music == Music::Paused);
}

void a_bar_that_cannot_be_moved_is_no_control() {
    for (const double dur : {200.0, 0.0}) {  // forbidden by Spotify; no length, as in an advert
        Extras e = movable();
        e.canSeek = dur == 0;
        Sim s = opened(e);
        s.logic.track(0, dur, s.t);
        s.point(barX(100), BarY);
        s.wait(.2);
        CHECK(s.f.lit == Control::None && s.f.hover < 0);
        s.press(barX(100), BarY);
        CHECK(s.f.pressed == Control::Body);
        s.release(barX(100), BarY);
        CHECK(s.logic.actions().empty());
    }
}

void the_buttons_below_the_bar_and_the_title_above_keep_their_clicks() {
    for (const bool words : {false, true}) {
        Sim s = onBar(words);
        const float down = words ? 50.f : 0.f;
        CHECK(one(s.click(0, 168.7f + down), Action::Toggle));
        CHECK(one(s.click(-80, 168.7f + down), Action::Prev));
        CHECK(one(s.click(-160.8f, 168.7f + down), Action::Shuffle));
        s.point(-54, 56.3f);  // the title
        s.press(-54, 56.3f);
        CHECK(s.f.pressed == Control::Body);
        s.release(-54, 56.3f);
        CHECK(s.logic.actions().empty());
    }
}

void ctrl_the_wheel_and_the_right_button_do_nothing_while_the_bar_is_held() {
    Sim s = onBar();
    s.press(barX(100), BarY);
    s.keys(true);
    s.wheel();
    s.wheel(-120);
    CHECK(s.wait(.05).squish == 0);
    s.logic.rightClick(barX(100), BarY, false, s.t);
    s.wait(1);
    CHECK(!s.logic.seeThrough() && s.f.look == Look::Large && s.f.front == Front::Music && s.f.pressed == Control::Seek);
    s.release(barX(100), BarY);
    NEAR(jumpedTo(s.logic.actions()), 100, .01);
}

void a_claude_alert_waits_while_the_bar_is_held() {
    Sim s = onBar();
    s.press(barX(100), BarY);
    s.point(0, 400);
    s.tell({session("a", Needs, s.t)});
    s.wait(3);
    CHECK(s.f.look == Look::Large && s.f.front == Front::Music && s.f.pressed == Control::Seek);
    s.release(0, 400);
    s.wait(1);
    CHECK(s.f.look == Look::Slim && s.f.front == Front::Claude);  // then it has its turn

    Sim p;  // over a paused song that had run out, where any session would take the card at once
    p.logic.fullScreen(true, 0);  // the line
    p.logic.player(movable(), 0);
    p.play();
    p.to(2);
    p.pause();
    p.to(40);
    p.point(0, 5);
    p.wait(.5);
    p.openOn();
    p.logic.track(50, 200, p.t);
    p.press(barX(100), BarY);
    CHECK(p.f.pressed == Control::Seek);
    p.tell({session("a", Working, p.t)});
    p.wait(1);
    CHECK(p.f.front == Front::Music && p.f.pressed == Control::Seek);
}

// ---------------------------------------------------------------- motion

// w, h, p, split every 50 ms, read from prototype/island-mockup.html in headless Edge, stepped at 240 frames a second
// (frozen with ?t=0, then settle(), the event, and step(1/240)).
// Splitting's split is not the mockup's: the circle swings out as on the iPhone, a spring of response .65, damping .54.
struct Ref { float w, h, p, split; };
const Ref Opening[] = {{193, 36.7f, 0, 0}, {222.173f, 58.926f, .136f, 0}, {276.094f, 100.006f, .386f, 0}, {327.626f, 139.266f, .626f, 0}, {366.482f, 168.869f, .807f, 0}, {391.438f, 187.882f, .923f, 0}, {405.168f, 198.342f, .987f, 0}, {411.293f, 203.009f, 1.015f, 0}, {412.989f, 204.301f, 1.023f, 0}, {412.531f, 203.952f, 1.021f, 0}, {411.317f, 203.027f, 1.015f, 0}, {410.078f, 202.083f, 1.01f, 0}, {409.111f, 201.346f, 1.005f, 0}, {408.472f, 200.86f, 1.002f, 0}, {408.11f, 200.583f, 1.001f, 0}};
const Ref Closing[] = {{408, 200.5f, 1, 0}, {362.28f, 165.667f, .787f, 0}, {298.868f, 117.357f, .492f, 0}, {252.706f, 82.188f, .278f, 0}, {224.729f, 60.873f, .148f, 0}, {209.218f, 49.056f, .075f, 0}, {201.064f, 42.843f, .038f, 0}, {196.927f, 39.692f, .018f, 0}, {194.881f, 38.133f, .009f, 0}, {193.889f, 37.377f, .004f, 0}, {193.416f, 37.017f, .002f, 0}, {193.192f, 36.847f, .001f, 0}, {193.088f, 36.767f, 0, 0}, {193.04f, 36.731f, 0, 0}, {193.018f, 36.714f, 0, 0}};
const Ref Splitting[] = {{193, 36.7f, 0, 0}, {193, 36.7f, 0, .097f}, {193, 36.7f, 0, .316f}, {193, 36.7f, 0, .568f}, {193, 36.7f, 0, .794f}, {193, 36.7f, 0, .966f}, {193, 36.7f, 0, 1.073f}, {193, 36.7f, 0, 1.124f}, {193, 36.7f, 0, 1.132f}, {193, 36.7f, 0, 1.113f}, {193, 36.7f, 0, 1.082f}, {193, 36.7f, 0, 1.049f}, {193, 36.7f, 0, 1.02f}, {193, 36.7f, 0, 1}, {193, 36.7f, 0, .988f}};
const Ref StripToSlim[] = {{120, 4, 0, 0}, {130.333f, 8.629f, 0, 0}, {149.451f, 17.192f, 0, 0}, {167.596f, 25.32f, 0, 0}, {181.028f, 31.337f, 0, 0}, {189.345f, 35.063f, 0, 0}, {193.6f, 36.969f, 0, 0}, {195.19f, 37.681f, 0, 0}, {195.316f, 37.737f, 0, 0}, {194.816f, 37.514f, 0, 0}, {194.181f, 37.229f, 0, 0}, {193.641f, 36.987f, 0, 0}, {193.269f, 36.82f, 0, 0}, {193.053f, 36.724f, 0, 0}, {192.953f, 36.679f, 0, 0}};

void against(Sim& s, double t0, const Ref (&ref)[15]) {
    for (int k = 0; k <= 168; ++k) {
        const Frame& f = s.logic.step(t0 + k / 240.0);
        if (k % 12) continue;
        const Ref& r = ref[k / 12];
        NEAR(f.w, r.w, std::fmax(.5, .01 * r.w));
        NEAR(f.h, r.h, std::fmax(.5, .01 * r.h));
        NEAR(f.p, r.p, .01);
        NEAR(f.split, r.split, .01);
    }
}

void opening_moves_like_the_mockup() {
    Sim s = playing();
    s.point(-70, 29);
    against(s, s.t + .25, Opening);
}
void closing_moves_like_the_mockup() {
    Sim s = playing();
    s.openOn();
    s.point(0, 300);
    against(s, s.t + .3, Closing);
}
void splitting_moves_like_the_mockup() {
    Sim s = playing();
    s.tell({session("a", Working, 0)});
    against(s, s.t, Splitting);
}
void strip_to_slim_moves_like_the_mockup() {
    Sim s;
    s.logic.fullScreen(true, 0);  // the line
    s.play();
    s.to(2);
    s.logic.fullScreen(false, s.t);
    against(s, s.t, StripToSlim);
}

void the_motion_does_not_depend_on_the_frame_rate() {
    float w[4], h[4];
    int i = 0;
    for (double frame : {1 / 30.0, 1 / 60.0, 1 / 144.0, 1.0}) {  // the last: one late call
        Sim s = playing();
        s.point(-70, 29);
        const double end = s.t + .25 + .2;
        while (s.t + frame < end) s.logic.step(s.t += frame);
        const Frame& f = s.logic.step(s.t = end);
        w[i] = f.w, h[i] = f.h, ++i;
    }
    for (int k = 1; k < 4; ++k) {
        NEAR(w[k], w[0], 1);
        NEAR(h[k], h[0], 1);
    }
}

void the_circle_is_born_only_once_the_pill_is_slim() {
    Sim s = playing();
    s.openOn();
    s.tell({session("a", Working, s.t)});
    s.point(0, 300);
    const double closing = s.t + .3;
    bool grew = false;
    for (double t = closing; t < closing + 1; t += 1 / 240.0) {
        s.to(t);
        if (s.f.h > 45) CHECK(s.f.split < .001f);  // not before the card has closed
        grew |= s.f.split > .9f;
    }
    CHECK(grew);
}

// ---------------------------------------------------------------- the circle comes out

// The circle and its neck as the outline draws them, in DIP. waist: the neck in the middle, 0 without one. reach: how far
// the neck's middle, or a tip, stands out of the pill's round end.
struct Drawn { bool there = false; float left = 0, right = 0, high = 0, mid = 0, waist = 0, reach = 0; };

Drawn drawn(const Frame& f) {
    Drawn d;
    const shape::Path p = shape::outline(f);
    float x = 0, y = 0;   // where the pen is
    bool arc = false;
    for (size_t i = 0; i < p.size(); ++i) {
        const shape::Seg& g = p[i];
        if (g.op == 'Z') continue;
        const int at = g.op == 'C' || g.op == 'A' ? 4 : 0;
        if (g.op == 'A') {
            if (!arc && p[i + 1].op == 'C') {   // a neck: the first curve after the pill's arc ends at its middle
                d.waist = 2 * (f.top + f.h / 2 - p[i + 1].v[5]);
                d.reach = std::max(0.f, p[i + 1].v[4] - (f.left + f.w));
            }
            arc = true;
            // the circle's arc: rx v[0], ry v[1]; the first large one, or in a neck the one between two curves, which is
            // the small one while the circle is still mostly in the pill
            if ((g.v[2] || (i && p[i - 1].op == 'C' && p[i + 1].op == 'C')) && !d.there) {
                const float cy = (y + g.v[5]) / 2, k = (y - cy) / g.v[1], out = g.v[0] * std::sqrt(std::max(0.f, 1 - k * k));
                const float cx = x + (g.v[2] ? out : -out);   // a large arc starts left of the middle, a small one right of it
                d = {true, cx - g.v[0], cx + g.v[0], 2 * g.v[1], cy, d.waist, d.reach};
            }
        }
        x = g.v[at], y = g.v[at + 1];
    }
    return d;
}
float nominalGap(const Frame& f) { return 44.2f * f.split - 36.7f; }   // between the two round ends, as at full height

// The ways the circle comes and goes: a logic at the moment it starts.
struct Way { const char* name; Sim s; double t0; bool in = false; };   // in: the circle goes back
Way besideTheSong() {
    Sim s = playing();
    s.tell({session("a", Working, s.t)});
    return {"beside the song", s, s.t};
}
Way busyFor2s() {
    Way w = besideTheSong();
    w.s.wait(2);
    return w;
}
Way afterTheLargePlayer() {
    Sim s = busyFor2s().s;
    s.openOn(-90, 29);
    s.point(0, 300);
    return {"after the large player", s, s.t + .3};
}
Way outOfTheLine() {
    Sim s = busyFor2s().s;
    s.point(0, 29);
    s.wheel();
    s.wait(1);
    s.point(0, 5);
    s.wheel(-120);
    s.gone();
    return {"out of the line", s, s.t};
}
Way intoTheLine() {
    Sim s = busyFor2s().s;
    s.point(0, 29);
    s.wheel();
    return {"into the line", s, s.t, true};
}
Way theSessionEnds() {
    Sim s = busyFor2s().s;
    s.tell({});
    return {"the session ends", s, s.t, true};
}
Way theLargePlayerOpens() {
    Sim s = busyFor2s().s;
    s.point(-90, 29);
    return {"the large player opens", s, s.t + .25, true};
}
// at 120 Hz, for 1.2 s
std::vector<Frame> frames(Way w) {
    std::vector<Frame> out;
    for (int k = 0; k <= 144; ++k) out.push_back(w.s.logic.step(w.t0 + k / 120.0));
    return out;
}
void atMost(double got, double limit, const char* what, const char* where, int line) {
    if (got <= limit) return;
    ++failures;
    std::printf("FAIL %s (line %d): %s, %s is %g, at most %g\n", test, line, where, what, got, limit);
}
#define AT_MOST(got, limit, where) atMost((got), (limit), #got, (where), __LINE__)

// From one 1/120 s to the next: the circle's edges keep their speed (seen from the pill's end, which moves as it did), its
// width over its height, the neck's waist and how far the neck stands out change by little. On the way back in the circle
// goes faster (the wheel's collapse most of all), so its edges and the waist may change by more.
void the_circle_comes_and_goes_without_a_jump() {
    for (const Way& w : {besideTheSong(), afterTheLargePlayer(), outOfTheLine(), theSessionEnds(), intoTheLine(), theLargePlayerOpens()}) {
        const std::vector<Frame> f = frames(w);
        float edge = 0, wide = 0, waist = 0, reach = 0;
        for (size_t i = 2; i < f.size(); ++i) {
            const Drawn a = drawn(f[i - 2]), b = drawn(f[i - 1]), c = drawn(f[i]);
            if (!b.there || !c.there) continue;
            wide = std::max(wide, std::fabs((c.right - c.left) / c.high - (b.right - b.left) / b.high));
            const float ea = f[i - 2].left + f[i - 2].w, eb = f[i - 1].left + f[i - 1].w, ec = f[i].left + f[i].w;
            if (a.there && c.right > ec)   // only what can be seen of it
                edge = std::max({edge, std::fabs((c.left - ec) - 2 * (b.left - eb) + (a.left - ea)),
                                 std::fabs((c.right - ec) - 2 * (b.right - eb) + (a.right - ea))});
            // higher up there is no neck, or one only just born, whose "waist" is the middle of a tiny fillet: there
            // the outline itself is held to, in the_circle_leaves_a_closing_card_as_a_drop_on_its_middle_line
            if (f[i].h > 40 || f[i - 1].h > 40) continue;
            waist = std::max(waist, std::fabs(c.waist - b.waist));
            reach = std::max(reach, std::fabs(c.reach - b.reach));
        }
        AT_MOST(edge, w.in ? 2.5f : .9f, w.name);
        AT_MOST(wide, .012f, w.name);
        AT_MOST(waist, w.in ? 9.f : 5.f, w.name);
        AT_MOST(reach, 1.5f, w.name);
    }
}

void the_circle_swings_out_past_its_place_and_glides_back() {
    const std::vector<Frame> f = frames(besideTheSong());
    std::vector<float> gap;
    for (const Frame& x : f) gap.push_back(drawn(x).there ? drawn(x).left - (x.left + x.w) : -100);
    const size_t top = std::max_element(gap.begin(), gap.end()) - gap.begin();
    for (size_t i = 1; i <= top; ++i)
        if (gap[i - 1] > -100) CHECK(gap[i] > gap[i - 1]);   // never stands still, never goes back
    CHECK(gap[top] >= 10.5f && gap[top] <= 11.5f);
    CHECK(top >= .33 * 120 && top <= .40 * 120);
    NEAR(gap[static_cast<int>(.65 * 120)], 7.5, .4);
    for (size_t i = top; i < gap.size(); ++i) CHECK(gap[i] >= 6.7f);
    Way w = besideTheSong();
    w.s.wait(3);
    NEAR(drawn(w.s.f).left - (w.s.f.left + w.s.f.w), 7.5, .001);   // at rest as ever: round, 36.7, 7.5 apart
    NEAR(drawn(w.s.f).right - drawn(w.s.f).left, 36.7, .001);
    NEAR(drawn(w.s.f).high, 36.7, .001);
    NEAR(drawn(w.s.f).reach, 0, 0);
}

void the_pill_does_not_swing_with_the_circle() {
    const std::vector<Frame> f = frames(besideTheSong());
    const float rest = -(193 + 44.2f) / 2;
    bool arrived = false;
    for (const Frame& x : f) {
        CHECK(x.left >= rest - .5f);
        arrived |= x.left <= rest + .5f;
        if (arrived) CHECK(x.left <= rest + .5f);
    }
    CHECK(arrived);
    // also where the circle holds still: clicked at the farthest point, the pill's end stays where it will rest
    Way w = besideTheSong();
    w.s.to(w.t0 + .39);
    w.s.click(circleX(w.s.f), 29.65f);
    std::vector<float> end;
    for (int k = 0; k <= 144; ++k) {
        const Frame& x = w.s.wait(1.0 / 120);
        end.push_back(x.left + x.w);
    }
    CHECK(w.s.f.front == Front::Claude);
    for (float e : end) NEAR(e, end.back(), .5);
}

void the_neck_thins_along_apples_curve_and_breaks_once() {
    // Apple's keynote, pill 36.7 high: the waist against the gap between the two round ends
    const float apple[][2] = {{-36.7f, 36.7f}, {-26, 34.8f}, {-19, 32.6f}, {-12.4f, 29.3f}, {-5.7f, 24.5f}, {0, 18.2f}, {5.6f, 7.4f}};
    const std::vector<Frame> f = frames(besideTheSong());
    size_t broke = 0;
    int held = 0;
    for (size_t i = 1; i < f.size(); ++i) {
        const Drawn d = drawn(f[i]);
        const float g = nominalGap(f[i]);
        if (broke) {
            CHECK(d.waist == 0);   // once broken it stays broken, also when the gap comes back under 7.5
            continue;
        }
        if (d.waist > 0 && g <= 5.6f) {
            int k = 1;
            while (apple[k][0] < g) ++k;
            NEAR(d.waist, apple[k - 1][1] + (apple[k][1] - apple[k - 1][1]) * (g - apple[k - 1][0]) / (apple[k][0] - apple[k - 1][0]), 1.5);
            ++held;
        }
        if (d.there && d.waist == 0 && drawn(f[i - 1]).waist > 0) {
            broke = i;
            CHECK(g >= 5.6f && g <= 9);
        }
    }
    CHECK(held > 15);
    CHECK(broke != 0);
    if (!broke) return;
    // the tips draw back into the round ends over some 35 ms: shorter after 17, still there after 33, gone after 50
    const float tip = drawn(f[broke]).reach;
    CHECK(tip > 1);
    CHECK(drawn(f[broke + 2]).reach > 0 && drawn(f[broke + 2]).reach < tip);
    CHECK(drawn(f[broke + 4]).reach > 0);
    CHECK(drawn(f[broke + 6]).reach == 0);
    // and it joins again only when the circle really goes back
    bool joined = false;
    for (const Frame& x : frames(theSessionEnds()))
        if (drawn(x).waist > 0) joined = true, CHECK(nominalGap(x) < 5.7f);
    CHECK(joined);
}

void out_of_the_line_and_into_it_the_circle_is_as_high_as_the_pill() {
    for (const Way& w : {outOfTheLine(), intoTheLine()}) {
        int low = 0;
        for (const Frame& x : frames(w)) {
            const Drawn d = drawn(x);
            if (!d.there || x.h >= 36.7f) continue;
            low += x.h < 30;
            NEAR(d.high, x.h, .01);
            NEAR(d.mid, x.top + x.h / 2, .01);
            // the way to it in proportion, and the neck no thicker than the pill
            NEAR((d.left - (x.left + x.w)) * 36.7f / x.h, 44.2f * x.split - 18.35f * (1 + x.stretch), .05);
            CHECK(d.waist <= x.h + .01f);
        }
        CHECK(low > 5);
    }
}

void the_circle_is_stretched_on_its_way_out_and_round_again_at_rest() {
    const std::vector<Frame> f = frames(besideTheSong());
    float most = 1, widest = 0, mostSplit = 0;
    for (size_t i = 1; i < f.size(); ++i) {
        if (f[i - 1].split < .45f && f[i].split >= .45f) NEAR(f[i].stretch, 1.06, .01);     // about 6 % on the way
        if (f[i - 1].split < .957f && f[i].split >= .957f) NEAR(f[i].stretch, 1.12, .01);   // 12 % at the break
        if (f[i].stretch > most) most = f[i].stretch, mostSplit = f[i].split;
        widest = std::max(widest, f[i].split);
    }
    CHECK(most >= 1.12f && most <= 1.145f);
    NEAR(mostSplit, widest, .005);   // largest where it is farthest out
    Way w = besideTheSong();
    w.s.wait(3);
    NEAR(w.s.f.stretch, 1, 0);
}

winrt::com_ptr<ID2D1PathGeometry> painted(const Frame& f) {
    static const winrt::com_ptr<ID2D1Factory> d2f = [] {
        winrt::com_ptr<ID2D1Factory> made;
        winrt::check_hresult(D2D1CreateFactory(D2D1_FACTORY_TYPE_SINGLE_THREADED, __uuidof(ID2D1Factory), made.put_void()));
        return made;
    }();
    return shape::geometry(d2f.get(), shape::outline(f));
}
// no point of the outline farther than `within` from the outline of the frame before
bool follows(const Frame& now, const Frame& before, float within) {
    const auto a = painted(now), b = painted(before);
    float length = 0;
    winrt::check_hresult(a->ComputeLength(nullptr, .01f, &length));
    for (float at = 0; at < length; at += .5f) {
        D2D1_POINT_2F p;
        BOOL on = FALSE;
        winrt::check_hresult(a->ComputePointAtLength(at, nullptr, .01f, &p, nullptr));
        winrt::check_hresult(b->StrokeContainsPoint(p, 2 * within, nullptr, nullptr, .01f, &on));
        if (!on) return false;
    }
    return true;
}

// How far in from a top corner of the pill's box its outline runs, along the diagonal. side: -1 the left one, 1 the right.
float cornerAt(const Frame& f, int side) {
    const auto g = painted(f);
    const float x = side < 0 ? f.left : f.left + f.w;
    float out = 0, in = 16;
    for (int i = 0; i < 16; ++i) {
        const float at = (out + in) / 2;
        BOOL inside = FALSE;
        winrt::check_hresult(g->FillContainsPoint({ x - side * at, f.top + at }, nullptr, .01f, &inside));
        (inside ? in : out) = at;
    }
    return in * 1.41421356f;
}

// The neck's handle at the pill's end, as a share of the way to the circle. Next to none leaves a corner at both ends.
float handle(const Frame& f) {
    const shape::Path p = shape::outline(f);
    for (size_t i = 0; i + 2 < p.size(); ++i)
        if (p[i].op == 'A' && p[i + 1].op == 'C' && p[i + 2].op == 'C')
            return std::hypot(p[i + 1].v[0] - p[i].v[4], p[i + 1].v[1] - p[i].v[5]) / std::hypot(p[i + 2].v[4] - p[i].v[4], p[i + 2].v[5] - p[i].v[5]);
    return 1;
}

// the circle comes out of a closing card only as a drop on its neck, on the pill's middle line
void the_circle_leaves_a_closing_card_as_a_drop_on_its_middle_line() {
    const std::vector<Frame> f = frames(afterTheLargePlayer());
    size_t at60 = 0, born = 0, seen = 0;
    float mid = 0, corner = 0;
    for (size_t i = 1; i < f.size(); ++i) {
        const Frame& x = f[i];
        const Drawn d = drawn(x);
        if (!at60 && x.h <= 60) at60 = i;
        if (!born && x.split > 0) born = i;
        // the neck starts from a round end: the pill's corner gets there without a step that can be seen
        if (at60 && i > at60) corner = std::max(corner, std::fabs(cornerAt(x, -1) - cornerAt(f[i - 1], -1)));
        if (x.h > 40 && x.h <= 45) CHECK(follows(x, f[i - 1], 1.5f) && follows(f[i - 1], x, 1.5f));   // the drop is born without a step
        if (!d.there) continue;
        if (!seen) seen = i, corner = std::max(corner, std::fabs(cornerAt(x, 1) - cornerAt(f[i - 1], 1)));
        else mid = std::max(mid, std::fabs(d.mid - drawn(f[i - 1]).mid));
        NEAR(d.mid, x.top + x.h / 2, .01);   // one middle line at every height
        NEAR(d.high, 36.7, .01);             // and one size: it does not grow out of the card
        NEAR(d.right - d.left, 36.7 * x.stretch, .01);
        if (d.left < x.left + x.w && x.torn < .5f) CHECK(d.waist > 0);   // never laid over the pill: on its neck
        if (x.h >= 38.7f && x.h <= 45) CHECK(handle(x) > .2f);           // and it starts out of the larger end without a corner
    }
    CHECK(seen != 0);
    AT_MOST(mid, .7f, "after the large player");
    AT_MOST(corner, .7f, "after the large player");
    CHECK(born && f[born].h <= 45);
    AT_MOST(static_cast<double>(born - at60), 10, "frames after the pill is 60 high");   // some 80 ms later than it was
}

// and beside a card that opens it stays on the line it had beside the pill
void the_circle_stays_on_its_line_beside_an_opening_card() {
    int seen = 0;
    for (const Frame& x : frames(theLargePlayerOpens())) {
        const Drawn d = drawn(x);
        if (!d.there) continue;
        ++seen;
        NEAR(d.mid, x.top + std::min(x.h, 36.7f) / 2, .01);
    }
    CHECK(seen > 5);
}

void reduced_motion_has_short_fades_no_spring_and_no_blur() {
    Sim s;
    s.logic.reducedMotion(true);
    s.play();
    s.tell({session("a", Working, 0)});
    s.to(2);
    NEAR(s.f.split, 1, 0);
    s.point(-90, 29);
    s.to(2.25);
    s.to(2.26);
    NEAR(s.f.w, 408, 0);
    NEAR(s.f.h, 200.5, .001);
    s.to(2.31);
    NEAR(s.f.largeMusic.opacity, .5, .02);
    for (const Layer& l : {s.f.largeMusic, s.f.slimMusic, s.f.shared}) NEAR(l.blur, 0, 0);
    NEAR(s.f.stretch, 1, 0);
    s.to(2.5);
    NEAR(s.f.largeMusic.opacity, 1, 0);
}

// ---------------------------------------------------------------- wave and clocks

const float Outline[6] = {.63f, .38f, .81f, .58f, .47f, .16f};

// play for a while with the same sound at every frame
void sound(Sim& s, float level, double seconds) {
    const float v[6] = {level, level, level, level, level, level};
    for (const double end = s.t + seconds; s.t < end - 1e-9;) {
        s.logic.levels(v);
        s.f = s.logic.step(s.t = std::fmin(end, s.t + 1.0 / 60));
    }
}

void bars_follow_the_levels_rising_twice_as_fast_as_they_fall() {
    Sim s = playing();
    sound(s, 0, 2);
    for (float b : s.f.bars) NEAR(b, 0, .001);
    sound(s, 1, .05);
    for (float b : s.f.bars) NEAR(b, .3, .01);  // at most 108 DIP/s on an 18 DIP bar
    sound(s, 1, 2);
    for (float b : s.f.bars) NEAR(b, 1, .001);
    sound(s, 0, .05);
    for (float b : s.f.bars) NEAR(b, .85, .01);  // and 54 DIP/s down
    sound(s, .5f, 2);
    for (float b : s.f.bars) NEAR(b, .5, .001);
}

void without_levels_the_wave_moves_calmly_and_no_two_bars_in_step() {
    Sim s = playing();
    sound(s, 1, 1);
    s.wait(.3);
    NEAR(s.f.bars[5], 1, .001);  // still the last sound heard
    s.wait(2);
    float low[6], high[6], sum[6] = {}, last[6];
    int apart[6][6] = {}, n = 0;
    for (int i = 0; i < 6; ++i) low[i] = 1, high[i] = 0, last[i] = s.f.bars[i];
    for (; n < 200; ++n) {
        s.wait(.1);
        for (int i = 0; i < 6; ++i) {
            low[i] = std::fmin(low[i], s.f.bars[i]);
            high[i] = std::fmax(high[i], s.f.bars[i]);
            sum[i] += s.f.bars[i];
            for (int j = 0; j < 6; ++j) apart[i][j] += (s.f.bars[i] > last[i]) != (s.f.bars[j] > last[j]);
        }
        for (int i = 0; i < 6; ++i) last[i] = s.f.bars[i];
    }
    for (int i = 0; i < 6; ++i) {
        CHECK(high[i] - low[i] > .2f * Outline[i] && high[i] <= 1 && low[i] > 0);
        NEAR(sum[i] / n, .75 * Outline[i], .15 * Outline[i]);  // the iPhone's outline
        for (int j = i + 1; j < 6; ++j) CHECK(apart[i][j] > n / 10);
    }
}

void the_wave_flattens_in_350_ms_and_returns_after_a_wait() {
    Sim s = playing();
    NEAR(s.f.amp, 1, 0);
    NEAR(s.f.paused, 0, 0);
    const double p = s.t;
    s.pause();
    s.to(p + .1);
    NEAR(s.f.paused, .5, .01);
    s.to(p + .175);
    NEAR(s.f.amp, .5, .02);
    s.to(p + .36);
    NEAR(s.f.amp, 0, 0);
    NEAR(s.f.paused, 1, 0);
    s.to(p + 1);
    s.play();
    s.to(p + 1.25);
    NEAR(s.f.amp, 0, .03);
    s.to(p + 1.36);
    NEAR(s.f.amp, .5, .05);
    s.to(p + 1.49);
    NEAR(s.f.amp, 1, 0);
}

// as in the mockup, no music at all draws like paused music: dots and a dimmed cover
void music_that_starts_or_stops_from_nothing_grows_from_dots_and_flattens_again() {
    Sim s;
    s.to(1);
    NEAR(s.f.amp, 0, 0);
    NEAR(s.f.paused, 1, 0);
    s.play();
    s.to(1.11);
    NEAR(s.f.amp, .5, .02);  // no wait: that is only for a resume
    NEAR(s.f.paused, .45, .02);
    s.to(2);
    NEAR(s.f.amp, 1, 0);
    s.logic.music(Music::None, false, s.t);
    s.f = s.logic.step(s.t);
    CHECK(s.logic.nextWake(s.t) == 0);
    s.to(2.05);
    CHECK(s.f.amp < .9f && s.f.shared.opacity > 0);  // flattening while the wave is still to be seen
    s.to(2.175);
    NEAR(s.f.amp, .5, .02);
    CHECK(s.f.w == 193);  // the pill stays, with the time
    s.to(2.36);
    NEAR(s.f.amp, 0, 0);
    NEAR(s.f.paused, 1, 0);
}

void position_runs_while_playing() {
    Sim s = playing();
    s.logic.track(10, 100, s.t);
    s.wait(5);
    NEAR(s.f.pos, 15, 1e-6);
    NEAR(s.f.dur, 100, 0);
    NEAR(s.f.now, s.t, 0);
    s.pause();
    s.wait(5);
    NEAR(s.f.pos, 15, 1e-6);
    s.play();
    s.wait(1);
    NEAR(s.f.pos, 16, 1e-6);
    s.wait(1000);
    NEAR(s.f.pos, 100, 0);
}

void the_title_clock_starts_with_the_large_look_and_with_a_new_song() {
    Sim s = playing();
    NEAR(s.f.marquee, 0, 0);
    s.point(-70, 29);
    s.to(s.t + .25);
    const double opened = s.t;
    s.to(opened + 3);
    NEAR(s.f.marquee, 3, .001);
    s.logic.newSong(s.t);
    s.wait(1);
    NEAR(s.f.marquee, 1, .001);
}

void the_small_animations_have_their_own_clocks() {
    Sim s = playing();
    CHECK(s.f.glyph >= 9 && s.f.lineAge >= 9 && s.f.spark >= .9f);
    s.pause();
    s.wait(.2);
    NEAR(s.f.glyph, .2, .001);
    s.play();
    s.wait(.1);
    NEAR(s.f.glyph, .1, .001);
    s.logic.line(s.t);
    s.wait(.15);
    NEAR(s.f.lineAge, .15, .001);

    Sim r;
    r.logic.reducedMotion(true);
    r.play();
    r.pause();
    r.logic.line(r.t);
    r.wait(.05);
    CHECK(r.f.glyph >= 9 && r.f.lineAge >= 9);
}

// ---------------------------------------------------------------- sleep

void at_rest_it_sleeps_for_ever() {
    Sim s;
    s.to(1);  // the pill's words are there
    CHECK(s.logic.nextWake(1) == INFINITY);
    s.logic.reducedMotion(true);  // else what is blue pulsates: see at the end
    s.tell({session("a", Working, 0)});
    s.to(5);
    CHECK(s.logic.nextWake(5) == INFINITY);
}

void while_something_moves_it_wakes_at_once_and_for_the_wave_alone_30_times_a_second() {
    Sim s;
    s.play();
    CHECK(s.logic.nextWake(s.t) == 0);
    s.to(3);
    NEAR(s.logic.nextWake(3), 3 + 1.0 / 30, 1e-9);
    s.logic.line(3);
    CHECK(s.logic.nextWake(3) == 0);

    // no wave to see: Claude in front, a lyric pill, full screen
    Sim c = busy();
    c.tell({session("a", Needs, c.t)});
    c.wait(2);
    NEAR(c.logic.nextWake(c.t), 5 + 5, 1e-9);  // the next spark, before the takeover ends
    Sim l = wideLyrics(false);
    l.wait(3);
    CHECK(l.logic.nextWake(l.t) == INFINITY);
    l.logic.fullScreen(true, l.t);
    l.wait(3);
    CHECK(l.logic.nextWake(l.t) == INFINITY);
}

void it_wakes_exactly_for_the_timers() {
    Sim s = playing();
    s.pause();
    s.wait(3);
    NEAR(s.logic.nextWake(s.t), 32, 1e-9);

    Sim f;
    f.logic.fullScreen(true, 0);
    f.to(1);
    f.tell({session("a", Needs, 1)});
    CHECK(f.logic.nextWake(1) == 0);
    f.to(3);
    NEAR(f.logic.nextWake(3), 6, 1e-9);

    Sim p;
    p.logic.fullScreen(true, 0);  // the line
    p.point(0, 5);
    p.wait(2);
    CHECK(p.logic.nextWake(p.t) == INFINITY);
    p.gone();
    NEAR(p.logic.nextWake(p.t), p.t + .3, 1e-9);
}

void the_large_claude_look_wakes_each_second_for_its_times() {
    Sim s;
    s.logic.reducedMotion(true);  // else the blue's pulse wakes it more often: see at the end
    s.tell({session("a", Working, .25)});
    s.to(3);
    s.openOn(-100, 29);
    CHECK(s.f.look == Look::Large);
    s.to(7.5);
    NEAR(s.logic.nextWake(7.5), 8.25, 1e-9);
}

void a_long_title_wakes_when_it_starts_to_scroll() {
    Sim s = playing();
    Metrics m;
    m.title = 400;
    s.logic.metrics(m);
    s.pause();
    s.point(-70, 29);
    s.to(s.t + .25);
    const double opened = s.t;
    s.to(opened + 2);
    NEAR(s.logic.nextWake(s.t), opened + 2.8, 1e-9);
    s.to(opened + 2.9);
    CHECK(s.logic.nextWake(s.t) == 0);
}

// ---------------------------------------------------------------- sweeps and random runs

// job(0) .. job(count - 1) on every core; the two big tests have to fit in seconds
template <class Job> void inParallel(int count, Job job) {
    std::atomic<int> next = 0;
    std::vector<std::thread> threads;
    for (unsigned i = 0; i < std::max(1u, std::thread::hardware_concurrency()); ++i)
        threads.emplace_back([&] { for (int k; (k = next++) < count;) job(k); });
    for (auto& t : threads) t.join();
}

// The mockup's two lyrics-mode faults: a still pointer, anywhere in or around the island, must not make it flap.
void a_still_pointer_never_flaps_in_lyrics_mode() {
    for (bool circle : {false, true}) {
        Sim resting = wideLyrics(circle);
        resting.to(4);
        Sim open = resting;
        open.openOn(-100, 29);
        CHECK(open.f.look == Look::Large);
        Sim closing = open;
        closing.point(0, 320);
        closing.wait(.4);
        CHECK(closing.f.look == Look::Slim && closing.f.h > 60);

        std::atomic<int> flapping = 0, closedWhileResting = 0;
        const Sim* starts[] = {&resting, &open, &closing};
        inParallel(3 * 131, [&](int column) {
                const int from = column / 131, x = -260 + 4 * (column % 131);
                for (int y = 0; y <= 300; y += 4) {
                    Sim s = *starts[from];
                    Look was = s.f.look;
                    int opens = 0, closes = 0;
                    s.logic.pointer(static_cast<float>(x), static_cast<float>(y), s.t);
                    for (int i = 0; i <= 100; ++i) {
                        const Look is = s.logic.step(s.t + i * .05).look;
                        opens += is == Look::Large && was != Look::Large;
                        closes += is != Look::Large && was == Look::Large;
                        was = is;
                    }
                    flapping += opens > 1 || closes > 1;
                    // what a still pointer opened from the pill, the same still pointer keeps open
                    if (from == 0) closedWhileResting += closes;
                }
        });
        NEAR(flapping, 0, 0);
        NEAR(closedWhileResting, 0, 0);
    }
}

struct Random {
    unsigned long long x;
    unsigned next() { x ^= x << 13; x ^= x >> 7; x ^= x << 17; return static_cast<unsigned>(x >> 16); }
    int below(int n) { return static_cast<int>(next() % static_cast<unsigned>(n)); }
    float between(float a, float b) { return a + (b - a) * (next() % 100000) / 100000.f; }
};

// everything the renderer draws from, in the order of the speeds below
void numbers(const Frame& f, float (&v)[26]) {
    const float all[] = {f.w, f.h, f.left, f.top, f.rTop, f.rBottom,  f.split, f.p, f.lm, f.ly,
                         f.largeMusic.opacity, f.largeClaude.opacity, f.slimMusic.opacity, f.slimClaude.opacity, f.slimNone.opacity, f.shared.opacity, f.circleCover,
                         f.amp, f.paused, f.stretch, f.largeMusic.blur, f.slimMusic.blur, f.slimNote.opacity, f.largeNote.opacity, f.dot, f.slimVoice.opacity};
    std::copy(all, all + 26, v);
}
// the fastest each may change, per second (the large layer unblurs 7 DIP in 70 ms, and goes back 2.5 times as fast)
const float Speed[26] = {6000, 6000, 6000, 1000, 2000, 2000,  25, 25, 25, 25,  30, 30, 15, 15, 15, 15, 15,  5, 6, 4, 260, 80,  15, 30, 10, 15};

// 7-nine.md, section 7.2, from wherever a run is: with a paused song, Claude at work and one lasting note, after some
// clicks on the circle and some waiting, three more clicks bring each of the three into the pill. True: they did.
bool goesRound(Logic logic, std::vector<Session> list, double t, unsigned arrived, unsigned messages, Dictation::News said, Random& r) {
    const bool meeting = r.below(2) != 0;
    Frame f;
    const auto wait = [&](double seconds) {
        for (const double end = t + seconds; t < end;) f = logic.step(t += .05);
    };
    logic.pointerGone(t);
    said.state = Dictating::No;   // the wave is over: its circle swaps nothing
    logic.dictation(said, t);
    logic.call({}, t);
    logic.fullScreen(false, t);
    logic.pointer(0, 5, t);   // and a running call may have been scrolled away: down on the line brings the island back
    logic.wheel(-120, t += .5);
    logic.pointerGone(t);
    logic.music(Music::Paused, true, t);
    if (list.empty()) list = {session("a", Working, t)};
    for (Session& s : list)
        if (s.state != Working) s.state = Working, s.since = t;
    logic.sessions(list, t);
    logic.chat(messages, false, t);
    logic.shot(arrived, false, t);
    if (meeting) logic.timer(0, t), logic.meeting("round", t + 500, 0, t);
    else logic.meeting("", 0, 0, t), logic.timer(900, t);
    wait(10);   // a short note has lapsed, a card has closed
    // a click on the circle, and the mouse leaves it again or stays where it is
    const auto click = [&] {
        if (f.split < .99f) return false;
        const float x = circleX(f);
        logic.pointer(x, 29, t);
        wait(.05);
        logic.press(x, 29, t);
        logic.release(x, 29, t);
        if (r.below(2)) logic.pointerGone(t);
        wait(1.5);
        return true;
    };
    for (int i = r.below(5); i > 0; --i) {
        if (!click()) return false;
        if (r.below(8) == 0) logic.pointerGone(t), wait(35);   // the paused song's claim runs out
    }
    bool note = false, song = false, claude = false;
    for (int i = 0; i < 3; ++i) {
        if (!click()) return false;
        note |= f.front == Front::Note && f.note == (meeting ? NoteKind::Meeting : NoteKind::Timer);
        song |= f.front == Front::Music;
        claude |= f.front == Front::Claude;
    }
    return note && song && claude;
}

// 13-scroll.md, from wherever a run is: a turn up beside the island that puts it into the line, turned down from the same
// spot, leaves it as one that was never turned. 0: this turn hid nothing; 1: it came back; -1: it did not.
int turnedThereAndBack(Logic logic, double t, Random& r) {
    logic.pointer(r.between(-300, 300), r.between(0, 120), t);
    if (logic.onShape() || logic.step(t).look == Look::Strip) return 0;
    Logic untouched = logic;
    const bool pad = r.below(2) != 0;
    if (logic.step(t += .5).look == Look::Strip) return 0;   // it was on its way to the line anyway
    logic.wheel(120, t, pad);
    if (logic.step(t).look != Look::Strip) return 0;
    logic.wheel(-120, t += .5, pad);
    Look looks[2];
    int i = 0;
    for (Logic* one : {&logic, &untouched}) {
        one->pointerGone(t);
        for (double at = t; at < t + 40; at += .05) looks[i] = one->step(at).look;
        ++i;
    }
    return looks[0] == looks[1] ? 1 : -1;
}

void random_events_for_10_minutes_under_200_seeds() {
    std::atomic<int> nan = 0, size = 0, asleep = 0, jumps = 0, teleports = 0, finished = 0, lit = 0, wronglyLit = 0, noted = 0;
    std::atomic<int> hid = 0, stayed = 0;   // turns beside the island that hid it; and from there did not bring it back
    std::atomic<int> opened = 0, answered = 0, another = 0, beside = 0, rounds = 0, unreached = 0;
    std::atomic<int> uncalled = 0, carded = 0, picked = 0;   // a call that did not have the island; its card seen; answered
    std::atomic<int> talked = 0;                             // clicks on a running call's card
    // while there is a dictation its wave is seen, on the pill or the circle, unless a card is open or a call rings
    std::atomic<int> unwaved = 0, waved = 0, circled = 0, ended = 0, troubled = 0;
    std::atomic<int> wrotein = 0, grown = 0;                 // frames of WhatsApp's pill, and of a large one of it
    inParallel(200, [&](int index) {
        const unsigned seed = index + 1;
        Random r{seed * 2654435761ull + 1};
        Logic logic;
        Dictation::News said;   // the dictation as last told
        Frame f = logic.step(0);
        std::vector<Session> list;
        double t = 0, event = 0;
        float x = 0, y = 0;
        float px = 0, py = 0;     // where the logic last heard of the pointer
        bool reduced = false, gone = false;
        int lines = 0;                       // of the text on Claude's card, as last measured
        std::string under;                   // the conversation under the button as it was last pressed
        unsigned asked = 0;                  // and the request on the card then
        unsigned ringing = 0, calls = 0, done = 0;   // the call as last told, how many there were, the last one clicked
        auto stage = CallStage::Rings;
        double began = 0;
        double off = INFINITY;    // since when the lit button is not one a click would press

        // the lit button is none, or one a click would press now, but for .15 s; while one is held it is that one
        const auto lights = [&](const Frame& a, double at) {
            lit += a.lit != Control::None;
            wronglyLit += gone && a.lit != Control::None;
            wronglyLit += a.pressed != Control::None && a.lit != Control::None && a.lit != a.pressed;
            bool wrong = a.lit != Control::None && a.pressed == Control::None;
            if (wrong) {
                Logic probe = logic;
                probe.press(px, py, at);
                wrong = probe.step(at).pressed != a.lit || (a.lit == Control::Mode && !a.hasLyrics);
            }
            off = wrong ? std::min(off, at) : INFINITY;
            wronglyLit += at >= off + .15;
        };

        unsigned arrived = 0, messages = 0;
        Random aside{seed * 97531ull + 1};   // for goesRound, so that the run itself is what it was
        Random turns{seed * 7919ull + 1};    // the wheel, on the island and beside it

        // What was pressed on: a click that comes of this press may only be for that
        const auto down = [&](float px_, float py_, double at) {
            logic.press(px_, py_, at);
            const Frame held = logic.step(at);
            px = px_, py = py_, gone = false;   // the logic has the pointer there now
            lights(held, at);     // looked at too: a press lights its button anew, and the .15 s count from there
            const Control c = held.pressed;
            const auto shown = logic.shown();
            const size_t i = c >= Control::Open && c <= Control::Row3 ? static_cast<size_t>(c) - static_cast<size_t>(Control::Open) : 0;
            under = i < shown.size() ? shown[i].id : std::string();
            asked = shown.empty() ? 0 : shown[0].request;
        };

        const auto look = [&](const Frame& a) {
            noted += a.front == Front::Note;
            const bool dictating = said.state != Dictating::No;
            waved += a.front == Front::Voice;
            circled += a.sign == Sign::Voice && a.split > .99f;
            troubled += a.front == Front::Note && a.note == NoteKind::Trouble;
            unwaved += !dictating && a.front == Front::Voice;
            unwaved += dictating && a.look != Look::Large && !(ringing != 0 && stage == CallStage::Rings) &&
                       a.front != Front::Voice && a.sign != Sign::Voice;
            for (float n : a.voice) nan += !std::isfinite(n) || n < 0 || n > 1;
            wrotein += a.front == Front::Chat;
            grown += a.front == Front::Chat && a.look == Look::Large;
            // while a call rings it has the island, unless a button was held as it came
            const bool called = a.front == Front::Note && a.note == NoteKind::Call;
            carded += called && a.look == Look::Large;
            uncalled += ringing != 0 && ringing != done && stage == CallStage::Rings && a.pressed == Control::None && !called;
            beside += a.front == Front::Note && a.split > .99f;
            float v[26];
            numbers(a, v);
            for (float n : v) nan += !std::isfinite(n);
            for (float n : a.bars) nan += !std::isfinite(n) || n < -.001f || n > 1.001f;
            size += !(a.w >= 0 && a.w <= 500 && a.h >= 0 && a.h <= 500 && std::abs(a.left) <= 500);
        };
        const auto apart = [](const Frame& a, const Frame& b, float seconds, float slack) {
            float u[26], v[26];
            numbers(a, u);
            numbers(b, v);
            for (int i = 0; i < 26; ++i)
                if (std::abs(u[i] - v[i]) > Speed[i] * seconds + slack) return true;
            for (int i = 0; i < 6; ++i)
                if (std::abs(a.bars[i] - b.bars[i]) > 7 * seconds + slack) return true;
            for (int i = 0; i < kVoice; ++i)
                if (std::abs(a.voice[i] - b.voice[i]) > 7 * seconds + slack) return true;
            return false;
        };

        while (t < 600) {
            const double wake = logic.nextWake(t);
            const double frame = 1.0 / (60 << r.below(3));
            double to = wake == 0 || wake <= t ? t + frame : wake;
            if (wake > t) {
                // asleep means that nothing on screen changes until then (the wave has its own 30 a second)
                Logic probe = logic;
                const double until = std::min(wake, t + 2) - 1e-6;
                const Frame& then = probe.step(until);
                const bool wave = wake <= t + 1.0 / 30 + 1e-9;
                float u[26], v[26];
                numbers(f, u);
                numbers(then, v);
                for (int i = 0; i < 26; ++i) asleep += std::abs(u[i] - v[i]) > 1e-4f;
                // a note's words: the timer's seconds and the meeting's minutes, where one is seen
                const auto seen = [&](NoteKind note, Sign sign) {
                    return then.look != Look::Strip && ((then.front == Front::Note && then.note == note) || (then.split > 0 && then.sign == sign));
                };
                asleep += seen(NoteKind::Timer, Sign::Timer) && (then.timerLeft != f.timerLeft || then.timerEnded != f.timerEnded);
                asleep += seen(NoteKind::Meeting, Sign::Meeting) && then.meetingIn != f.meetingIn;
                // a running call's time, on its pill and its card
                asleep += then.look != Look::Strip && then.front == Front::Note && then.note == NoteKind::Call && then.callTime != f.callTime;
                asleep += then.note != f.note || then.sign != f.sign;
                for (int i = 0; i < 6 && !wave; ++i) asleep += std::abs(f.bars[i] - then.bars[i]) > 1e-4f;
                for (int i = 0; i < kVoice && !wave; ++i) asleep += std::abs(f.voice[i] - then.voice[i]) > 1e-4f;
                asleep += then.look != f.look || then.front != f.front || then.lit != f.lit;
            }
            if (to < event) {
                const Frame next = logic.step(to);
                if (!reduced && to - t <= .05) jumps += apart(f, next, static_cast<float>(to - t), .6f);
                f = next;
                t = to;
                look(f);
                lights(f, t);
                continue;
            }

            t = event;
            if (r.below(100) == 0) t += r.between(5, 90);   // the PC slept or the loop stood still: a timer runs out unseen
            event = t + (r.below(40) == 0 ? r.between(5, 45) : r.between(.01f, .7f));
            const Frame before = logic.step(t);
            lights(before, t);   // every step is looked at: the button can be a right one again between two frames
            bool toggledReduced = false;
            switch (r.below(24)) {
                case 0: logic.music(static_cast<Music>(r.below(3)), r.below(3) != 0, t); break;
                case 1: logic.track(r.between(0, 300), r.between(0, 300), t); break;
                case 2: r.below(2) ? logic.newSong(t) : logic.line(t); break;
                case 3: case 4: {
                    std::vector<Session> next;
                    for (const char* id : {"a", "b", "c", "d", "e", "f", "g"}) {
                        if (r.below(3)) continue;
                        const auto old = std::find_if(list.begin(), list.end(), [&](const Session& s) { return s.id == id; });
                        Session s = old != list.end() && r.below(2) ? *old : session(id, static_cast<ClaudeState>(r.below(3)), t);
                        if (r.below(3) == 0) s.request = r.below(4), s.canAllow = r.below(3) != 0;   // one it keeps, or another
                        next.push_back(s);
                    }
                    logic.sessions(list = next, t);
                    break;
                }
                case 5: {
                    Metrics m;
                    m.title = r.between(0, 600);
                    m.widestLine = r.between(0, 600);
                    m.claudeSlim = r.between(230, 407);   // 407: with the widest limits
                    m.chatSlim = r.between(kChatPill, kChatPillMost);
                    m.claudeLines = lines = r.below(10);
                    m.claudeLimit = r.below(4) == 0;
                    m.claudeLarge = r.below(2) ? r.between(120, 420) : claudeHeight(std::min(lines, 8), r.below(3), true);
                    logic.metrics(m);
                    break;
                }
                case 6:
                    if (r.below(4) == 0) logic.fullScreen(r.below(2) != 0, t);
                    else logic.mode(r.below(2) != 0);
                    break;
                case 7:
                    if (r.below(6) == 0) logic.reducedMotion(reduced = !reduced), toggledReduced = true;
                    break;
                case 8: {
                    float v[6];
                    for (float& n : v) n = r.below(50) == 0 ? NAN : r.between(-.2f, 1.2f);
                    logic.levels(v);
                    break;
                }
                case 9: case 10: case 11:  // the pointer: anywhere, or on one of the places where controls are
                    // on Claude's open card, most often where Deny, Allow, the arrow and the rows are
                    if (f.front == Front::Note && f.note == NoteKind::Call && f.look == Look::Large && r.below(8))   // most often on its buttons
                        x = (r.below(4) == 0 ? r.between(20, 270) : r.below(2) ? kNoteMain : kNoteStop) - 204 + r.below(2), y = 11.3f + kNoteCard / 2;
                    else if (f.look == Look::Large && f.front == Front::Claude && r.below(8)) {
                        // a finished one's OK and Open are under its 3 lines at most
                        const auto list_ = logic.shown();
                        const float top = 11.3f + claudeRows(std::min(lines, !list_.empty() && list_[0].state == Done ? 3 : 8));
                        const float at[][2] = {{-92, top + 22}, {92, top + 22}, {158, 52.8f}, {0, top + 71}, {0, top + 15}};
                        const int i = r.below(5);
                        x = at[i][0] + r.below(2), y = at[i][1];
                    } else if (r.below(3) == 0) x = r.between(-20, 20), y = 29;   // on the pill: resting there opens the card
                    else if (r.below(2)) x = r.between(-260, 260), y = r.between(0, 300);
                    else {
                        const float xs[] = {-100, -70, -40, 0, 40, 100, 160.8f, 158},
                                    ys[] = {5, 29.65f, 52.8f, 120, 168.7f, 219.7f, 11.3f + claudeRows(std::min(lines, 8)) + 22};
                        x = xs[r.below(8)], y = ys[r.below(7)];
                    }
                    logic.pointer(px = x, py = y, t);
                    gone = false;
                    break;
                case 12: logic.pointerGone(t), gone = true; break;
                case 13: down(px = x, py = y, t), gone = false; break;
                case 14: case 15:
                    // a finished one is opened by its card alone: most releases while that is up are a click on its Open
                    if (f.look == Look::Large && f.front == Front::Claude && !logic.shown().empty() && logic.shown()[0].state == Done &&
                        r.below(4))
                        x = 92, y = 11.3f + claudeRows(std::min(lines, 3)) + 22, logic.pointer(px = x, py = y, t), down(x, y, t), gone = false;
                    else if (r.below(2)) down(x, y, t), gone = false;
                    logic.release(px = r.below(8) ? x : x + 30, py = y, t);
                    for (const Action& a : logic.actions()) {
                        if (a.kind == Action::OpenSession) ++opened, another += a.session != under;
                        if (a.kind == Action::Allow || a.kind == Action::Deny) ++answered, another += a.request != asked;
                        if (a.kind == Action::Accept || a.kind == Action::Decline) ++picked, another += a.request != ringing, done = a.request;
                        if (a.kind == Action::HangUp || a.kind == Action::Mute || a.kind == Action::ShowCall) ++talked, another += a.request != ringing;
                        ended += a.kind == Action::Finish;
                    }
                    break;
                case 16: logic.notice(r.below(2) ? NoteKind::Power : NoteKind::Headphones, r.between(1, 8), t); break;
                case 17: logic.timer(r.below(3) ? r.between(1, 90) : 0, t); break;
                case 18:
                    if (r.below(2)) logic.shot(arrived += r.below(2), r.below(4) != 0, t);
                    else logic.meeting(r.below(4) ? std::to_string(r.below(3)) : "", t + r.between(-400, 700), 0, t);
                    break;
                case 19: logic.device(r.below(2) != 0, r.below(3) == 0, t); break;
                case 20: logic.chat(messages += r.below(2), r.below(3) != 0, t, r.below(2) ? L"Marin Vale" : L"Ada Brook"); break;
                case 21: {   // a call rings, goes on, is followed by another or stops; sometimes it is scrolled away or back
                    Call c;
                    c.id = ringing = r.below(4) ? 0 : ringing != 0 && r.below(2) ? ringing : ++calls;
                    c.stage = stage = static_cast<CallStage>(r.below(4));
                    if (r.below(3) == 0) began = std::floor(t);
                    c.since = began, c.until = t;
                    c.muted = r.below(2) != 0;
                    logic.call(c, t);
                    if (ringing != 0 && f.front == Front::Note && f.note == NoteKind::Call && r.below(2))   // the wheel on its card
                        logic.wheel(r.below(2) ? 120 : -120, t);
                    break;
                }
                case 22:   // a dictation begins, is written, ends, or goes wrong
                    said.state = r.below(4) ? Dictating::No : static_cast<Dictating>(1 + r.below(2));
                    if (r.below(6) == 0) ++said.troubles, said.trouble = static_cast<Trouble>(1 + r.below(6));
                    said.choosing = r.below(20) == 0;
                    logic.dictation(said, t);
                    break;
                case 23: logic.voice(r.below(20) == 0 ? NAN : r.between(-.2f, 1.2f)); break;
            }
            f = logic.step(t);
            look(f);
            lights(f, t);
            if (!reduced && !toggledReduced) teleports += apart(before, f, 0, 1e-4f);  // an event alone moves nothing
            if (turns.below(40) == 0) {
                const int did = turnedThereAndBack(logic, t, turns);
                hid += did != 0, stayed += did < 0;
            }
            if (aside.below(40) == 0) ++rounds, unreached += !goesRound(logic, list, t, arrived, messages, said, aside);
        }
        finished += t >= 600;
    });
    NEAR(finished, 200, 0);
    NEAR(nan, 0, 0);
    NEAR(size, 0, 0);
    NEAR(asleep, 0, 0);
    NEAR(jumps, 0, 0);
    NEAR(teleports, 0, 0);
    NEAR(wronglyLit, 0, 0);
    NEAR(another, 0, 0);
    NEAR(unreached, 0, 0);
    NEAR(uncalled, 0, 0);
    NEAR(unwaved, 0, 0);
    CHECK(waved > 1000);
    CHECK(circled > 1000);
    CHECK(troubled > 1000);
    CHECK(ended > 0);
    NEAR(grown, 0, 0);
    CHECK(wrotein > 10000);
    CHECK(carded > 10000);
    CHECK(picked > 0);
    CHECK(talked > 0);
    CHECK(rounds > 1000);
    CHECK(lit > 10000);  // or the runs prove little
    CHECK(noted > 10000);
    CHECK(beside > 1000);
    CHECK(opened > 100);
    CHECK(answered > 0);
    CHECK(hid > 100);
    NEAR(stayed, 0, 0);
    std::printf("random run: %d conversations opened, %d requests answered, %d frames of a note beside a circle\n", opened.load(), answered.load(),
                beside.load());
    std::printf("random run: frames with the wave %d in the pill, %d on the circle, %d of a trouble's note; %d clicks on a wave\n", waved.load(),
                circled.load(), troubled.load(), ended.load());
}

// ---------------------------------------------------------------- found by reading the code

void the_controls_work_with_reduced_motion() {
    Sim s;
    s.logic.reducedMotion(true);
    s.play();
    s.to(2);
    CHECK(one(s.click(0, 29), Action::Toggle));
    s.openOn();
    CHECK(one(s.click(0, 168.7f), Action::Toggle));

    Sim c;
    c.logic.reducedMotion(true);
    c.tell({session("a", Working, 0)});
    c.to(2);
    c.openOn(-100, 29);
    CHECK(one(c.click(158, 52.8f), Action::OpenSession, "a"));
}

void switching_reduced_motion_does_not_blink_the_content() {
    Sim s = playing();
    for (bool on : {true, false}) {
        s.logic.reducedMotion(on);
        s.f = s.logic.step(s.t);
        NEAR(s.f.slimMusic.opacity, 1, 0);
        s.wait(.1);
        NEAR(s.f.slimMusic.opacity, 1, 0);
        NEAR(s.f.shared.opacity, 1, 0);
    }
}

void a_press_that_never_gets_its_release_does_not_block_opening() {
    Sim s = playing();
    s.point(0, 29);
    s.press(0, 29);
    s.gone();  // dragged off the window: no release arrives
    CHECK(s.f.pressed == Control::None);
    s.wait(1);
    s.point(-70, 29);
    s.wait(.3);
    CHECK(s.f.look == Look::Large);
}

void after_opening_a_session_the_island_leaves_even_under_a_still_pointer() {
    Sim s;
    s.logic.fullScreen(true, 0);
    s.tell({session("a", Working, 0)});
    s.point(0, 5);
    s.wait(2);
    CHECK(s.f.look == Look::Slim);  // out of the line: its middle opens nothing
    s.point(-100, 29);
    s.wait(2);
    CHECK(s.f.look == Look::Large);
    CHECK(one(s.click(158, 52.8f), Action::OpenSession, "a"));
    s.wait(1);
    CHECK(s.f.look == Look::Strip);
}

void a_takeover_is_not_lost_when_the_player_closes_in_the_same_instant() {
    double base = 100;  // a time where the spark ends exactly when the leave delay does
    while ((base + .9) != (base + .6) + .3) base += 1;
    Sim s;
    s.t = base - 5;
    s.play();
    s.tell({session("a", Working, 0)});
    s.to(base - 2);
    s.openOn(-100, 29);
    s.to(base);
    s.tell({session("a", Done, base)});
    s.to(base + .6);
    s.point(0, 300);
    s.to(base + 2);
    CHECK(s.f.front == Front::Claude);
}

// ---------------------------------------------------------------- right today, and a reviewer could break it unnoticed

void an_opened_session_that_works_again_shows_its_next_done() {
    Sim s = busy();
    s.tell({session("a", Done, 5)});
    s.to(8);
    CHECK(s.click(70, 29).empty());  // OK
    s.tell({session("a", Working, s.t)});
    s.tell({session("a", Done, s.t)});
    s.wait(1);
    CHECK(order(s.logic) == "a" && s.logic.shown()[0].state == Done);
}

void a_click_holds_nothing_open_once_the_pointer_itself_is_gone() {
    Sim s = wideLyrics(false);
    s.openOn(-100, 29);
    CHECK(one(s.click(163.4f, 91.3f), Action::ModeChanged));
    s.gone();
    s.wait(.31);
    CHECK(s.f.look == Look::Slim);
}

void full_screen_told_again_does_not_restart_the_spark() {
    Sim s = busy();
    s.logic.fullScreen(true, s.t);
    s.tell({session("a", Needs, 5)});
    s.to(9);
    s.logic.fullScreen(true, 9);
    s.f = s.logic.step(9);
    CHECK(s.f.spark >= .9f);
    SPARKS_AT(s, 10);
}

void a_song_that_expired_under_the_pointer_stays_a_second_longer() {
    Sim s = playing();
    s.pause();
    s.point(-70, 29);
    s.to(40);
    s.point(0, 300);  // the island counts as left at 40.3
    s.to(41.2);
    CHECK(s.f.look == Look::Slim && s.f.front == Front::Music);
    s.to(41.4);
    CHECK(s.f.look == Look::Slim && s.f.front == Front::None);
}

void a_takeover_that_ran_out_under_the_pointer_stays_300_ms_longer() {
    Sim s = busy();
    s.tell({session("a", Done, 5)});
    s.to(8);
    s.point(-70, 29);
    s.to(20);
    s.point(0, 300);  // left at 20.3
    s.to(20.55);
    CHECK(s.f.front == Front::Claude);
    s.to(20.65);
    CHECK(s.f.front == Front::Music);
}

void after_the_open_button_the_pill_does_not_open_again_before_the_pointer_left() {
    Sim s = busy(false);
    s.openOn(-100, 29);
    CHECK(one(s.click(158, 52.8f), Action::OpenSession, "a"));
    s.point(-90, 29);  // straight onto the closing pill
    s.wait(1);
    CHECK(s.f.look == Look::Slim);
}

void a_pill_held_down_does_not_open() {
    Sim s = playing();
    s.point(-70, 29);
    s.wait(.1);
    s.press(-70, 29);
    s.wait(3);
    CHECK(s.f.look == Look::Slim);
}

void a_circle_that_is_not_there_yet_cannot_be_clicked() {
    Sim s = playing();
    s.tell({session("a", Working, 0)});
    s.press(100.25f, 29.65f);  // where the circle will be
    s.release(100.25f, 29.65f);
    s.point(0, 300);
    s.wait(2);
    CHECK(s.f.front == Front::Music);
}

void opening_a_question_ends_its_takeover() {
    Sim s = busy();
    s.tell({session("a", Needs, 5)});
    s.to(8);
    CHECK(one(s.arrow(), Action::OpenSession, "a"));
    CHECK(s.f.front == Front::Music);
}

// ---------------------------------------------------------------- one click to a finished conversation

// its slim pill opens the card beside OK, and the card's Open goes to it
void one_click_goes_to_a_finished_conversation() {
    const auto finished = [](bool music = true) {
        Sim s = busy(music);
        s.tell({session("a", Done, s.t)});
        s.wait(3);
        return s;
    };
    for (const float x : {-135.f, -100.f, -40.f, 0.f, 90.f}) {  // the pill ends at 92.9: the logo, the name, the state
        Sim s = finished();
        CHECK(s.click(x, 29).empty());
        s.wait(2);
        CHECK(one(s.click(92, 116), Action::OpenSession, "a"));
        s.wait(5);
        CHECK(s.f.look == Look::Slim && s.f.front == Front::Music);  // the green is gone, the pill what it was
        CHECK(s.logic.shown().empty());
    }
    Sim circle = finished();
    CHECK(circle.click(118.75f, 29.65f).empty());  // the song's circle is still the swap

    Sim card = finished(false);  // on the card only Open goes there: the rest of the top part does nothing
    card.openOn(0, 29);
    for (const float x : {-190.f, -100.f, 0.f, 190.f}) CHECK(card.click(x, 52.8f).empty());
    CHECK(one(card.click(92, 116), Action::OpenSession, "a"));
    card.wait(5);
    CHECK(card.f.look != Look::Large);  // out of the way; with nothing else on, gone

    Sim twice = finished();  // opened while the next finish's spark still runs: that one is opened with it
    twice.tell({session("a", Done, 3), session("b", Working, 0)});
    twice.wait(3);
    twice.tell({session("a", Done, twice.t), session("b", Working, 0)});
    twice.wait(.3);
    CHECK(twice.click(70, 29).empty());  // OK
    twice.gone();
    twice.wait(3);
    CHECK(twice.f.front == Front::Music);

    Sim lit = finished(false);  // OK lights and is pressed, and resting on it opens nothing
    lit.point(70, 29);
    CHECK(lit.f.lit == Control::Ok);
    lit.wait(2);
    CHECK(lit.f.look == Look::Slim);
    lit.press(70, 29);
    CHECK(lit.f.pressed == Control::Ok);
    lit.release(0, 300);
    CHECK(lit.logic.actions().empty() && !lit.logic.shown().empty());  // ended elsewhere: nothing

    Sim rows = busy(false);  // the rows stay their own
    rows.tell({session("a", Done, rows.t), session("b", Working, 0)});
    rows.wait(3);
    rows.openOn(0, 29);
    CHECK(one(rows.click(0, 11.3f + 200 - 14 - 15), Action::OpenSession, "b"));

    for (const auto state : {Working, Needs}) {  // as before: the pill opens the card, the arrow goes to the session
        Sim s = busy(false);
        s.tell({session("a", state, s.t), session("b", Done, s.t)});
        s.wait(10);
        if (state == Working) s.tell({session("a", state, 5)}), s.wait(1);  // alone: with b it is b that is in front
        CHECK(s.click(-40, 29).empty());
        s.wait(2);
        CHECK(s.f.look == Look::Large && s.f.lit != Control::Open);
        CHECK(s.click(-100, 40).empty());
        CHECK(one(s.click(158, 52.8f), Action::OpenSession, "a"));
    }
}

// an opened one's green goes and the next finished one is under the same mouse: the second half of a double click is not for it
void a_double_click_opens_one_conversation() {
    Sim s = busy(false);
    s.tell({session("a", Done, 3), session("b", Done, 2), session("c", Done, 1)});
    s.wait(3);
    CHECK(s.click(70, 29).empty());  // OK
    CHECK(order(s.logic) == "bc");
    s.wait(.2);
    CHECK(s.click(70, 29).empty());
    CHECK(order(s.logic) == "bc");  // not cleared: it keeps its green
    s.wait(.5);
    CHECK(s.click(70, 29).empty());
    CHECK(order(s.logic) == "c");

    Sim card = busy(false);  // the same on the card, its rows and its top part
    card.tell({session("a", Done, 3), session("b", Done, 2), session("c", Done, 1)});
    card.wait(3);
    card.openOn(0, 29);
    CHECK(one(card.click(0, 11.3f + 200 - 14 - 45), Action::OpenSession, "b"));
    CHECK(card.click(0, 11.3f + 200 - 14 - 15).empty());  // the row that has moved there
    CHECK(card.click(92, 116).empty());  // Open
    CHECK(card.f.look == Look::Large);  // and it has done nothing else either
    card.wait(.5);
    CHECK(one(card.click(92, 116), Action::OpenSession, "a"));
}

// ---------------------------------------------------------------- what the owner clicks stays

// the circle beside Claude's pill is the song's, the one beside the player's is Claude's
constexpr float SongCircle = 118.75f, ClaudeCircle = 100.25f;

// the slim pill with `front` as the main thing and the other one in the circle
bool pillOf(const Frame& f, Front front) { return f.look == Look::Slim && f.front == front && f.split > .99f; }

// the song paused long ago, Claude at work, and the owner clicked the song's circle and left
Sim chosen() {
    Sim s = busy();
    s.pause();
    s.to(40);
    s.click(SongCircle, 29.65f);
    s.point(0, 300);
    s.wait(3);
    return s;
}

void music_picked_with_the_circle_stays() {
    Sim s = chosen();
    CHECK(pillOf(s.f, Front::Music));  // the mouse has left
    s.wait(3600);
    CHECK(pillOf(s.f, Front::Music));  // paused for an hour
    s.play();
    s.wait(2);
    CHECK(pillOf(s.f, Front::Music));
    s.pause();
    s.wait(40);
    CHECK(pillOf(s.f, Front::Music));  // played and paused again
    s.logic.newSong(s.t);
    s.wait(2);
    CHECK(pillOf(s.f, Front::Music));
    const Session second = session("b", Working, s.t);
    s.tell({session("a", Working, 0), second});  // a session starts
    s.wait(2);
    CHECK(pillOf(s.f, Front::Music));
    s.tell({session("a", Working, 0), second});  // goes on working
    s.wait(2);
    CHECK(pillOf(s.f, Front::Music));
    s.tell({second});  // ends while another remains
    s.wait(2);
    CHECK(pillOf(s.f, Front::Music));
}

void the_choice_ends_with_claudes_circle_or_no_song_and_not_with_the_last_session() {
    Sim circle = chosen();
    circle.click(ClaudeCircle, 29.65f);
    circle.point(0, 300);
    circle.wait(3);
    CHECK(pillOf(circle.f, Front::Claude));
    circle.play();
    circle.wait(2);
    circle.pause();
    circle.wait(40);
    CHECK(pillOf(circle.f, Front::Claude));  // the usual rules: a paused song makes way after 30 s

    Sim song = chosen();
    song.logic.music(Music::None, false, song.t);
    song.wait(2);
    song.pause();  // a song again
    song.wait(2);
    CHECK(pillOf(song.f, Front::Claude));

    Sim none = chosen();  // Esc in Claude takes an idle session off the list for a while
    none.tell({});
    none.wait(2);
    CHECK(none.f.look == Look::Slim && none.f.front == Front::None);  // without a session the long paused song gives way to the time, as ever
    none.tell({session("a", Working, none.t)});
    none.wait(2);
    CHECK(pillOf(none.f, Front::Music));
}

void a_question_over_a_paused_song_keeps_the_island_until_it_is_answered() {
    Sim s = chosen();
    s.tell({session("a", Needs, s.t)});
    NEAR(s.f.spark, 0, .001);
    CHECK(s.f.front == Front::Music);  // the spark first
    s.wait(3600);
    CHECK(pillOf(s.f, Front::Claude));
    CHECK(one(s.arrow(), Action::OpenSession, "a"));  // going there is not answering
    s.point(0, 300);
    s.wait(3);
    CHECK(pillOf(s.f, Front::Claude));
    s.tell({session("a", Working, s.t)});
    s.wait(2);
    CHECK(pillOf(s.f, Front::Music));  // the chosen song is back

    Sim fresh = busy();  // nothing chosen, the song paused a moment ago
    fresh.pause();
    fresh.tell({session("a", Needs, fresh.t)});
    fresh.wait(20);
    CHECK(fresh.f.front == Front::Claude);
    fresh.tell({session("a", Working, fresh.t)});
    fresh.wait(2);
    CHECK(fresh.f.front == Front::Music);  // the usual rules: it still lingers

    Sim open = chosen();  // the open player stays, and once it is left Claude has the island
    open.openOn(-100, 29);
    open.tell({session("a", Needs, open.t)});
    open.wait(30);
    CHECK(open.f.look == Look::Large && open.f.front == Front::Music);
    open.point(0, 300);
    open.wait(20);
    CHECK(pillOf(open.f, Front::Claude));
}

void a_question_while_music_plays_has_8_seconds_over_a_chosen_song_too() {
    Sim s = chosen();
    s.play();
    s.wait(2);
    s.tell({session("a", Needs, s.t)});
    s.wait(1);
    CHECK(pillOf(s.f, Front::Claude));
    s.wait(8);
    CHECK(pillOf(s.f, Front::Music));

    Sim paused = chosen();  // paused while Claude has its 8 seconds: it stays with Claude
    paused.play();
    paused.wait(2);
    paused.tell({session("a", Needs, paused.t)});
    paused.wait(2);
    paused.pause();
    paused.wait(60);
    CHECK(pillOf(paused.f, Front::Claude));
}

void the_songs_circle_takes_the_island_back_until_a_new_question() {
    Sim s = chosen();
    const Session asks = session("a", Needs, s.t);
    s.tell({asks});
    s.wait(10);
    s.click(SongCircle, 29.65f);
    CHECK(s.f.front == Front::Music);  // at once
    s.point(0, 300);
    s.wait(3600);
    CHECK(pillOf(s.f, Front::Music));
    s.tell({asks});  // the same question told again is not a new one
    s.wait(2);
    CHECK(pillOf(s.f, Front::Music));
    s.tell({asks, session("b", Needs, s.t)});
    s.wait(2);
    CHECK(pillOf(s.f, Front::Claude));
}

void a_song_played_over_a_held_question_has_the_island_again() {
    Sim s = busy();
    s.pause();
    s.to(40);
    s.tell({session("a", Needs, s.t)});
    s.wait(10);
    s.play();  // from the keyboard: Claude has the pill
    s.wait(1);
    CHECK(pillOf(s.f, Front::Music));
    s.pause();
    s.wait(10);
    CHECK(pillOf(s.f, Front::Music));  // only a new question takes it again

    Sim open = chosen();  // asked and played under the open player: after it, the 8 s of a playing song
    open.openOn(-100, 29);
    open.tell({session("a", Needs, open.t)});
    open.wait(2);
    open.play();
    open.point(0, 300);
    open.wait(2);
    CHECK(pillOf(open.f, Front::Claude));
    open.wait(10);
    CHECK(pillOf(open.f, Front::Music));
}

// as a question over a paused song, but for the light: one spark
void a_finish_over_a_paused_song_keeps_the_island_until_it_works_again_or_the_songs_circle() {
    Sim s = chosen();
    s.tell({session("a", Done, s.t)});
    NEAR(s.f.spark, 0, .001);
    CHECK(s.f.front == Front::Music);  // the spark first
    for (double t = s.t + 1; t < 100; t += .25) {
        s.to(t);
        CHECK(s.f.spark >= .9f);
    }
    s.wait(3600);
    CHECK(pillOf(s.f, Front::Claude));
    s.tell({session("a", Working, s.t)});
    s.wait(2);
    CHECK(pillOf(s.f, Front::Music));

    Sim opened = chosen();
    opened.tell({session("a", Done, opened.t)});
    opened.wait(60);
    CHECK(opened.click(70, 29).empty());  // OK
    opened.wait(2);
    CHECK(opened.f.front == Front::None && opened.logic.shown().empty());

    Sim during = busy();  // paused during the 8 s of a playing song
    during.tell({session("a", Done, during.t)});
    during.wait(2);
    during.pause();
    during.wait(60);
    CHECK(pillOf(during.f, Front::Claude));
    during.click(SongCircle, 29.65f);
    CHECK(during.f.front == Front::Music);  // at once
    during.point(0, 300);
    during.wait(3600);
    CHECK(pillOf(during.f, Front::Music));

    Sim again = busy();  // the song plays again: the pill is the song's, and a pause hands nothing over
    again.pause();
    again.tell({session("a", Done, again.t)});
    again.wait(20);
    again.play();
    again.wait(1);
    CHECK(pillOf(again.f, Front::Music));
    again.pause();
    again.wait(10);
    CHECK(pillOf(again.f, Front::Music));
}

// in the pill and in time
void a_question_goes_before_a_finish() {
    const Session asks = session("a", Needs, 5);
    Sim s = busy();
    s.tell({asks, session("b", Working, 0)});
    s.to(8);
    s.tell({asks, session("b", Done, 8)});  // b finishes while a has the pill
    s.to(10);
    CHECK(s.f.front == Front::Claude && order(s.logic) == "ab");
    s.to(13.89);
    CHECK(s.f.front == Front::Claude);
    s.to(13.91);
    CHECK(s.f.front == Front::Music);  // the question's 8 s and no more
    s.tell({session("a", Working, s.t), session("b", Done, 8)});  // answered within b's 8 s: its turn; a is newer
    CHECK(s.f.front == Front::Claude && order(s.logic) == "ab");
    s.to(16.89);
    CHECK(s.f.front == Front::Claude);
    s.to(16.91);
    CHECK(s.f.front == Front::Music);

    Sim asking = busy();  // while the question's spark still runs, the pill stays with the finish
    asking.tell({session("a", Working, 0), session("b", Done, 5)});
    asking.wait(3);
    asking.tell({session("a", Needs, asking.t), session("b", Done, 5)});
    asking.wait(.5);
    CHECK(asking.f.front == Front::Claude);

    Sim late = busy();  // answered when b's time is over: nothing comes late
    late.tell({asks, session("b", Done, 5)});
    late.to(20);
    late.tell({session("a", Working, 20), session("b", Done, 5)});
    CHECK(late.f.front == Front::Music);

    Sim aside = chosen();  // a question put aside is not brought back by a finish, which has the pill once it is answered
    const Session q = session("a", Needs, aside.t);
    aside.tell({q, session("b", Working, 0)});
    aside.wait(10);
    aside.click(SongCircle, 29.65f);
    aside.point(0, 300);
    aside.wait(2);
    const Session done = session("b", Done, aside.t);
    aside.tell({q, done});
    aside.wait(3600);
    CHECK(pillOf(aside.f, Front::Music));
    aside.tell({session("a", Working, aside.t), done});
    aside.wait(2);
    CHECK(pillOf(aside.f, Front::Claude));
}

void full_screen_during_the_spark_cancels_the_takeover() {
    Sim s = busy();
    s.tell({session("a", Needs, 5)});
    s.wait(.4);
    s.logic.fullScreen(true, s.t);
    s.wait(1);
    s.logic.fullScreen(false, s.t);
    s.wait(.1);
    CHECK(s.f.front == Front::Music);
}

// ---------------------------------------------------------------- a click by a pointer that has not moved

// The circle comes up under a pointer that was beside the pill. Two clicks, no movement: swap, and swap back.
void two_clicks_by_a_resting_pointer_swap_the_circle_and_back() {
    Sim s = playing();
    s.logic.pointerSeen(100, 29);
    s.tell({session("a", Working, s.t)});
    s.wait(2);
    s.point(100, 29);  // Windows reports it again: not a move
    CHECK(s.f.split > .99f && !s.logic.pointerMatters());
    const float x = circleX(s.f);
    NEAR(x, 100.25, .05);
    const auto click = [&] { s.press(100, 29), s.release(100, 29); };
    click();
    CHECK(s.logic.pointerMatters());  // the program has to read it, to see it leave
    s.wait(2);
    CHECK(s.f.front == Front::Claude);
    NEAR(circleX(s.f), x, .05);
    click();
    s.wait(2);
    CHECK(s.f.front == Front::Music);
    s.point(0, 300);
    s.wait(3);
    CHECK(!s.logic.pointerMatters());
}

void a_click_by_a_resting_pointer_opens_the_card_and_it_stays() {
    Sim s;
    s.logic.pointerSeen(-70, 29);
    s.tell({session("a", Needs, 0)});
    s.wait(2);  // the pill comes up under it
    s.point(-70, 29);
    CHECK(s.f.look == Look::Slim && s.f.front == Front::Claude);
    s.press(-70, 29);
    s.release(-70, 29);
    CHECK(s.logic.actions().empty());
    s.wait(2);
    CHECK(s.f.look == Look::Large && s.f.front == Front::Claude);
    s.point(0, 300);
    s.wait(2);
    CHECK(s.f.look == Look::Slim && !s.logic.pointerMatters());
    s.point(-100, 29);  // it has left: resting on it opens it as ever
    s.wait(.3);
    CHECK(s.f.look == Look::Large);
}

void a_resting_pointer_that_never_clicks_holds_nothing() {
    Sim s = playing();
    s.logic.pointerSeen(-70, 29);
    s.tell({session("a", Needs, s.t)});
    const double asked = s.t;
    s.to(asked + 1.5);
    s.point(-70, 29);  // Windows reports it again: not a move
    s.to(asked + 8.8);
    CHECK(s.f.front == Front::Claude && s.f.look == Look::Slim);
    s.to(asked + 9);  // .9 s of spark and 8 s in the pill
    CHECK(s.f.front == Front::Music);
    s.tell({});
    s.pause();
    const double paused = s.t;
    s.point(-70, 29);
    s.to(paused + 29.9);
    CHECK(s.f.look == Look::Slim && s.f.front == Front::Music);
    s.to(paused + 30.1);
    CHECK(s.f.look == Look::Slim && s.f.front == Front::None);
    s.wait(3);  // and the motion has ended
    CHECK(!s.logic.pointerMatters());
}

void a_press_beside_the_island_is_not_use_of_it() {
    Sim s = playing();
    s.logic.pointerSeen(-150, 29);
    s.press(-150, 29);
    s.release(-150, 29);
    CHECK(!s.logic.pointerMatters());
    s.pause();
    s.wait(30.1);
    CHECK(s.f.look == Look::Slim && s.f.front == Front::None);
}

// the other side of the rule: a press by a pointer already in use is no new arrival, so it starts no rest of its own
void a_press_by_a_pointer_in_use_starts_nothing_new() {
    Sim s;
    s.point(0, 5);  // onto the line, with nothing on
    s.wait(2);
    s.play();       // the song's pill comes up below a pointer that stays above it
    s.wait(2);
    s.press(0, 5);
    s.release(0, 5);
    s.wait(2);
    CHECK(s.f.look == Look::Slim);
}

// The circle of a long paused song is there before any mouse, so a click by a resting pointer finds the pill where it was.
void a_resting_click_opens_the_card_anywhere_on_claudes_pill_beside_a_long_paused_song() {
    const std::vector<Session> lists[] = {{session("a", Working, 31)}, {session("a", Needs, 31)}, {session("a", Done, 31)},
                                          {session("b", Working, 30), session("a", Needs, 31)}};
    for (const auto& list : lists)
        for (const float x : {-140.f, -119.f, -70.f, 0.f, 60.f, 96.f}) {
            Sim s = playing();
            Metrics m;
            m.claudeSlim = 240;  // the demo's: with the circle the pill is from -142.1 to 97.9
            s.logic.metrics(m);
            s.pause();
            s.wait(29);
            s.wait(2);  // the line
            s.logic.pointerSeen(x, 29);
            s.tell(list);
            s.wait(2);
            s.point(x, 29);  // Windows reports it again: not a move
            CHECK(s.f.look == Look::Slim && s.f.front == Front::Claude);
            NEAR(s.f.split, 1, .001);
            NEAR(s.f.left, -142.1, .05);
            s.press(x, 29);
            s.release(x, 29);
            if (list.size() == 1 && list[0].state == Done && x == 60) {  // that is its OK
                CHECK(s.logic.actions().empty() && s.logic.shown().empty());
                continue;
            }
            CHECK(s.logic.actions().empty());
            s.wait(2);
            CHECK(s.f.look == Look::Large && s.f.front == Front::Claude);
            s.point(0, 300);
            s.wait(3);
            CHECK(s.f.look == Look::Slim && !s.logic.pointerMatters());
            NEAR(s.f.split, 1, .001);
        }
}

void no_other_press_keeps_an_expired_song_away() {
    Sim s = playing();  // a press beside the island
    s.pause();
    s.wait(29);
    s.wait(2);
    s.tell({session("a", Working, s.t)});
    s.wait(2);
    s.press(-300, 29), s.release(-300, 29);
    s.point(-70, 29);
    s.wait(.2);
    CHECK(s.f.split > .3f);

    Sim l = playing();  // a press on Claude's pill while the song has not expired
    l.logic.pointerSeen(-70, 29);
    l.tell({session("a", Needs, l.t)});
    l.wait(2);
    l.press(-70, 29), l.release(-70, 29);  // the card
    l.point(0, 300);
    l.wait(2);
    l.logic.music(Music::None, false, l.t);
    l.pause();  // one that never played: expired from the start, and no mouse on the island
    l.wait(2);
    CHECK(l.f.split > .99f);
}

// everything the renderer gets, bit for bit
bool same(const Frame& a, const Frame& b) {
    float u[26], v[26];
    numbers(a, u);
    numbers(b, v);
    for (Layer Frame::*l : {&Frame::largeClaude, &Frame::slimClaude, &Frame::slimNone, &Frame::shared})
        if ((a.*l).blur != (b.*l).blur) return false;
    return std::equal(u, u + 26, v) && std::equal(a.bars, a.bars + 6, b.bars) && std::equal(a.voice, a.voice + kVoice, b.voice) && a.look == b.look && a.front == b.front &&
           a.music == b.music && a.lyrics == b.lyrics && a.hasLyrics == b.hasLyrics && a.marquee == b.marquee &&
           a.spark == b.spark && a.glyph == b.glyph && a.lineAge == b.lineAge && a.pressed == b.pressed && a.lit == b.lit && a.pos == b.pos &&
           a.dur == b.dur && a.now == b.now;
}

// Two islands that get the same events, but for one thing: the pointer of `lay` was where it clicks before the shape came up
// there and never moved, that of `moved` gets there the instant before its first press. From that press on they are one, but
// with no exception.
struct Twins {
    Sim lay, moved;
    std::vector<Action> asked;  // by `moved`, to tell that the clicks did something
    bool differ = false;

    void compare() {
        const auto a = lay.logic.actions(), b = moved.logic.actions();
        const auto alike = [](const Action& x, const Action& y) { return x.kind == y.kind && x.session == y.session; };
        differ |= !std::equal(a.begin(), a.end(), b.begin(), b.end(), alike) || !same(lay.f, moved.f) || order(lay.logic) != order(moved.logic) ||
                  lay.logic.pointerMatters() != moved.logic.pointerMatters() || lay.logic.nextWake(lay.t) != moved.logic.nextWake(moved.t);
        asked.insert(asked.end(), b.begin(), b.end());
    }
    void both(const std::function<void(Sim&)>& event) {
        for (Sim* s : {&lay, &moved}) event(*s), s->f = s->logic.step(s->t);
    }
    void then(const std::function<void(Sim&)>& event) { both(event), compare(); }
    void wait(double seconds) {
        for (const double end = moved.t + seconds; moved.t < end - 1e-9;) {
            const double to = std::min(end, moved.t + 1.0 / 60);
            then([to](Sim& s) { s.to(to); });
        }
    }
    void click(float x, float y) {
        then([=](Sim& s) { s.press(x, y); });
        then([=](Sim& s) { s.release(x, y); });
    }
    void point(float x, float y) { then([=](Sim& s) { s.point(x, y); }); }
};

bool asks(const std::vector<Action>& asked, Action::Kind kind) {
    return std::any_of(asked.begin(), asked.end(), [kind](const Action& a) { return a.kind == kind; });
}

// every place that takes a click, and a pointer that was there first
void a_resting_click_is_like_a_moved_one_in_every_place() {
    struct Place {
        const char* name;
        float x, y, x2, y2;           // the first click, the second
        void (*before)(Sim&);         // on screen when the pointer gets there
        void (*comes)(Sim&);          // what brings the shape up under it
        bool (*did)(const Frame& first, const std::vector<Action>&);   // that the clicks reached it
    };
    const auto nothing = [](Sim&) {};
    const auto music = [](Sim& s) { s.play(); };
    const auto words = [](Sim& s) {
        Metrics m;
        m.widestLine = 200;
        s.logic.metrics(m);
        s.logic.mode(true);
        s.play();
    };
    const auto working = [](Sim& s) { s.tell({session("a", Working, s.t)}); };
    const auto needs = [](Sim& s) { s.tell({session("a", Needs, s.t)}); };
    const auto done = [](Sim& s) { s.tell({session("a", Done, s.t)}); };
    const auto card = [](const Frame& f, const std::vector<Action>&) { return f.look == Look::Large && f.front == Front::Claude; };
    const auto mode = [](const Frame&, const std::vector<Action>& a) { return asks(a, Action::ModeChanged); };
    const auto toggle = [](const Frame&, const std::vector<Action>& a) { return asks(a, Action::Toggle); };
    const auto next = [](const Frame&, const std::vector<Action>& a) { return asks(a, Action::Next); };
    // the empty pill only ever shows to a pointer in use, so the way to it starts on the line
    const Place places[] = {
        {"the circle, music in front", 100, 29, 100, 29, music, working, [](const Frame& f, const std::vector<Action>&) { return f.front == Front::Claude; }},
        {"the circle, Claude in front", 118, 29, 118, 29, music, needs, [](const Frame& f, const std::vector<Action>&) { return f.front == Front::Music; }},
        {"Claude's pill, working", -70, 29, -70, 29, nothing, working, card},
        {"Claude's pill, needs you", -70, 29, -70, 29, nothing, needs, card},
        {"Claude's pill, done", -70, 29, -70, 29, nothing, done, card},
        {"the mode button, wave", -40, 29, -40, 29, nothing, music, mode},
        {"pause, wave", 0, 29, 0, 29, nothing, music, toggle},
        {"next, wave", 40, 29, 40, 29, nothing, music, next},
        {"the mode button, lyrics", 82, 29, 82, 29, nothing, words, mode},
        {"pause, lyrics", 122, 29, 122, 29, nothing, words, toggle},
        {"next, lyrics", 162, 29, 162, 29, nothing, words, next},
        {"the bare music pill", -70, 29, -70, 29, nothing, music, [](const Frame& f, const std::vector<Action>& a) { return f.look == Look::Slim && a.empty(); }},
        {"the line with nothing on", 0, 5, 0, 5, music, [](Sim& s) { s.logic.music(Music::None, false, s.t); }, [](const Frame& f, const std::vector<Action>&) { return f.look == Look::Slim && f.front == Front::None; }},
        {"the empty pill", 0, 5, 0, 29, nothing, nothing, [](const Frame& f, const std::vector<Action>& a) { return f.front == Front::None && a.empty(); }},
        {"the line in full screen", 0, 5, 0, 5, music, [](Sim& s) { s.logic.fullScreen(true, s.t); }, [](const Frame& f, const std::vector<Action>&) { return f.look == Look::Large; }},
    };
    for (const Place& p : places) {
        Twins t;
        t.both(p.before);
        t.both([](Sim& s) { s.wait(2); });
        t.lay.logic.pointerSeen(p.x, p.y);
        t.both(p.comes);
        t.both([](Sim& s) { s.wait(2); });
        t.lay.point(p.x, p.y);    // Windows reports it again: not a move
        t.moved.point(p.x, p.y);  // it moves onto the shape
        t.click(p.x, p.y);
        t.wait(2);
        const Frame first = t.moved.f;
        if (p.x2 != p.x || p.y2 != p.y) t.point(p.x2, p.y2);
        t.click(p.x2, p.y2);
        t.wait(2);
        if (!p.did(first, t.asked)) check(false, p.name, __LINE__);
        // the second click on the empty pill is the one that opens its card
        if (std::string(p.name) == "the empty pill" && t.moved.f.look != Look::Large) check(false, p.name, __LINE__);
        t.point(p.x2 + 10, p.y2);
        t.wait(2);
        t.click(p.x2 + 10, p.y2);
        t.wait(1);
        t.point(0, 300);
        t.wait(2);
        t.point(p.x, p.y);
        t.wait(1);
        t.point(0, 300);
        t.wait(40);
        if (t.differ) check(false, p.name, __LINE__);
    }
}

// Over an expired song too: the circle was there before either pointer got to Claude's pill.
void on_claudes_pill_over_an_expired_song_a_resting_and_a_moved_click_are_one() {
    for (const float x : {-70.f, 90.f}) {
        Twins t;
        t.both([](Sim& s) { s.play(), s.wait(2), s.pause(), s.wait(29), s.wait(2); });
        t.lay.logic.pointerSeen(x, 29);
        t.both([](Sim& s) { s.tell({session("a", Needs, s.t)}), s.wait(2); });
        t.lay.point(x, 29);
        t.moved.point(x, 29);
        NEAR(t.lay.f.split, 1, .001);
        t.click(x, 29);
        t.wait(2);
        CHECK(!t.differ && t.lay.f.look == Look::Large && t.lay.f.front == Front::Claude);
    }
}

// a change of what is on, the same for whoever gets it
std::function<void(Sim&)> change(Random& r, std::vector<Session>& list, double t) {
    switch (r.below(9)) {
        case 0: {
            const auto music = static_cast<Music>(r.below(3));
            const bool words = r.below(3) != 0;
            return [=](Sim& s) { s.logic.music(music, words, s.t); };
        }
        case 1: case 2: case 3: {
            std::vector<Session> next;
            for (const char* id : {"a", "b", "c"}) {
                if (r.below(2)) continue;
                const auto old = std::find_if(list.begin(), list.end(), [&](const Session& s) { return s.id == id; });
                next.push_back(old != list.end() && r.below(2) ? *old : session(id, static_cast<ClaudeState>(r.below(3)), t));
            }
            list = next;
            return [=](Sim& s) { s.logic.sessions(next, s.t); };
        }
        case 4: {
            Metrics m;
            m.widestLine = r.between(0, 320);
            m.claudeSlim = r.between(230, 407);   // 407: with the widest limits
            return [=](Sim& s) { s.logic.metrics(m); };
        }
        case 5: {
            const bool on = r.below(4) == 0;
            return [=](Sim& s) { s.logic.fullScreen(on, s.t); };
        }
        case 6: {
            const bool on = r.below(2) != 0;
            return [=](Sim& s) { s.logic.mode(on); };
        }
        case 7: {
            const bool on = r.below(5) == 0;
            return [=](Sim& s) { s.logic.pauseIsland(on, s.t); };
        }
        default: {
            const int which = r.below(4);
            return [=](Sim& s) {
                if (which == 0) s.logic.reducedMotion(true);
                else if (which == 1) s.logic.reducedMotion(false);
                else if (which == 2) s.logic.line(s.t);
            };
        }
    }
}

void a_resting_click_is_like_a_moved_one_under_200_seeds() {
    std::atomic<int> differ = 0, onAControl = 0;
    inParallel(200, [&](int index) {
        Random r{(index + 1) * 2654435761ull + 1};
        const float xs[] = {-112, -70, -40, 0, 40, 82, 100, 118, 122, 162};
        const float x = r.below(4) ? xs[r.below(10)] : r.between(-260, 260), y = r.below(4) ? r.below(3) ? 29.f : 5.f : r.between(0, 60);
        std::vector<Session> list;
        Twins t;
        const auto pause = [&] { return r.below(8) == 0 ? r.between(5, 45) : r.between(.01f, 1.5f); };
        t.lay.logic.pointerSeen(x, y);
        t.both([](Sim& s) { s.play(); });  // most places to click need something on
        for (int i = 0; i < 6; ++i) {
            t.both(change(r, list, t.moved.t));
            const double seconds = pause();
            t.both([=](Sim& s) { s.wait(seconds); });
            if (r.below(2)) t.lay.point(x, y);  // Windows reports it again
        }
        t.moved.point(x, y);
        t.then([=](Sim& s) { s.press(x, y); });
        onAControl += t.moved.f.pressed != Control::None;
        float px = x, py = y;
        for (int i = 0; i < 60; ++i) {
            switch (r.below(8)) {
                case 0: t.then([=](Sim& s) { s.press(px, py); }); break;
                case 1: {
                    const float off = r.below(6) ? 0.f : 30.f;
                    t.then([=](Sim& s) { s.release(px + off, py); });
                    break;
                }
                case 2: t.click(px, py); break;
                case 3:
                    if (r.below(2)) px = x + r.between(-12, 12), py = y;
                    else px = r.between(-260, 260), py = r.between(0, 300);
                    t.point(px, py);
                    break;
                case 4: if (r.below(4) == 0) t.then([](Sim& s) { s.gone(); }); break;
                case 5: t.wait(pause()); break;
                default: t.then(change(r, list, t.moved.t)); break;
            }
        }
        differ += t.differ;
    });
    NEAR(differ, 0, 0);
    CHECK(onAControl > 60);  // or the runs prove little
}

// ---------------------------------------------------------------- what joining the parts needs

// the program reads the real pointer only while this says so: at rest nothing is read
void the_pointer_matters_only_while_the_island_is_in_use_or_moving() {
    Sim s = playing();
    CHECK(!s.logic.pointerMatters());
    s.point(-70, 29);
    CHECK(s.logic.pointerMatters());
    s.wait(3);
    CHECK(s.logic.pointerMatters());  // open under a resting pointer
    s.point(0, 300);
    CHECK(s.logic.pointerMatters());
    s.wait(.35);
    CHECK(s.logic.pointerMatters());  // closing: moving back reopens it
    s.wait(3);
    CHECK(!s.logic.pointerMatters());
    Sim w = wideLyrics(false);  // kept open by a click, with the pointer already off the smaller card
    w.openOn(-100, 29);
    w.click(163.4f, 91.3f);
    w.wait(3);
    CHECK(w.f.look == Look::Large && w.logic.pointerMatters());
}

void a_paused_island_is_only_the_line_and_says_nothing() {
    Sim s = busy();
    s.tell({session("a", Needs, 5)});
    s.to(7);  // in the middle of the takeover
    s.openOn(-120, 29);
    s.logic.pauseIsland(true, s.t);
    s.wait(.1);
    s.point(0, 300);
    s.point(0, s.f.top + s.f.h - 5);  // moving back onto the closing card does not reopen it
    CHECK(s.f.look == Look::Strip && s.f.h > 45);
    s.wait(3);
    CHECK(s.f.look == Look::Strip);
    NEAR(s.f.h, 4, .01);
    NEAR(s.f.split, 0, .001);
    s.point(0, 5);  // hover does nothing, and the pointer is not asked for
    s.wait(1);
    CHECK(s.f.look == Look::Strip && !s.logic.pointerMatters());
    s.tell({session("a", Needs, s.t), session("b", Done, s.t)});
    CHECK(s.f.spark > 1);
    CHECK(s.logic.shown().size() == 2);  // no spark to wait for
    s.wait(1);
    s.logic.fullScreen(true, s.t);
    s.wait(.1);
    CHECK(s.f.spark > 1);
    s.wait(12);
    CHECK(s.f.spark > 1 && s.f.look == Look::Strip);
    s.logic.fullScreen(false, s.t);
    s.logic.pauseIsland(false, s.t);
    s.wait(2);
    CHECK(s.f.look == Look::Slim && s.f.front == Front::Music);  // what is going on now, without a takeover
    NEAR(s.f.split, 1, .001);

    Sim quick = busy();  // paused and woken while the spark still runs: the takeover is over, the question is not
    quick.tell({session("a", Needs, 5)});
    quick.wait(.3);
    quick.logic.pauseIsland(true, quick.t);
    quick.wait(.1);
    quick.logic.pauseIsland(false, quick.t);
    quick.wait(.05);
    NEAR(quick.f.spark, .05, .001);
    quick.wait(2);
    CHECK(quick.f.front == Front::Music);

    Sim full = busy();  // a full screen's ten-second spark stops too, and is back on waking
    full.logic.fullScreen(true, full.t);
    full.tell({session("a", Needs, 5)});
    full.logic.pauseIsland(true, full.t);
    full.wait(10.5);
    CHECK(full.f.spark > 1);
    full.logic.pauseIsland(false, full.t);
    full.f = full.logic.step(full.t);
    CHECK(full.f.spark < .1);
}

// ---------------------------------------------------------------- the spark that comes back, continued

void the_rhythm_lasts_as_long_as_any_session_waits() {
    Sim s;
    s.tell({session("a", Needs, 0)});
    s.to(2);
    s.tell({session("a", Needs, 0), session("b", Needs, 2)});  // a new alert: at once, and 5 s from here
    NEAR(s.f.spark, 0, .001);
    SPARKS_AT(s, 7);
    s.to(9);
    s.tell({session("a", Working, 9), session("b", Needs, 2)});  // one answered, one still waits
    SPARKS_AT(s, 12);
    SPARKS_AT(s, 17);
    s.to(19);
    s.tell({session("a", Working, 9), session("b", Working, 19)});
    for (double t = 19.1; t < 40; t += .1) {
        s.to(t);
        CHECK(s.f.spark >= .9f);
    }
}

void a_done_sparks_once_and_moves_a_running_rhythm() {
    Sim alone;
    alone.tell({session("a", Done, 0)});
    NEAR(alone.f.spark, 0, .001);
    for (double t = 1; t < 30; t += .25) {
        alone.to(t);
        CHECK(alone.f.spark >= .9f);
    }

    Sim s;
    s.tell({session("a", Needs, 0)});
    s.to(3);
    s.tell({session("a", Needs, 0), session("b", Done, 3)});
    NEAR(s.f.spark, 0, .001);
    SPARKS_AT(s, 8);  // and none at 5
    SPARKS_AT(s, 13);
}

void an_answer_in_the_middle_of_a_spark_lets_it_run_out() {
    Sim s;
    s.tell({session("a", Needs, 0)});
    SPARKS_AT(s, 5);
    s.to(5.3);
    s.tell({session("a", Working, 5.3)});
    NEAR(s.f.spark, .3, .001);
    s.to(5.7);
    NEAR(s.f.spark, .7, .001);
    for (double t = 6; t < 30; t += .1) {
        s.to(t);
        CHECK(s.f.spark >= .9f);
    }
}

void what_a_click_opens_does_not_answer_and_reduced_motion_repeats_too() {
    Sim s;
    s.tell({session("a", Needs, 0)});
    s.to(8);
    CHECK(one(s.arrow(), Action::OpenSession, "a"));
    SPARKS_AT(s, 10);
    SPARKS_AT(s, 15);

    Sim r;
    r.logic.reducedMotion(true);
    r.tell({session("a", Needs, 0)});
    NEAR(r.f.spark, 0, .001);
    SPARKS_AT(r, 5);
    SPARKS_AT(r, 10);
}

// Two islands with the same events, but one session is answered before the repeats that are compared. Apart from the light
// itself, every frame is the same: a repeat moves nothing, takes nothing over and restarts no time.
void a_repeat_is_only_light_in_every_look() {
    struct Place {
        const char* name;
        std::function<void(Sim&)> before, open;
        bool (*is)(const Frame&);
    };
    const auto nothing = [](Sim&) {};
    const Place places[] = {
        {"the line in full screen", [](Sim& s) { s.logic.fullScreen(true, 0), s.play(); }, nothing,
         [](const Frame& f) { return f.look == Look::Strip; }},
        {"Claude's slim pill", nothing, nothing,
         [](const Frame& f) { return f.look == Look::Slim && f.front == Front::Claude && f.split < .01f; }},
        {"the player with the circle", [](Sim& s) { s.play(); }, nothing,
         [](const Frame& f) { return f.look == Look::Slim && f.front == Front::Music && f.split > .99f; }},
        {"the lyric pill", [](Sim& s) { s.logic.mode(true), s.play(); }, nothing,
         [](const Frame& f) { return f.look == Look::Slim && f.lyrics; }},
        {"a song that lingers", [](Sim& s) { s.play(); }, [](Sim& s) { s.pause(); },
         [](const Frame& f) { return f.music == Music::Paused; }},
        {"the large player", [](Sim& s) { s.play(); }, [](Sim& s) { s.openOn(-100, 29); },
         [](const Frame& f) { return f.look == Look::Large && f.front == Front::Music; }},
        {"the large Claude card", nothing, [](Sim& s) { s.openOn(-100, 29); },
         [](const Frame& f) { return f.look == Look::Large && f.front == Front::Claude; }},
    };
    for (const Place& place : places) {
        Sim waiting;
        place.before(waiting);
        waiting.tell({session("a", Needs, 0)});
        waiting.to(9.5);  // the takeover is over
        Sim answered = waiting;
        answered.tell({session("a", Working, 9.5)});
        waiting.tell({session("a", Needs, 0)});
        for (Sim* s : {&waiting, &answered}) s->to(11), place.open(*s), s->to(13.5);
        check(place.is(waiting.f), place.name, __LINE__);
        int lit = 0, dark = 0, apart = 0;
        for (double t = 13.5; t < 42; t += 1.0 / 60) {
            Frame a = waiting.to(t), b = answered.to(t);
            lit += a.spark < .9f;
            dark += b.spark < .9f;
            a.spark = b.spark = 9;
            apart += !same(a, b);
        }
        check(lit > 250 && !dark, place.name, __LINE__);
        check(!apart, place.name, __LINE__);
    }
}

// ---------------------------------------------------------------- Ctrl: see-through

void ctrl_on_the_pill_makes_it_see_through_until_the_pointer_has_left() {
    Sim s = playing();
    s.point(-200, 29);
    s.keys(true);
    CHECK(!s.logic.seeThrough());  // beside the island Ctrl does nothing
    s.point(0, 2);                 // nor on the line, though that brings the pill up
    s.keys(true);
    CHECK(!s.logic.seeThrough());
    s.point(-70, 29);
    CHECK(!s.logic.seeThrough());
    s.keys(true);
    CHECK(s.logic.seeThrough());
    s.keys(false);  // a tap: letting go does not end it
    s.wait(2);
    CHECK(s.logic.seeThrough() && s.logic.pointerMatters());
    CHECK(s.f.look == Look::Slim);  // and nothing opens
    CHECK(s.click(0, 29).empty());  // no click does anything
    CHECK(s.f.lit == Control::None && s.f.pressed == Control::None);
    s.point(-103, 29);  // 6.5 beside the pill
    CHECK(s.logic.seeThrough());
    s.point(-106, 29);  // 9.5
    CHECK(!s.logic.seeThrough());
    s.point(-70, 29);  // back without Ctrl: normal use
    s.wait(1);
    CHECK(s.f.look == Look::Large);
}

void altgr_is_not_ctrl_and_a_lost_pointer_ends_see_through() {
    Sim s = playing();
    s.point(-70, 29);
    s.keys(true, true);
    CHECK(!s.logic.seeThrough());
    s.keys(true);
    CHECK(s.logic.seeThrough());
    s.gone();  // the screen locked: never stuck see-through
    CHECK(!s.logic.seeThrough());
}

void ctrl_on_the_card_closes_it_and_stays_see_through_meanwhile() {
    Sim s = playing();
    s.openOn();
    s.point(0, 150);
    s.wait(.1);
    s.keys(true);
    s.wait(.05);
    s.point(0, 215);  // off the closing card, and not 8 clear of where it was
    s.point(0, 60);   // back onto what still shows: that does not open it again
    CHECK(s.f.look == Look::Slim && s.logic.seeThrough());
    s.wait(2);
    CHECK(s.f.look == Look::Slim && s.logic.seeThrough());
    s.point(0, 230);  // well below where the card was
    CHECK(!s.logic.seeThrough());
}

void a_press_with_ctrl_down_does_nothing_but_start_see_through() {
    Sim s = playing();
    s.point(0, 29);
    s.wait(.1);
    s.press(0, 29);  // faster than the poll: the press still arrives
    s.keys(true);
    CHECK(s.f.pressed == Control::None);
    s.release(0, 29);
    CHECK(s.logic.actions().empty() && s.logic.seeThrough());
}

// ---------------------------------------------------------------- the wheel: tucked away

void a_turn_of_the_wheel_tucks_it_away_and_one_on_the_line_brings_it_back() {
    Sim s = playing();
    s.point(-70, 29);
    s.wheel();
    s.wait(1);
    CHECK(s.f.look == Look::Strip);
    s.point(-68, 29);  // still over where the pill was: that does not bring it out
    s.wait(1);
    CHECK(s.f.look == Look::Strip);
    s.wheel(-120);     // but the other way brings it back from the spot that hid it
    s.wait(1);
    CHECK(s.f.look == Look::Slim);
    s.wheel();
    s.wait(1);
    CHECK(s.f.look == Look::Strip);
    s.point(-50, 5);  // the line: the pill peeks out
    s.wait(.1);
    CHECK(s.f.look == Look::Slim);
    s.gone();
    s.wait(1);
    CHECK(s.f.look == Look::Strip);  // for as long as the pointer is there
    s.tell({session("a", Needs, s.t)});
    CHECK(s.f.spark < .9f);
    s.wait(2);
    CHECK(s.f.look == Look::Strip);  // only the spark on the line
    s.point(-50, 5);
    s.wait(.1);
    s.wheel();  // up on the line it was hidden into: nothing
    s.gone();
    s.wait(1);
    CHECK(s.f.look == Look::Strip);
    s.point(-50, 5);
    s.wait(.1);
    s.wheel(-120);  // down there brings it back
    s.gone();
    s.wait(10);
    CHECK(s.f.look == Look::Slim);  // there again, and stays
}

void a_card_tucked_away_does_not_come_back_as_the_pointer_crosses_it() {
    Sim s = playing();
    s.openOn();
    s.wheel();
    s.wait(.05);
    s.point(0, 300);
    s.point(0, 100);  // back onto what still shows
    s.wait(2);
    CHECK(s.f.look == Look::Strip);
}

void small_steps_count_together_and_a_turn_changes_once() {
    Sim s = playing();
    s.point(0, 29);  // on a button: resting there never opens the card
    s.wheel(14);
    s.wait(.31);
    s.wheel(14);  // each alone is no turn
    s.wait(1);
    CHECK(s.f.look == Look::Slim);
    s.wheel(7);
    s.wait(.1);
    s.wheel(8);  // together they are: 15
    s.point(-50, 5);
    for (int i = 0; i < 5; ++i) s.wait(.2), s.wheel();  // a wheel that goes on and on
    s.gone();
    s.wait(1);
    CHECK(s.f.look == Look::Strip);
    s.point(-50, 5);
    s.wait(.31);
    s.wheel(-30);
    s.wheel(-30);  // still for 0.3 s: a new turn, and its small steps count together too
    s.gone();
    s.wait(1);
    CHECK(s.f.look == Look::Slim);
}

// no pause is waited for; what the finger does not mean to do, a step or two back inside a turn, is none
void a_turn_the_other_way_counts_at_once() {
    Sim s = playing();
    const auto turn = [&](float y, int delta) {
        s.point(0, y);
        s.wait(.1);
        s.wheel(delta);
        Sim after = s;
        after.gone(), after.wait(1);
        return after.f.look;   // what stays once the pointer has gone
    };
    CHECK(turn(29, 15) == Look::Strip);
    CHECK(turn(5, -15) == Look::Slim);    // the other way: back, .1 s after
    CHECK(turn(29, -15) == Look::Slim);   // the same way runs on
    CHECK(turn(29, 14) == Look::Slim);  // too little to be a turn
    CHECK(turn(29, -1) == Look::Slim);    // and the turn running on forgets it
    CHECK(turn(29, 14) == Look::Slim);
    CHECK(turn(29, 1) == Look::Strip);  // 15 the other way
}

// everything the island can show, each with the pointer on it
struct Shown { const char* name; std::function<Sim()> make; };
const Shown Showns[] = {
    {"the slim pill", [] { Sim s = playing(); s.point(0, 29); return s; }},
    {"the lyric pill", [] { Sim s = wideLyrics(false); s.point(106, 29); return s; }},
    {"the pill with the circle", [] { Sim s = busy(); s.point(-20, 29); return s; }},
    {"the player", [] { Sim s = playing(); s.openOn(); return s; }},
    {"the player with lyrics", [] { Sim s = wideLyrics(false); s.openOn(0, 29); return s; }},
    {"Claude's card", [] { Sim s = busy(false); s.click(0, 29); s.wait(1); return s; }},
};

void the_wheels_collapse_goes_straight_to_the_line_at_once() {
    for (const Shown& shown : Showns) {
        Sim s = shown.make();
        const Frame from = s.f;
        const double t = s.t;
        const auto done = [](float a, float b, float now) { return a == b ? 1 : (a - now) / (a - b); };
        s.wheel(15);
        check(from.h > 36 && s.f.look == Look::Strip, shown.name, __LINE__);
        s.wait(1.0 / 60);
        check(s.f.h < from.h, shown.name, __LINE__);  // the very next frame has moved
        for (const auto& [at, share] : {std::pair{.05, .25}, {.1, .6}, {.2, .93}}) {
            s.to(t + at);
            check(done(from.h, 4, s.f.h) >= share, shown.name, __LINE__);
        }
        // width, place, corners and the circle go along with it
        check(done(from.w, 120, s.f.w) >= .93 && done(from.left, -60, s.f.left) >= .93 && done(from.top, 0, s.f.top) >= .93, shown.name, __LINE__);
        check(done(from.rTop, 0, s.f.rTop) >= .93 && done(from.rBottom, 4, s.f.rBottom) >= .93 && done(from.split, 0, s.f.split) >= .93, shown.name, __LINE__);
        s.to(t + .35);  // at rest
        check(s.f.h == 4 && s.f.w == 120 && s.f.top == 0 && s.f.split == 0 && s.f.left == -60, shown.name, __LINE__);
        s.to(t + .45);
        check(!s.logic.pointerMatters(), shown.name, __LINE__);
    }
}

// no overshoot, no jerk back: every value goes one way and stops there
void the_wheels_collapse_never_turns_back() {
    for (const Shown& shown : Showns) {
        Sim s = shown.make();
        s.wheel(15);
        Frame was = s.f;
        for (const double t = s.t; s.t < t + .5;) {
            s.to(s.t + .004);
            check(s.f.h <= was.h && s.f.h >= 4 && s.f.w <= was.w && s.f.w >= 120 && s.f.top <= was.top && s.f.top >= 0 && s.f.split >= 0, shown.name,
                  __LINE__);
            was = s.f;
        }
    }
}

// what is inside is dark before the island is lower than it: than 30 of the slim pill's 36.7, or 0.7 of a card
void the_wheels_collapse_puts_the_light_out_before_anything_is_cut() {
    for (const Shown& shown : Showns) {
        Sim s = shown.make();
        const auto lit = [&] {
            float most = 0;
            for (const Layer& l : {s.f.largeMusic, s.f.largeClaude, s.f.slimMusic, s.f.slimClaude, s.f.shared}) most = std::max(most, l.opacity);
            return most;
        };
        const float content = s.f.h > 100 ? .7f * s.f.h : 30;
        check(lit() > .99f, shown.name, __LINE__);
        s.wheel(15);
        for (const double t = s.t; s.t < t + .1;) {
            s.to(s.t + .004);
            check(s.f.h >= content || lit() <= .3f, shown.name, __LINE__);
        }
        check(lit() == 0, shown.name, __LINE__);
    }
}

void scrolling_back_grows_faster_than_a_peek_with_the_same_soft_end() {
    float early[2], highest[2];
    for (int back = 0; back < 2; ++back) {
        Sim s = playing();
        s.point(-70, 29);
        s.wheel();
        s.gone();
        s.wait(1);
        s.point(-50, 5);  // onto the line: the pill peeks out
        if (back) s.wheel(-15);
        s.point(0, 29);  // onto the pause button: the card does not open
        const double t = s.t;
        early[back] = highest[back] = s.to(t + .1).h;
        while (s.t < t + 1) highest[back] = std::max(highest[back], s.wait(1.0 / 60).h);
        s.gone();
        s.wait(1);
        CHECK(s.f.look == (back ? Look::Slim : Look::Strip));
    }
    CHECK(early[1] > early[0] + 3);
    CHECK(highest[0] > 37 && highest[0] < 40);  // Grow passes its mark a little
    NEAR(highest[1], highest[0], .2);        // and so does the way back
}

// the wheel's motion is the wheel's alone: a peek that closes afterwards and reduced motion are as before
void after_a_tuck_the_rest_keeps_its_motion() {
    Sim s = playing();
    s.point(-70, 29);
    s.wheel();
    s.gone();
    s.wait(1);
    s.point(-50, 5);  // the pill peeks out
    s.point(0, 29);
    s.wait(2);
    s.gone();  // and closes 300 ms later, as ever
    const double t = s.t + .3;
    NEAR(s.to(t + .04).slimMusic.opacity, .5, .02);
    s.to(t + .1);
    CHECK(s.f.h > 24 && s.f.h < 30);
    Sim r = playing();
    r.logic.reducedMotion(true);
    r.wait(1);
    r.point(-70, 29);
    r.wheel();
    r.wait(.06);
    NEAR(r.f.slimMusic.opacity, .5, .02);
}

// up hides it, down brings it back from the line; down anywhere else hides nothing
void only_up_hides_it_and_only_down_brings_it_back() {
    Sim s = playing();
    s.point(0, 29);  // on a button: resting there never opens the card
    s.wheel(-120);
    s.wait(1);
    CHECK(s.f.look == Look::Slim);
    s.wheel();
    s.wait(1);
    CHECK(s.f.look == Look::Strip);
    s.point(-50, 5);  // the line it was hidden into
    s.wait(.1);
    s.wheel();
    s.gone();
    s.wait(1);
    CHECK(s.f.look == Look::Strip);
    s.point(-50, 5);
    s.wait(.1);
    s.wheel(-120);
    s.gone();
    s.wait(1);
    CHECK(s.f.look == Look::Slim);
}

// ---------------------------------------------------------------- the wheel downwards: the squish

// A second from `from`, seen 240 times: how deep it went and when, how far back past normal, how often it went through
// normal, and when it was last seen off it.
struct Course { float deep = 0, past = 0; double deepAt = 0, rest = 0; int through = 0; };
Course squishFrom(Sim& s, double from) {
    Course c;
    float way = s.f.squish;
    while (s.t < from + 1) {
        const float q = s.to(s.t + 1.0 / 240).squish;
        if (q > c.deep) c.deep = q, c.deepAt = s.t - from;
        c.past = std::min(c.past, q);
        if (q == 0) continue;
        c.rest = s.t - from;
        c.through += q * way < 0;
        way = q;
    }
    return c;
}

void a_notch_down_presses_it_at_once_and_it_bounces_back() {
    Sim pill = playing(), card = playing();
    pill.point(0, 29);
    pill.pause();  // nothing else moves
    pill.wait(1);
    card.openOn();
    for (auto [s, deep] : {std::pair{&pill, 6.0}, {&card, 12.0}}) {  // the pill 36.7 high, the player 200.5
        const Look look = s->f.look;
        const double from = s->t;
        s->wheel(-120);
        CHECK(s->wait(1.0 / 60).squish > deep / 4);  // the very next frame has moved
        const Course c = squishFrom(*s, from);
        NEAR(c.deep, deep, deep / 10);
        NEAR(c.deepAt, .08, .015);
        NEAR(-c.past / c.deep, .2, .03);
        CHECK(c.through == 1);
        NEAR(c.rest, .45, .03);
        CHECK(s->f.squish == 0 && s->f.look == look);
    }
    CHECK(std::isinf(pill.logic.nextWake(pill.t)));  // and it sleeps again
}

void down_on_the_island_squishes_it_in_every_look() {
    struct Case { const char* name; std::function<Sim()> make; };
    const Case looks[] = {
        {"the slim pill", [] { Sim s = playing(); s.point(0, 29); return s; }},
        {"the lyric pill", [] { Sim s = wideLyrics(false); s.point(106, 29); return s; }},
        {"the pill with the circle", [] { Sim s = busy(); s.point(-20, 29); return s; }},
        {"the circle", [] { Sim s = busy(); s.point(s.f.left + s.f.w - 18.35f + 44.2f, 29.65f); return s; }},
        {"the player", [] { Sim s = playing(); s.openOn(); return s; }},
        {"the player with lyrics", [] { Sim s = wideLyrics(false); s.openOn(0, 29); return s; }},
        {"Claude's pill", [] { Sim s = busy(false); s.point(0, 29); return s; }},
        {"Claude's card", [] { Sim s = busy(false); s.click(0, 29); s.wait(1); return s; }},
    };
    for (const Case& shown : looks) {
        Sim s = shown.make();
        const Look look = s.f.look;
        const Front front = s.f.front;
        s.wheel(-120);
        check(s.wait(.08).squish > 4, shown.name, __LINE__);
        s.wait(.1);
        check(look != Look::Strip && s.f.look == look && s.f.front == front, shown.name, __LINE__);
    }
}

// no look, no timer, no place of a button: beside one that was not scrolled it is the same frame by frame
void the_squish_is_the_pictures_alone() {
    Sim s = playing(), twin = playing();
    s.point(40, 29);  // on next
    twin.point(40, 29);
    s.wheel(-120);
    for (int i = 0; i < 40; ++i) {
        const Frame &a = s.wait(1.0 / 60), &b = twin.wait(1.0 / 60);
        CHECK(a.look == b.look && a.w == b.w && a.h == b.h && a.left == b.left && a.top == b.top && a.lit == b.lit && a.idle == b.idle);
    }
    s.wheel(-120);
    s.wait(.08);
    s.logic.actions();
    s.press(40, 29);
    s.release(40, 29);
    const std::vector<Action> asked = s.logic.actions();
    CHECK(asked.size() == 1 && asked[0].kind == Action::Next);
}

void the_turn_that_brought_it_back_does_not_squish_it_as_well() {
    Sim s = playing();
    s.point(0, 29);
    s.wheel();
    s.wait(1);
    s.point(-50, 5);
    s.wait(.1);
    s.wheel(-120);  // back
    for (int i = 0; i < 5; ++i) {
        s.wheel(-40);
        CHECK(s.wait(.1).squish == 0);
    }
    s.wait(.31);
    s.wheel(-120);  // a new turn
    CHECK(s.wait(.08).squish > 4);
    s.wait(1);
    s.point(0, 300);
    s.wheel(-120);  // beside the island
    CHECK(s.wait(.05).squish == 0);
}

// ten notches in a row, also one on top of another, and each starts from where the squish is
void many_notches_press_no_deeper_than_1_3() {
    for (const double apart : {0.0, .016, .05}) {
        Sim s = playing();
        s.point(0, 29);
        float deep = 0;
        const auto follow = [&](double seconds) {
            for (const double end = s.t + seconds; s.t < end - 1e-9;) deep = std::max(deep, s.to(s.t + .004).squish);
        };
        for (int i = 0; i < 10; ++i) {
            const float was = s.f.squish;
            s.wheel(-120);
            CHECK(s.f.squish == was);  // no jump
            follow(apart);
        }
        follow(1);
        CHECK(deep > 6 && deep <= 6 * 1.3);
        CHECK(s.f.squish == 0);
    }
}

void a_touchpads_small_steps_press_in_proportion() {
    Sim s = playing();
    s.point(0, 29);
    s.wheel(-12);
    const Course one = squishFrom(s, s.t);
    NEAR(one.deep, .6, .1);
    NEAR(one.rest, .45, .03);
    for (int i = 0; i < 10; ++i) s.wheel(-12);
    NEAR(squishFrom(s, s.t).deep, 6, .6);
}

// coming out of the line, or scrolled away in the middle of a squish: a low island is never pressed out of shape
void a_low_island_is_squished_no_more_than_it_can_take() {
    const auto follow = [](Sim& s) {
        for (const double end = s.t + 1; s.t < end;) {
            s.to(s.t + .004);
            CHECK(std::abs(s.f.squish) < .25f * s.f.h);
        }
        CHECK(s.f.squish == 0);
    };
    Sim coming;  // nothing on: only the line
    coming.point(0, 5);
    coming.wheel(-120);
    follow(coming);
    Sim going = playing();
    going.point(0, 29);
    for (int i = 0; i < 3; ++i) going.wheel(-120);
    going.wait(.05);
    going.wheel();
    follow(going);
    CHECK(going.f.look == Look::Strip);
}

void reduced_motion_has_no_squish() {
    Sim s = playing();
    s.point(0, 29);
    s.wheel(-120);
    CHECK(s.wait(.05).squish > 2);
    s.logic.reducedMotion(true);  // in the middle of one
    CHECK(s.wait(.05).squish == 0);
    for (int i = 0; i < 3; ++i) {
        s.wheel(-120);
        for (const double end = s.t + .2; s.t < end;) CHECK(s.to(s.t + .004).squish == 0);
    }
    CHECK(s.f.look == Look::Slim);
}

void full_screen_and_the_wheel_leave_each_other_alone() {
    for (bool tucked : {false, true}) {
        Sim s = playing();
        if (tucked) s.point(-70, 29), s.wheel(), s.gone();
        s.wait(1);
        s.logic.fullScreen(true, s.t);
        s.point(-50, 5);
        s.wait(.1);
        s.wheel();  // the game's own wheel
        s.wheel(-120);
        CHECK(s.wait(.05).squish == 0);
        s.gone();
        s.wait(1);
        CHECK(s.f.look == Look::Strip);
        s.logic.fullScreen(false, s.t);
        s.wait(2);
        CHECK(s.f.look == (tucked ? Look::Strip : Look::Slim));
    }
}

void with_ctrl_the_wheel_is_not_the_islands() {
    Sim s = playing();
    s.point(-70, 29);
    s.keys(true);
    s.wheel(-120);
    CHECK(s.wait(.05).squish == 0);
    s.wheel();
    s.gone();
    s.wait(1);
    CHECK(s.f.look == Look::Slim);
}

// ---------------------------------------------------------------- the right-click menu

// Where the choices are, from the brief: 300 wide under the gap of 11.3, 16 above the first row, rows 40 high; on the row
// on top the four sizes, 46 wide each, the last one ending with the switch below, 20 from the right edge; under it the
// timer's four minutes, where the sizes are; the demo choices below, three to a line of 28.
// Under the dictation's key the assistant's.
constexpr float RowSize = 47.3f, RowTimer = 87.3f, RowPause = 127.3f, RowStartup = 167.3f, RowWeather = 207.3f, RowKey = 247.3f, RowAskKey = 287.3f,
                RowKeys = 327.3f, RowUpdate = 367.3f, RowQuit = 407.3f, DemoFirst = 441.3f;

void rightClick(Sim& s, float x, float y, bool demo = false) {
    s.logic.rightClick(x, y, demo, s.t);
    s.f = s.logic.step(s.t);
}
// music in the slim pill, and the menu opened on it
void openMenu(Sim& s, bool demo = false) {
    s.play();
    s.wait(2);
    s.point(-70, 29);
    rightClick(s, -70, 29, demo);
    s.wait(1);
}

void a_right_click_on_any_look_opens_the_menu() {
    struct Place { const char* name; float x, y; std::function<void(Sim&)> before; };
    const Place places[] = {
        {"the line with nothing on", 0, 2, [](Sim&) {}},
        {"the slim pill", -70, 29, [](Sim& s) { s.play(); }},
        {"the open player", -70, 29, [](Sim& s) { s.play(), s.openOn(); }},
        {"Claude's pill", 0, 29, [](Sim& s) { s.tell({session("a", Working, 0)}); }},
        {"the line in full screen", 0, 2, [](Sim& s) { s.logic.fullScreen(true, 0), s.play(); }},
        {"a paused island", 0, 2, [](Sim& s) { s.play(), s.logic.pauseIsland(true, s.t); }},
        {"the circle", 100, 29, [](Sim& s) { s.play(), s.tell({session("a", Working, 0)}); }},
        {"the line it was tucked into", 0, 2, [](Sim& s) { s.play(), s.wait(2), s.point(-70, 29), s.wheel(), s.gone(); }},
    };
    for (const Place& place : places) {
        Sim s;
        place.before(s);
        s.wait(2);
        rightClick(s, place.x, place.y);
        s.wait(2);
        check(s.f.look == Look::Large && s.f.front == Front::Menu, place.name, __LINE__);
        check(std::abs(s.f.w - 300) < .01f && std::abs(s.f.h - 432) < .01f && std::abs(s.f.left + 150) < .01f, place.name, __LINE__);
        check(s.f.largeMenu.opacity > .99f && s.f.largeMusic.opacity == 0 && s.f.largeClaude.opacity == 0, place.name, __LINE__);
        s.point(0, RowQuit);  // and the mouse can move about on it
        s.wait(1);
        check(s.f.front == Front::Menu, place.name, __LINE__);
    }
    Sim s;
    rightClick(s, 0, 2, true);
    s.wait(2);
    NEAR(s.f.h, 544, .01);  // with the demo choices
}

void the_menu_closes_when_the_mouse_has_left_and_by_a_second_right_click() {
    Sim s;
    openMenu(s);
    s.point(0, 150);  // on the menu
    s.wait(2);
    CHECK(s.f.front == Front::Menu);
    s.point(0, 480);
    s.wait(.25);
    CHECK(s.f.front == Front::Menu);
    s.wait(.1);
    CHECK(s.f.front == Front::Music);
    s.point(0, 100);  // back onto it while it is still closing: the menu again, not the player
    s.wait(1);
    CHECK(s.f.front == Front::Menu && s.f.look == Look::Large);
    rightClick(s, 0, 100);  // a second right click
    s.wait(1);
    CHECK(s.f.front == Front::Music && s.f.look == Look::Slim);
    Sim r;  // and closed by hand it stays closed under a resting pointer
    openMenu(r);
    rightClick(r, -70, 29);
    r.wait(2);
    CHECK(r.f.look == Look::Slim && r.f.front == Front::Music);
    Sim p;  // opened beside what it becomes: the player is wider. It stays until the pointer moves away.
    p.play(), p.openOn();
    p.point(190, 150);
    rightClick(p, 190, 150);
    p.wait(2);
    CHECK(p.f.front == Front::Menu && p.f.look == Look::Large);
    p.point(200, 150);
    p.wait(1);
    CHECK(p.f.front == Front::Music && p.f.look == Look::Slim);
}

void nothing_else_takes_the_island_while_the_menu_is_open() {
    Sim s;
    openMenu(s);
    s.tell({session("a", Needs, s.t)});
    CHECK(s.f.spark < .9f);  // it sparks
    s.wait(3);
    CHECK(s.f.front == Front::Menu && s.f.look == Look::Large);
    s.logic.fullScreen(true, s.t);
    s.wait(1);
    CHECK(s.f.front == Front::Menu && s.f.look == Look::Large);
    s.logic.fullScreen(false, s.t);
    rightClick(s, -70, 29);  // closed: now it is shown
    s.wait(1);
    CHECK(s.f.front == Front::Claude && s.f.look == Look::Slim);
    Sim d;  // a done that came meanwhile has its 8 s once the mouse has left
    openMenu(d);
    d.tell({session("a", Done, d.t)});
    d.wait(8);
    d.point(0, 480);
    d.wait(1);
    CHECK(d.f.front == Front::Claude);
    d.wait(8);
    CHECK(d.f.front == Front::Music);
}

void a_size_and_the_switch_leave_the_menu_open_and_every_other_choice_closes_it() {
    struct Choice { const char* name; float x, y; Control is; bool stays; };
    const Choice choices[] = {
        {"80 %", -29, RowSize, Control::Size80, true}, {"90 %", 17, RowSize, Control::Size90, true},
        {"100 %", 63, RowSize, Control::Size100, true}, {"110 %", 109, RowSize, Control::Size110, true},
        {"Start with Windows", 0, RowStartup, Control::Startup, true}, {"Weather", 0, RowWeather, Control::Weather, true},
        {"Pause the island", 0, RowPause, Control::Pause, false},
        {"Quit", 0, RowQuit, Control::Quit, false}, {"the first demo choice", -89, DemoFirst, Control::Demo, false},
        {"the last demo choice", 0, DemoFirst + 84, Control::DemoEnd, false},
    };
    for (const Choice& c : choices) {
        Sim s;
        openMenu(s, true);
        s.point(c.x, c.y);
        s.wait(.3);
        check(s.f.lit == c.is, c.name, __LINE__);  // under the mouse
        s.press(c.x, c.y);
        check(s.f.pressed == c.is, c.name, __LINE__);
        s.release(c.x, c.y);
        const std::vector<Action> asked = s.logic.actions();
        check(asked.size() == 1 && asked[0].kind == Action::Menu && asked[0].item == c.is, c.name, __LINE__);
        s.wait(1);
        check(c.stays ? s.f.front == Front::Menu : s.f.front == Front::Music && s.f.look == Look::Slim, c.name, __LINE__);
    }
    Sim s;  // the word "Size" is no choice
    openMenu(s);
    CHECK(s.click(-100, RowSize).empty() && s.f.front == Front::Menu);
}

void a_change_of_size_never_closes_the_menu() {
    Sim s;
    rightClick(s, 0, 2);
    s.wait(1);
    s.click(125, RowSize);  // a choice near the right edge
    s.logic.size(.8, s.t);
    s.wait(.1);
    s.point(125 / .8f, RowSize / .8f);  // Windows reports the same spot of the screen: now beside the menu, but no move
    s.wait(2);
    CHECK(s.f.front == Front::Menu && s.f.look == Look::Large);
    s.point(125 / .8f + 10, RowSize / .8f);  // a real move there
    s.wait(1);
    CHECK(s.f.front != Front::Menu);
}

// the white field is 42 in a choice of 46, and the last one's ends where the switch ends: 280 on the card of 300
void the_four_sizes_are_46_apart_and_end_with_the_switch() {
    struct At { float x; Control is; };
    for (const At at : {At{99, Control::Size80}, At{143, Control::Size80}, At{145, Control::Size90}, At{189, Control::Size90},
                        At{191, Control::Size100}, At{235, Control::Size100}, At{237, Control::Size110}, At{281, Control::Size110}}) {
        Sim s;
        openMenu(s);
        const std::vector<Action> asked = s.click(at.x - 150, RowSize);
        check(asked.size() == 1 && asked[0].item == at.is, std::to_string(at.x).c_str(), __LINE__);
    }
    for (const float x : {97.f, 283.f}) {
        Sim s;
        openMenu(s);
        check(s.click(x - 150, RowSize).empty(), std::to_string(x).c_str(), __LINE__);
    }
}

void the_menus_timer_row_starts_a_timer_of_5_10_25_or_60_minutes_and_closes_it() {
    const struct { float x; int minutes; } chips[] = {{-29, 5}, {17, 10}, {63, 25}, {109, 60}};
    for (const auto& chip : chips) {
        Sim s;
        openMenu(s);
        CHECK(s.click(chip.x, RowTimer).empty());   // nothing for the app: the logic's own
        s.wait(1);
        check(s.f.front == Front::Music && s.f.look == Look::Slim && s.f.sign == Sign::Timer, "started", __LINE__);
        NEAR(s.f.timerLeft, chip.minutes * 60 - 1, 0);
        NEAR(s.f.timerShare, (chip.minutes * 60.0 - 1) / (chip.minutes * 60), .0001);
    }
    Sim s;   // a running one is replaced
    openMenu(s);
    s.click(109, RowTimer);
    s.wait(5);
    s.point(-70, 29);
    rightClick(s, -70, 29);
    s.wait(1);
    s.click(-29, RowTimer);
    s.wait(1);
    CHECK(s.f.timerLeft == 299);
}

void with_the_menu_open_the_wheel_does_nothing() {
    Sim s;
    openMenu(s);
    s.wheel(-120);
    CHECK(s.wait(.05).squish == 0);
    s.wheel();
    s.wait(1);
    CHECK(s.f.look == Look::Large && s.f.front == Front::Menu);
    rightClick(s, -70, 29);
    s.wait(1);
    CHECK(s.f.look == Look::Slim);  // and nothing was tucked away
}

void ctrl_on_the_menu_closes_it_and_no_right_click_opens_it_while_see_through() {
    Sim s;
    openMenu(s);
    s.point(0, RowPause);
    s.keys(true);
    s.wait(1);
    CHECK(s.logic.seeThrough() && s.f.look == Look::Slim && s.f.front == Front::Music);
    rightClick(s, 0, 29);
    s.wait(1);
    CHECK(s.f.front == Front::Music);
    s.point(0, 480);
    rightClick(s, -70, 29);
    s.wait(1);
    CHECK(s.f.front == Front::Menu);
}

// ---------------------------------------------------------------- two rare faults

void a_player_that_lost_its_content_does_not_open_again_by_itself() {
    Sim s = playing();
    s.openOn();
    CHECK(s.f.look == Look::Large);
    s.logic.music(Music::None, false, s.t);  // Spotify closes under the resting mouse
    s.wait(2);
    CHECK(s.f.look != Look::Large && s.f.front == Front::None);
    s.play();  // and comes back
    s.wait(2);
    CHECK(s.f.look == Look::Slim && s.f.front == Front::Music);
    s.point(-68, 29);  // a move opens it as ever
    s.wait(1);
    CHECK(s.f.look == Look::Large);
}

void a_press_whose_release_went_elsewhere_blocks_nothing() {
    Sim s = playing();
    s.point(-70, 29);
    s.press(-70, 29);
    s.cancel();  // another window took the mouse
    CHECK(s.f.pressed == Control::None);
    s.release(0, 29);
    CHECK(s.logic.actions().empty());
    s.point(-68, 29);
    s.wait(1);
    CHECK(s.f.look == Look::Large);
}

void the_line_stays_4_px_at_every_size() {
    for (const double k : {.8, .9, 1.0, 1.1}) {
        Sim s;
        s.logic.size(k, 0);
        s.logic.fullScreen(true, 0);  // the line
        s.wait(3);
        CHECK(s.f.look == Look::Strip);
        NEAR(s.f.h * k, 4, .01);
        NEAR(s.f.rBottom * k, 4, .01);
        NEAR(s.f.w, 120, .01);  // every other length is multiplied
    }
}

// ---------------------------------------------------------------- a question asked while the island was away

// The three ways it goes away, and back: full screen, tucked away by the wheel on its pill, paused from the menu.
struct Away { void (*go)(Sim&); void (*back)(Sim&); };
const Away Aways[] = {
    {[](Sim& s) { s.logic.fullScreen(true, s.t); }, [](Sim& s) { s.logic.fullScreen(false, s.t); }},
    {[](Sim& s) { s.point(-70, 29), s.wheel(), s.gone(); }, [](Sim& s) { s.point(-50, 5), s.wait(.1), s.wheel(-120), s.gone(); }},
    {[](Sim& s) { s.logic.pauseIsland(true, s.t); }, [](Sim& s) { s.logic.pauseIsland(false, s.t); }},
};

void a_question_asked_while_the_island_was_away_has_the_pill_when_it_is_back() {
    for (const Away& away : Aways)
        for (bool choice : {true, false}) {
            Sim s = choice ? chosen() : busy();
            if (!choice) s.pause();  // a moment ago: without a question the song would stay in front
            away.go(s);
            s.wait(1);
            s.tell({session("a", Needs, s.t)});
            s.wait(10);
            CHECK(s.f.look == Look::Strip);  // the line, for as long as it is away
            away.back(s);
            s.wait(2);
            CHECK(pillOf(s.f, Front::Claude));
            s.wait(3600);
            CHECK(pillOf(s.f, Front::Claude));  // until it is answered
            s.tell({session("a", Working, s.t)});
            s.wait(2);
            if (choice) CHECK(pillOf(s.f, Front::Music));
        }
}

void a_question_the_island_left_during_its_spark_has_the_pill_when_it_is_back() {
    for (const Away& away : Aways) {
        Sim s = chosen();
        s.tell({session("a", Needs, s.t)});
        s.wait(.4);
        away.go(s);
        s.wait(2);
        away.back(s);
        s.wait(2);
        CHECK(pillOf(s.f, Front::Claude));
    }
    Sim both = chosen();  // full screen is over before the pause is: still only the line, and the question still to come
    both.logic.fullScreen(true, both.t);
    both.logic.pauseIsland(true, both.t);
    both.tell({session("a", Needs, both.t)});
    both.logic.fullScreen(false, both.t);
    both.wait(2);
    CHECK(both.f.look == Look::Strip);
    both.play();
    both.wait(10);
    both.pause();
    both.logic.pauseIsland(false, both.t);
    both.wait(2);
    CHECK(pillOf(both.f, Front::Claude));
}

void a_question_waiting_for_the_menu_that_pauses_the_island_has_the_pill_afterwards() {
    Sim s = chosen();
    s.point(-70, 29);
    rightClick(s, -70, 29);
    s.wait(1);
    s.tell({session("a", Needs, s.t)});
    s.wait(2);
    const auto picked = s.click(0, RowPause);
    CHECK(picked.size() == 1 && picked[0].item == Control::Pause);
    s.logic.pauseIsland(true, s.t);  // what the app does with that choice
    s.gone();
    s.wait(10);
    s.logic.pauseIsland(false, s.t);
    s.wait(2);
    CHECK(pillOf(s.f, Front::Claude));
}

void a_question_put_aside_stays_aside_when_the_island_comes_back() {
    for (const Away& away : Aways) {
        Sim s = chosen();
        const Session asks = session("a", Needs, s.t);
        s.tell({asks});
        s.wait(10);
        s.click(SongCircle, 29.65f);
        s.point(0, 300);
        s.wait(2);
        away.go(s);
        s.wait(10);
        away.back(s);
        s.wait(2);
        CHECK(pillOf(s.f, Front::Music));
        away.go(s);
        s.wait(1);
        s.tell({asks, session("b", Needs, s.t)});  // a newly asked one does come
        s.wait(2);
        away.back(s);
        s.wait(2);
        CHECK(pillOf(s.f, Front::Claude));
    }
    Sim peek = busy();  // put aside while the island was away: the pill came out of the line, with Claude in it
    peek.pause();
    peek.to(40);
    peek.logic.fullScreen(true, peek.t);
    peek.tell({session("a", Needs, peek.t)});
    peek.point(-50, 5);
    peek.wait(1);
    peek.click(SongCircle, 29.65f);
    peek.gone();
    peek.wait(1);
    peek.logic.fullScreen(false, peek.t);
    peek.wait(2);
    CHECK(pillOf(peek.f, Front::Music));
}

void a_playing_song_is_as_before_when_the_island_comes_back() {
    for (const Away& away : Aways) {
        Sim s = chosen();
        s.play();
        s.wait(2);
        away.go(s);
        s.wait(1);
        s.tell({session("a", Needs, s.t)});
        s.wait(10);
        away.back(s);
        s.wait(2);
        CHECK(pillOf(s.f, Front::Music));
        s.pause();
        s.wait(10);
        CHECK(pillOf(s.f, Front::Music));  // a pause hands nothing over
        s.logic.fullScreen(false, s.t);  // nor does "no full screen" told again, as when the light behind changes
        s.wait(2);
        CHECK(pillOf(s.f, Front::Music));
        away.go(s);
        s.wait(1);
        away.back(s);
        s.wait(2);
        CHECK(pillOf(s.f, Front::Claude));  // it still has not had the pill: back again over a paused song, it does
    }
}

void coming_back_takes_no_open_player_and_opens_nothing() {
    Sim s = chosen();
    s.logic.fullScreen(true, s.t);
    s.tell({session("a", Needs, s.t)});
    s.point(-50, 5);
    s.openOn(-100, 29);
    s.logic.fullScreen(false, s.t);
    s.wait(30);
    CHECK(s.f.look == Look::Large && s.f.front == Front::Music);
    s.point(0, 300);
    s.wait(20);
    CHECK(pillOf(s.f, Front::Claude));

    Sim still = chosen();  // brought back by the wheel under a mouse that then lies still: Claude's pill, nothing opens
    Aways[1].go(still);
    still.tell({session("a", Needs, still.t)});
    still.wait(1);  // a new turn of the wheel
    still.point(-50, 5);
    still.wait(.1);
    still.wheel(-120);
    still.wait(5);
    CHECK(pillOf(still.f, Front::Claude));
}

void a_question_waiting_behind_a_player_that_is_tucked_away_has_not_had_the_pill() {
    Sim s = chosen();
    s.openOn(-100, 29);
    s.tell({session("a", Needs, s.t)});
    s.wait(2);
    s.wheel();  // its turn comes on the line, unseen, and the pause takes it away
    s.gone();
    s.wait(2);
    s.logic.pauseIsland(true, s.t);
    s.wait(1);
    s.logic.pauseIsland(false, s.t);
    Aways[1].back(s);
    s.wait(2);
    CHECK(pillOf(s.f, Front::Claude));
}

void a_finish_that_came_while_the_island_was_away_has_the_pill_when_it_is_back() {
    for (const Away& away : Aways) {
        Sim s = chosen();
        away.go(s);
        s.wait(1);
        s.tell({session("a", Done, s.t)});
        s.wait(10);
        CHECK(s.f.look == Look::Strip);
        away.back(s);
        s.wait(2);
        CHECK(pillOf(s.f, Front::Claude));
        s.wait(3600);
        CHECK(pillOf(s.f, Front::Claude));

        Sim spark = chosen();  // left during its spark
        spark.tell({session("a", Done, spark.t)});
        spark.wait(.4);
        away.go(spark);
        spark.wait(2);
        away.back(spark);
        spark.wait(2);
        CHECK(pillOf(spark.f, Front::Claude));

        Sim playing = busy();  // over a playing song nothing comes late
        away.go(playing);
        playing.tell({session("a", Done, playing.t)});
        playing.wait(20);
        away.back(playing);
        playing.wait(2);
        CHECK(pillOf(playing.f, Front::Music));
    }
    Sim paused = chosen();  // paused from the menu: nothing, not even the spark
    paused.logic.pauseIsland(true, paused.t);
    paused.tell({session("a", Done, paused.t)});
    CHECK(paused.f.spark >= .9f);
    paused.wait(20);
    CHECK(paused.f.look == Look::Strip && paused.f.spark >= .9f);
}

// The mouse is on the pause button before the finish. Every tenth of a second from 1 s before the spark to 2 s after the
// takeover would have been, a click there is still the song's.
void a_click_meant_for_the_song_never_opens_claude() {
    const double spark = 7;
    for (int i = -10; i <= 29; ++i) {
        Sim s = busy();
        const float x = s.f.left + s.f.w / 2;
        const auto finish = [&] { s.to(spark), s.tell({session("a", Done, spark)}); };
        s.point(x, 29);
        if (i >= 0) finish();
        s.to(spark + i / 10.0);
        s.logic.actions();
        s.press(x, 29);
        s.release(x, 29);
        CHECK(one(s.logic.actions(), Action::Toggle));
        if (i < 0) finish();
        s.wait(3);
        CHECK(one(s.click(x, 29), Action::Toggle));
    }
}

// and Claude has the pill, with its whole 8 s, once the mouse has left
void a_finish_waits_for_the_mouse_to_leave() {
    const auto check8 = [](Sim& s, int line) {
        s.point(0, 300);
        s.wait(.31);
        check(s.f.front == Front::Claude, "Claude has it once the mouse has left", line);
        const double from = s.t - .01;
        s.to(from + 7.95);
        check(s.f.front == Front::Claude, "for 8 s", line);
        s.to(from + 8.05);
        check(pillOf(s.f, Front::Music), "and no longer", line);
    };
    for (const float x : {-100.f, -22.f, 100.f}) {  // the song's cover, its pause button, Claude's circle
        Sim s = busy();
        s.point(x, 29);
        s.tell({session("a", Done, s.t)});
        s.wait(60);
        CHECK(s.f.front == Front::Music);  // on the cover the player has opened meanwhile
        check8(s, __LINE__);
    }

    Sim menu;  // closed with the mouse still there
    openMenu(menu);
    menu.tell({session("a", Done, menu.t)});
    menu.wait(2);
    rightClick(menu, -70, 29);
    menu.wait(3);
    CHECK(pillOf(menu.f, Front::Music));
    check8(menu, __LINE__);

    Sim held = busy();  // a button held, the mouse long gone from it
    held.point(-22, 29);
    held.press(-22, 29);
    held.point(0, 300);
    held.wait(1);
    held.tell({session("a", Done, held.t)});
    held.wait(20);
    CHECK(pillOf(held.f, Front::Music));
    held.release(0, 300);
    CHECK(held.logic.actions().empty());
    held.wait(.31);
    CHECK(pillOf(held.f, Front::Claude));

    Sim tucked = chosen();  // brought back by the wheel under the mouse
    Aways[1].go(tucked);
    tucked.tell({session("a", Done, tucked.t)});
    tucked.wait(1);
    tucked.point(-50, 5);
    tucked.wait(.1);
    tucked.wheel(-120);
    tucked.wait(5);
    CHECK(tucked.f.front == Front::Music);
    tucked.point(0, 300);
    tucked.wait(1);
    CHECK(pillOf(tucked.f, Front::Claude));

    // behind a question: when that goes, answered or its session with it, the finish waits like any other
    const Session asks = session("q", Needs, 5), ended = session("a", Done, 10);
    const auto behind = [&] {
        Sim s = busy();
        s.tell({asks, session("a", Working, 0)});
        s.to(10);
        s.tell({asks, ended});
        s.to(15);  // the question's 8 s are over, the finish's run on
        return s;
    };
    for (const float x : {-100.f, -22.f, 100.f}) {  // the player open on the cover, the pause button, Claude's circle
        for (const bool gone : {false, true}) {
            Sim s = behind();
            s.point(x, 29);
            s.wait(1);
            const Look look = s.f.look;
            if (gone) s.tell({ended});
            else s.tell({session("q", Working, s.t), ended});
            s.wait(.6);
            CHECK(s.f.look == look && s.f.front == Front::Music);
            if (x == -22) CHECK(one(s.click(x, 29), Action::Toggle));
            check8(s, __LINE__);
        }
    }

    Sim shut = behind();  // the menu, open as the question goes and closed with the mouse still there
    openMenu(shut);
    shut.tell({ended});
    shut.wait(1);
    rightClick(shut, -70, 29);
    shut.wait(3);
    CHECK(pillOf(shut.f, Front::Music));
    check8(shut, __LINE__);

    Sim quiet = chosen();  // over a paused song clicked to the front, a finish 100 s old
    const Session q = session("q", Needs, quiet.t);
    quiet.tell({q, session("a", Working, 0)});
    quiet.wait(2);
    quiet.click(SongCircle, 29.65f);  // the question put aside
    quiet.point(0, 300);
    quiet.wait(2);
    const Session old = session("a", Done, quiet.t);
    quiet.tell({q, old});
    quiet.wait(100);
    quiet.point(-22, 29);
    quiet.wait(.3);
    quiet.tell({session("q", Working, quiet.t), old});
    quiet.wait(.3);
    CHECK(pillOf(quiet.f, Front::Music));
    CHECK(one(quiet.click(-22, 29), Action::Toggle));
    quiet.point(0, 300);
    quiet.wait(.31);
    CHECK(pillOf(quiet.f, Front::Claude));

    Sim question = busy();  // a question takes the pill under the mouse as before
    question.point(-22, 29);
    question.tell({session("a", Needs, question.t)});
    question.wait(2);
    CHECK(pillOf(question.f, Front::Claude));

    Sim lay = busy();  // a mouse that only lay there holds nothing, but a click as the pill changes opens no conversation
    lay.logic.pointerSeen(-22, 29);
    lay.tell({session("a", Done, lay.t)});
    lay.wait(.95);
    lay.press(-22, 29);
    lay.release(-22, 29);
    CHECK(lay.logic.actions().empty());
}

void run(void (*body)(), const char* name) {
    test = name;
    body();
}
#define RUN(t) run(t, #t)

// ---------------------------------------------------------------- WhatsApp

void chat(Sim& s, unsigned arrived, bool unread = true) {
    s.logic.chat(arrived, unread, s.t);
    s.f = s.logic.step(s.t);
}

bool opens(const std::vector<Action>& a) { return a.size() == 1 && a[0].kind == Action::OpenWhatsApp; }

void the_circles_sign_is_whatsapps_until_it_has_faded() {
    Sim s = busy();
    CHECK(s.f.sign == Sign::None);
    chat(s, 1);
    s.wait(7);  // its pill has been and gone
    CHECK(s.f.sign == Sign::Chat);
    chat(s, 1, false);  // read: it fades, and is still WhatsApp's while it does
    s.wait(.05);
    CHECK(s.f.sign == Sign::Chat && s.f.circleSign > 0 && s.f.circleSign < 1);
    s.wait(2);
    CHECK(s.f.sign == Sign::None);
    NEAR(s.f.circleSign, 0, .001);
}

void a_message_sparks_once_and_the_circle_is_whatsapps() {
    Sim s = busy();
    NEAR(s.f.circleSign, 0, .001);
    chat(s, 1);
    CHECK(s.f.spark < .1f);
    s.wait(.3);
    NEAR(s.f.circleSign, 0, .001);  // its pill comes first
    CHECK(s.f.front == Front::Music && s.f.split > .99f);
    s.wait(.7);  // the spark is over
    for (int i = 0; i < 40; ++i) {
        s.wait(.5);
        CHECK(s.f.spark >= .9f);
    }
    NEAR(s.f.circleSign, 1, .001);

    Sim m = playing();  // only a song: the circle comes out for it
    NEAR(m.f.split, 0, .001);
    chat(m, 1);
    m.wait(7);
    CHECK(m.f.front == Front::Music);
    NEAR(m.f.split, 1, .001);
    NEAR(m.f.circleSign, 1, .001);
    NEAR(circleX(m.f), 100.25, .05);

    Sim c = busy(false);  // only Claude: the same, and WhatsApp's from the first that is seen of it
    NEAR(c.f.split, 0, .001);
    chat(c, 1);
    c.wait(2);  // its pill
    while (c.f.split < .16f && c.t < 13) c.wait(1.0 / 120);
    NEAR(c.f.circleSign, 1, .001);
    c.wait(2);
    CHECK(c.f.front == Front::Claude);
    NEAR(c.f.split, 1, .001);
}

void another_message_sparks_again_but_never_within_5_s_of_whatsapps_last() {
    Sim s = busy();
    chat(s, 1);  // at 5
    s.to(7);
    chat(s, 2);
    CHECK(s.f.spark >= .9f);
    s.to(9.9);
    chat(s, 3);
    CHECK(s.f.spark >= .9f);
    s.to(10.1);
    chat(s, 4);
    CHECK(s.f.spark < .01f);

    Sim c = busy();  // and none while one runs: Claude's is not started again
    c.tell({session("a", Needs, c.t)});
    c.to(5.5);
    chat(c, 1);
    NEAR(c.f.spark, .5, .02);
}

void a_waiting_question_keeps_claudes_orange_circle() {
    Sim s = busy();
    s.tell({session("a", Needs, s.t)});
    s.wait(2);
    CHECK(s.f.front == Front::Claude);
    chat(s, 1);
    s.wait(1);
    NEAR(s.f.circleSign, 1, .001);  // the question is in the pill: the song's circle is WhatsApp's
    s.to(16);
    CHECK(s.f.front == Front::Music);
    NEAR(s.f.circleSign, 0, .001);  // the music is back, and the circle is Claude's orange one
    NEAR(s.f.split, 1, .001);
    s.tell({session("a", Working, s.t)});
    s.wait(1);
    NEAR(s.f.circleSign, 1, .001);  // answered, and it still waits

    Sim o = busy();  // a message while the circle is orange: the spark, and no more
    o.tell({session("a", Needs, o.t)});
    o.to(20);
    chat(o, 1);
    CHECK(o.f.spark < .9f);
    o.wait(2);
    NEAR(o.f.circleSign, 0, .001);

    Sim c = busy(false);  // a question with no song: a circle of WhatsApp's beside it
    c.tell({session("a", Needs, c.t)});
    c.wait(2);
    chat(c, 1);
    c.wait(2);
    CHECK(c.f.front == Front::Claude);
    NEAR(c.f.split, 1, .001);
    NEAR(c.f.circleSign, 1, .001);
}

void working_and_done_give_the_circle_to_whatsapp_and_have_it_back() {
    Sim s = busy();
    chat(s, 1);
    s.wait(1);
    s.tell({session("a", Done, s.t)});
    s.wait(2);
    CHECK(s.f.front == Front::Claude);
    NEAR(s.f.circleSign, 1, .001);
    s.to(20);
    CHECK(s.f.front == Front::Music);
    NEAR(s.f.circleSign, 1, .001);
    chat(s, 1, false);
    s.wait(1);
    NEAR(s.f.circleSign, 0, .001);  // Claude's green circle again
    NEAR(s.f.split, 1, .001);
}

void a_click_on_whatsapps_circle_opens_it_and_nothing_else() {
    Sim s = busy();
    chat(s, 1);
    s.wait(7);
    CHECK(opens(s.click(circleX(s.f), 29.65f)));
    s.wait(2);
    CHECK(s.f.front == Front::Music);  // no swap
    NEAR(s.f.circleSign, 0, .001);     // what it was
    NEAR(s.f.split, 1, .001);
    s.gone();
    chat(s, 1);  // still unread, says the caller: nothing waits all the same
    s.wait(1);
    NEAR(s.f.circleSign, 0, .001);
    chat(s, 2);
    s.wait(7);
    NEAR(s.f.circleSign, 1, .001);

    Sim m = playing();  // nothing for the circle: it goes back in, as WhatsApp's to the last
    chat(m, 1);
    m.wait(7);
    CHECK(opens(m.click(circleX(m.f), 29.65f)));
    while (m.f.split > .5f && m.t < 12) m.wait(1.0 / 120);
    NEAR(m.f.circleSign, 1, .001);
    m.wait(2);
    NEAR(m.f.split, 0, .001);
    NEAR(m.f.left, -96.5, .05);

    Sim c = busy();  // Claude put in front by its circle stays there
    c.click(circleX(c.f), 29.65f);
    c.wait(2);
    CHECK(c.f.front == Front::Claude);
    c.gone();  // or the circle would wait for the mouse to leave it
    chat(c, 1);
    c.wait(7);
    CHECK(opens(c.click(circleX(c.f), 29.65f)));
    c.wait(2);
    CHECK(c.f.front == Front::Claude);

    Sim d = busy();  // and a Done keeps the pill for its 8 s
    d.tell({session("a", Done, d.t)});
    d.wait(2);
    chat(d, 1);
    d.wait(.5);
    CHECK(opens(d.click(circleX(d.f), 29.65f)));
    d.wait(1);
    CHECK(d.f.front == Front::Claude);
}

void read_elsewhere_ends_the_waiting() {
    Sim s = playing();
    chat(s, 1);
    s.wait(7);
    NEAR(s.f.split, 1, .001);
    s.logic.actions();
    chat(s, 1, false);
    s.wait(2);
    CHECK(s.logic.actions().empty());
    NEAR(s.f.split, 0, .001);
    chat(s, 1);  // only a new message counts
    s.wait(2);
    NEAR(s.f.split, 0, .001);
}

void with_nothing_else_on_whatsapps_own_pill_comes_for_5_s() {
    Sim s;
    s.to(2);
    chat(s, 1);
    CHECK(s.f.spark < .1f);
    s.to(2.8);
    CHECK(s.f.look == Look::Slim && s.f.front == Front::None);  // the spark first
    s.to(3);
    CHECK(s.f.look == Look::Slim && s.f.front == Front::Chat);
    s.to(5);
    NEAR(s.f.w, kChatPill, .1);
    NEAR(s.f.split, 0, .001);
    CHECK(s.f.slimChat.opacity > .99f && s.f.slimNone.opacity == 0);
    NEAR(s.logic.nextWake(5), 7.9, .01);  // the loop may sleep until then
    s.to(7.8);
    CHECK(s.f.front == Front::Chat);
    s.to(8);
    CHECK(s.f.look == Look::Slim && s.f.front == Front::None);
    s.wait(2);
    NEAR(s.f.h, 36.7, .01);
    NEAR(s.f.slimChat.opacity, 0, .001);

    s.logic.fullScreen(true, s.t);
    s.wait(1);
    s.point(0, 5);  // the line brings this pill, not the empty one
    s.wait(1);
    CHECK(s.f.look == Look::Slim && s.f.front == Front::Chat);
    s.point(0, 29);
    s.wait(3);
    CHECK(s.f.look == Look::Slim && s.f.front == Front::Chat);  // never large
    CHECK(opens(s.click(-30, 29)));
    s.wait(2);
    CHECK(s.f.look == Look::Strip);  // not the empty pill under the mouse
    s.gone();
    s.point(0, 5);
    s.wait(1);
    CHECK(s.f.look == Look::Slim && s.f.front == Front::None);

    Sim e;  // at the other end too, and while it came out by itself
    chat(e, 1);
    e.wait(2);
    CHECK(opens(e.click(30, 29)));
    e.wait(1);
    CHECK(e.f.look == Look::Slim && e.f.front == Front::None);

    Sim a;  // another message from the same person while it is out does not keep it
    a.to(2);
    chat(a, 1);
    a.to(7);
    chat(a, 2);
    a.to(7.8);
    CHECK(a.f.front == Front::Chat);
    a.to(8);
    CHECK(a.f.look == Look::Slim && a.f.front == Front::None);
}

void a_song_or_a_session_takes_the_pill_and_whatsapp_has_the_circle() {
    Sim m;
    chat(m, 1);
    m.wait(2);
    m.play();
    m.wait(5);  // once its 5 s are over
    CHECK(m.f.front == Front::Music);
    NEAR(m.f.split, 1, .001);
    NEAR(m.f.circleSign, 1, .001);

    Sim c;
    chat(c, 1);
    c.wait(2);
    c.tell({session("a", Working, c.t)});
    c.wait(5);
    CHECK(c.f.front == Front::Claude);
    NEAR(c.f.split, 1, .001);
    NEAR(c.f.circleSign, 1, .001);

    Sim u;  // but not from under the mouse
    chat(u, 1);
    u.wait(2);
    u.point(0, 29);
    u.play();
    u.wait(2);
    CHECK(u.f.front == Front::Chat);
    NEAR(u.f.split, 0, .001);
    u.point(0, 200);
    u.wait(2);
    CHECK(u.f.front == Front::Music);
    NEAR(u.f.circleSign, 1, .001);

    Sim p;  // a paused song that has gone to the line is not on
    p.play();
    p.pause();
    p.to(40);
    chat(p, 1);
    p.wait(2);
    CHECK(p.f.front == Front::Chat);
    p.point(0, 29);
    p.wait(1);
    CHECK(p.f.front == Front::Chat);  // nor does it come back under the mouse
    p.point(0, 200);
    p.wait(.1);
    CHECK(p.f.front == Front::Chat);  // or as the mouse goes
    p.gone();
    p.wait(8);
    CHECK(p.f.look == Look::Slim && p.f.front == Front::None);
    p.logic.fullScreen(true, p.t);
    p.wait(1);
    p.point(0, 5);  // from the line it does, and WhatsApp has the circle
    p.wait(2);
    CHECK(p.f.front == Front::Music);
    NEAR(p.f.circleSign, 1, .001);
}

void full_screen_and_the_wheel_see_only_the_spark() {
    Sim s;
    s.logic.fullScreen(true, 0);
    s.play();
    s.to(2);
    chat(s, 1);
    CHECK(s.f.spark < .1f);
    for (double t = 3; t < 12; t += .5) {
        s.to(t);
        CHECK(s.f.look == Look::Strip && s.f.spark >= .9f);
    }
    s.logic.fullScreen(false, s.t);
    s.wait(.01);
    CHECK(s.f.spark >= .9f);  // no late one
    s.wait(2);
    NEAR(s.f.split, 1, .001);
    NEAR(s.f.circleSign, 1, .001);

    Sim n;  // with nothing on, no pill afterwards
    n.logic.fullScreen(true, 0);
    n.to(2);
    chat(n, 1);
    n.wait(1);
    n.logic.fullScreen(false, n.t);
    for (int i = 0; i < 12; ++i) {
        n.wait(.5);
        CHECK(n.f.look == Look::Slim && n.f.front == Front::None);
    }

    Sim o;  // one that was out goes, and does not come back
    chat(o, 1);
    o.wait(2);
    CHECK(o.f.front == Front::Chat);
    o.logic.fullScreen(true, o.t);
    o.wait(1);
    CHECK(o.f.look == Look::Strip);
    o.logic.fullScreen(false, o.t);
    o.wait(.5);
    CHECK(o.f.look == Look::Slim && o.f.front == Front::None);

    Sim w;  // tucked away by the wheel
    w.point(0, 5);
    w.wait(1);
    w.wheel();
    w.gone();
    w.wait(2);
    chat(w, 1);
    CHECK(w.f.spark < .1f);
    for (int i = 0; i < 12; ++i) {
        w.wait(.5);
        CHECK(w.f.look == Look::Strip);
    }
}

void paused_from_the_menu_a_message_does_nothing_until_resumed() {
    for (bool song : {true, false}) {
        Sim s;
        if (song) s.play();
        s.to(2);
        s.logic.pauseIsland(true, s.t);
        chat(s, 1);
        CHECK(s.f.spark >= .9f);
        s.wait(3);
        CHECK(s.f.look == Look::Strip);
        s.logic.pauseIsland(false, s.t);
        s.wait(.01);
        CHECK(s.f.spark >= .9f);
        s.wait(2);
        CHECK(s.f.spark >= .9f);
        if (song) NEAR(s.f.circleSign, 1, .001), NEAR(s.f.split, 1, .001);
        else {
            CHECK(s.f.look == Look::Slim && s.f.front == Front::None);
            s.logic.fullScreen(true, s.t);
            s.wait(1);
            s.point(0, 5);
            s.wait(1);
            CHECK(s.f.front == Front::Chat);
        }
    }
}

void an_open_card_or_menu_stays_and_the_circle_is_whatsapps_after_it() {
    for (int what = 0; what < 3; ++what) {  // the player, Claude's card, the menu
        Sim s = what == 1 ? busy(false) : busy();
        if (what == 2) s.logic.rightClick(-100, 29, false, s.t), s.wait(2);
        else s.openOn(-100);  // the cover or the name: no button
        const Front front = what == 0 ? Front::Music : what == 1 ? Front::Claude : Front::Menu;
        CHECK(s.f.look == Look::Large && s.f.front == front);
        chat(s, 1);
        CHECK(s.f.spark < .1f);
        s.wait(1);
        CHECK(s.f.look == Look::Large && s.f.front == front);
        s.gone();
        s.wait(7);
        CHECK(s.f.look == Look::Slim);
        NEAR(s.f.split, 1, .001);
        NEAR(s.f.circleSign, 1, .001);
    }

    Sim k;  // a card whose session goes does not turn into a large card of WhatsApp's
    k.tell({session("a", Working, k.t)});
    k.wait(1);
    k.openOn(-100);
    chat(k, 1);
    k.wait(1);  // its pill waits for the card
    CHECK(k.f.look == Look::Large && k.f.front == Front::Claude);
    k.tell({});
    k.wait(1);
    CHECK(k.f.look == Look::Slim && k.f.front == Front::Chat);
}

void nothing_under_the_mouse_is_exchanged_as_a_message_comes_or_goes() {
    Sim s = busy();  // on the circle: it changes once the mouse has left it
    const float x = circleX(s.f);
    s.point(x, 29.65f);
    s.wait(1);
    chat(s, 1);
    CHECK(s.f.spark < .1f);
    s.wait(2);
    NEAR(s.f.circleSign, 0, .001);
    s.point(0, 29);  // still on the pill
    s.wait(1);
    NEAR(s.f.circleSign, 1, .001);

    Sim c = busy();  // and the click there is still the swap
    c.point(x, 29.65f);
    c.wait(1);
    chat(c, 1);
    c.wait(1);
    CHECK(c.click(x, 29.65f).empty());
    c.wait(2);
    CHECK(c.f.front == Front::Claude);

    Sim m = playing();  // a circle that would push the pill from under the mouse comes afterwards
    m.point(40, 29);
    m.wait(1);
    chat(m, 1);
    m.wait(2);
    NEAR(m.f.split, 0, .001);
    NEAR(m.f.left, -96.5, .05);
    m.point(40, 200);
    m.wait(7);
    NEAR(m.f.split, 1, .001);

    m.point(circleX(m.f), 29.65f);  // and one that is under the mouse is not taken away
    m.wait(1);
    chat(m, 1, false);
    m.wait(2);
    NEAR(m.f.split, 1, .001);
    NEAR(m.f.circleSign, 1, .001);
    m.gone();
    m.wait(2);
    NEAR(m.f.split, 0, .001);

    Sim h;  // the empty pill under the mouse is not exchanged for WhatsApp's
    h.point(0, 5);
    h.wait(1);
    h.point(0, 29);
    h.wait(1);
    chat(h, 1);
    h.wait(2);
    CHECK(h.f.look == Look::Large && h.f.front == Front::None);   // its own card, which the resting mouse opened

    // the circle goes from under the mouse, its session ended or Spotify closed: none comes back there as WhatsApp's
    // until the mouse has left that spot
    for (const bool songGoes : {false, true}) {
        Sim g = busy();
        if (songGoes) g.tell({session("a", Needs, g.t)});  // the question in the pill, the song's circle beside it
        g.wait(3);
        const float on = circleX(g.f);
        g.point(on, 29.65f);
        g.wait(1);
        chat(g, 1);
        g.wait(1);
        if (songGoes) g.logic.music(Music::None, false, g.t);
        else g.tell({});
        for (int i = 0; i < 30; ++i) {
            g.wait(.1);
            NEAR(g.f.circleSign, 0, .001);
        }
        CHECK(g.click(on, 29.65f).empty());
        CHECK(g.logic.pointerMatters());  // or nothing would tell of it leaving
        if (!songGoes) {  // a session that starts then has its own circle there, and it stays its own
            g.tell({session("b", Working, g.t)});
            g.wait(2);
            NEAR(g.f.split, 1, .001);
            NEAR(g.f.circleSign, 0, .001);
        }
        g.point(on, 200);
        g.wait(2);
        NEAR(g.f.split, 1, .001);
        NEAR(g.f.circleSign, 1, .001);
        CHECK(!g.logic.pointerMatters());
    }
}

void a_song_that_ends_under_the_mouse_leaves_the_empty_pill_and_no_circle_comes_there() {
    Sim s = playing();
    chat(s, 1);
    s.wait(7);
    s.point(-42, 29);  // between two buttons, where the empty pill will be too
    s.wait(1);
    s.logic.music(Music::None, false, s.t);
    s.wait(1);
    CHECK(s.f.look == Look::Slim && s.f.front == Front::None);  // not WhatsApp's in its place
    s.tell({session("a", Working, s.t)});
    s.wait(2);
    CHECK(s.f.front == Front::Claude);
    NEAR(s.f.split, 1, .001);  // the circle it had stays: none goes from under the mouse either
    s.gone();
    s.wait(2);
    NEAR(s.f.split, 1, .001);
    NEAR(s.f.circleSign, 1, .001);

    Sim o = playing();  // nor when the empty pill is too narrow to reach the mouse
    chat(o, 1);
    o.wait(7);
    o.point(-100, 29);
    o.wait(1);
    o.logic.music(Music::None, false, o.t);
    for (int i = 0; i < 10; ++i) {
        o.wait(.1);
        CHECK(o.f.front == Front::None);
    }
    o.wait(1);
    CHECK(o.f.look == Look::Slim && o.f.front == Front::None);
}

void with_reduced_motion_a_message_sparks_and_fades_over() {
    Sim s = busy();
    s.logic.reducedMotion(true);
    chat(s, 1);
    CHECK(s.f.spark < .1f);
    s.wait(1.1);  // the spark, then its pill at once
    CHECK(s.f.front == Front::Chat);
    NEAR(s.f.slimChat.opacity, 1, .001);
    s.wait(5);
    NEAR(s.f.circleSign, 1, .001);
}

}  // namespace

// ---------------------------------------------------------------- what is blue pulsates

// Claude Code's own: 1, .72 and 1 again every 2.8 s, CSS's "ease-in-out" (.42, 0, .58, 1) for each half by itself
void what_is_blue_pulsates_every_2_8_s_on_the_logics_clock() {
    Sim s;
    s.tell({session("a", Working, 0)});
    NEAR(s.f.pulse, 1, .001);
    // a quarter of a half is .129 of the way there on that curve, not a quarter
    for (auto [at, strength] : {std::pair{.35, .9638}, {.7, .86}, {1.4, .72}, {2.1, .86}, {2.45, .9638}, {2.8, 1.0}, {4.2, .72}})
        NEAR(s.to(at).pulse, strength, .001);
}

constexpr double PulseStep = 1.0 / 15;   // how often it wakes for the pulse alone

// a paused song in front, the working session's ring beside it: for 30 s after the pause
Sim ringBesideASong() {
    Sim s = busy();
    s.pause();
    s.wait(3);
    return s;
}

void it_wakes_15_times_a_second_while_something_blue_can_be_seen() {
    Sim pill;  // the slim pill's word
    pill.tell({session("a", Working, .25)});
    pill.to(3);
    CHECK(pill.f.look == Look::Slim && pill.f.front == Front::Claude);
    NEAR(pill.logic.nextWake(3), 3 + PulseStep, 1e-9);
    pill.openOn(-100, 29);  // the card
    CHECK(pill.f.look == Look::Large);
    pill.to(7.5);
    NEAR(pill.logic.nextWake(7.5), 7.5 + PulseStep, 1e-9);
    pill.to(8.22);
    NEAR(pill.logic.nextWake(8.22), 8.25, 1e-9);  // the second of its times comes first

    Sim ring = ringBesideASong();
    CHECK(ring.f.front == Front::Music && ring.f.split > .99f);
    NEAR(ring.logic.nextWake(ring.t), ring.t + PulseStep, 1e-9);

    // behind a question: the pill's words are orange, the card's row is blue
    Sim second;
    second.tell({session("a", Working, 0), session("b", Needs, 0)});
    second.to(3);
    second.openOn(-100, 29);
    second.wait(1.2);
    CHECK(second.f.look == Look::Large);
    NEAR(second.logic.nextWake(second.t), second.t + PulseStep, 1e-9);
}

void it_is_not_woken_for_the_pulse_while_nothing_blue_can_be_seen() {
    const auto pill = [] {  // the slim pill with its blue word
        Sim s;
        s.tell({session("a", Working, 0)});
        s.to(3);
        return s;
    };

    Sim tucked = pill();  // tucked away into the line
    tucked.point(0, 29);
    tucked.wheel(120);
    tucked.gone();
    tucked.wait(3);
    CHECK(tucked.f.look == Look::Strip);
    CHECK(tucked.logic.nextWake(tucked.t) == INFINITY);
    tucked.point(0, 2);  // the mouse on the line brings it out, and with it the blue
    tucked.wait(2);
    CHECK(tucked.f.look == Look::Slim);
    NEAR(tucked.logic.nextWake(tucked.t), tucked.t + PulseStep, 1e-9);

    Sim full = pill();
    full.logic.fullScreen(true, full.t);
    full.wait(3);
    CHECK(full.f.look == Look::Strip);
    CHECK(full.logic.nextWake(full.t) == INFINITY);

    Sim paused = pill();  // paused from the menu
    paused.logic.pauseIsland(true, paused.t);
    paused.wait(3);
    CHECK(paused.f.look == Look::Strip);
    CHECK(paused.logic.nextWake(paused.t) == INFINITY);

    Sim menu = pill();  // the menu in the pill's place
    menu.logic.rightClick(0, 29, false, menu.t);
    menu.wait(2);
    CHECK(menu.f.front == Front::Menu);
    CHECK(menu.logic.nextWake(menu.t) == INFINITY);

    // beside a song: WhatsApp's circle instead of the ring, or no circle at all. Then it wakes for the pause's end, as ever
    Sim theirs = ringBesideASong();
    const double since = theirs.t - 3;
    chat(theirs, 1);
    theirs.wait(9);
    CHECK(theirs.f.front == Front::Music && theirs.f.circleSign > .99f);
    NEAR(theirs.logic.nextWake(theirs.t), since + 30, 1e-9);
    Sim alone = playing();
    alone.pause();
    alone.wait(3);
    CHECK(alone.f.split < .01f);
    NEAR(alone.logic.nextWake(alone.t), alone.t - 3 + 30, 1e-9);

    Sim player = ringBesideASong();  // the large player: it has no circle
    player.openOn(-100, 29);
    CHECK(player.f.look == Look::Large && player.f.front == Front::Music);
    CHECK(player.logic.nextWake(player.t) == INFINITY);

    Sim done;
    done.tell({session("a", Done, 0)});
    done.to(10);
    CHECK(done.f.look == Look::Slim && done.f.front == Front::Claude);
    CHECK(done.logic.nextWake(done.t) == INFINITY);

    Sim still;  // Windows' animations off: the blue is steady, at full strength
    still.logic.reducedMotion(true);
    still.tell({session("a", Working, 0)});
    for (double at : {1.4, 3.0}) {
        NEAR(still.to(at).pulse, 1, 0);
        CHECK(still.logic.nextWake(at) == INFINITY);
    }
}

// ---------------------------------------------------------------- Claude's card: Allow and Deny, the answer, the limits

// The card's left edge is at -204, its top at 11.3. The middles of Deny and Allow, under `lines` lines.
constexpr float DenyX = -204 + 23.5f + 88.25f, AllowX = -204 + 208 + 88.25f;
float answerY(int lines) { return 11.3f + claudeRows(lines) + 22; }

Session request(unsigned id, bool canAllow = true) {
    Session s = session("a", Needs, 0);
    s.request = id;
    s.canAllow = canAllow;
    return s;
}

// what the renderer says of the card: the lines of the first session's text, the other sessions, the limits at its end
Metrics measured(const Session& first, int lines, int others = 0, bool limit = false) {
    const CardTop top = cardTop(first, lines);
    Metrics m;
    m.claudeLines = lines;
    m.claudeLimit = limit;
    m.claudeLarge = claudeHeight(top.lines, others, top.buttons(), limit);
    return m;
}

// rest on the pill until the card is open and has this instant come to lie still
void openCard(Sim& s) {
    s.point(0, 29);
    s.wait(.3);
    while (s.logic.nextWake(s.t) <= s.t) s.wait(1.0 / 60);
}

Sim asking(int lines = 1, bool canAllow = true, unsigned id = 7) {
    Sim s;
    s.logic.metrics(measured(request(id, canAllow), lines));
    s.tell({request(id, canAllow)});
    s.to(2);
    openCard(s);
    return s;
}

// a press and a release where the pointer is taken to be; real: from the hardware
std::vector<Action> pressRelease(Sim& s, float x, float y, bool press = true, bool release = true) {
    s.logic.actions();
    s.logic.press(x, y, s.t, press);
    s.wait(.15);   // a hand holds the button for a moment, and frames run meanwhile
    s.logic.release(x, y, s.t, release);
    s.f = s.logic.step(s.t);
    return s.logic.actions();
}

// the owner's hand: a move onto it, and a click
std::vector<Action> hand(Sim& s, float x, float y) {
    s.point(x, y);
    s.wait(.05);
    return pressRelease(s, x, y);
}

bool answered(const std::vector<Action>& a, Action::Kind kind, unsigned id) {
    return a.size() == 1 && a[0].kind == kind && a[0].session == "a" && a[0].request == id;
}

void the_card_with_buttons_and_limits_is_as_high_as_what_is_on_it() {
    NEAR(claudeHeight(1, 0, true), 175, 0);   // the buttons take 56
    NEAR(claudeHeight(8, 0, true), 308, 0);
    NEAR(claudeHeight(8, 4, true), 433, 0);   // the most there can be: the stage is 480 high
    NEAR(claudeHeight(0, 0, false, true), 113, 0);   // the limits take 30
    NEAR(claudeHeight(3, 2, false, true), 252, 0);
    const CardTop eight = cardTop(request(7), 8), nine = cardTop(request(7), 9), plain = cardTop(request(0), 5);
    CHECK(eight.lines == 8 && eight.deny && eight.allow);
    CHECK(nine.lines == 8 && nine.deny && !nine.allow);
    CHECK(plain.lines == 3 && !plain.deny && !plain.allow);
    const MenuBox deny = answerBox(Control::Deny, eight), allow = answerBox(Control::Allow, eight);
    NEAR(deny.x, 23.5, 0);
    NEAR(deny.w, 176.5, 0);
    NEAR(deny.h, 44, 0);
    NEAR(deny.y, claudeRows(8), 0);
    NEAR(allow.x, deny.x + deny.w + 8, 0);
    NEAR(allow.x + allow.w, 408 - 23.5, 0);
    NEAR(answerBox(Control::Deny, nine).w, 408 - 47, 0);   // alone it has the whole width
}

void a_click_of_the_hand_on_allow_or_deny_answers_the_request_shown() {
    for (const int lines : {1, 8}) {
        Sim a = asking(lines);
        NEAR(a.f.h, claudeHeight(lines, 0, true), .05);
        a.wait(.6);
        CHECK(answered(hand(a, AllowX, answerY(lines)), Action::Allow, 7));
        Sim d = asking(lines);
        d.wait(.6);
        CHECK(answered(hand(d, DenyX, answerY(lines)), Action::Deny, 7));
    }
}

// the move, the press and the release each have to be the hardware's
void allow_takes_nothing_that_is_not_from_the_hardware() {
    const float y = answerY(1);
    const struct { bool move, press, release; } cases[] = {{true, true, true}, {false, true, true}, {true, false, true}, {true, true, false}};
    for (const auto c : cases) {
        Sim s = asking();
        s.wait(.6);
        s.logic.pointer(AllowX, y, s.t, c.move);
        s.wait(.05);
        const auto a = pressRelease(s, AllowX, y, c.press, c.release);
        CHECK(c.move && c.press && c.release ? answered(a, Action::Allow, 7) : a.empty());
    }
}

void a_button_arms_half_a_second_after_it_came_to_rest() {
    const float y = answerY(1);
    Sim early = asking();
    early.wait(.4);
    CHECK(hand(early, AllowX, y).empty());
    Sim late = asking();
    late.wait(.52);
    CHECK(answered(hand(late, AllowX, y), Action::Allow, 7));
}

void a_button_needs_a_hardware_move_over_it_since_it_armed() {
    const float y = answerY(1);
    Sim s = asking();
    s.wait(.1);
    s.point(AllowX, y);   // there before it armed
    s.wait(1);
    CHECK(pressRelease(s, AllowX, y).empty());
    s.point(AllowX, y);   // Windows reports a still pointer again: no move
    CHECK(pressRelease(s, AllowX, y).empty());
    s.point(AllowX + 1, y);
    CHECK(answered(pressRelease(s, AllowX + 1, y), Action::Allow, 7));

    Sim d = asking();   // a move over Deny is none over Allow
    d.wait(.6);
    d.point(DenyX, y);
    CHECK(pressRelease(d, AllowX, y).empty());
    CHECK(answered(hand(d, AllowX, y), Action::Allow, 7));

    Sim lost = asking();   // the screen locks: the pointer is gone, and with it the move it had made
    lost.wait(.6);
    lost.point(AllowX, y);
    lost.logic.pointerGone(lost.t);
    lost.logic.pointer(AllowX, y, lost.t, false);   // read again, where it was
    CHECK(pressRelease(lost, AllowX, y).empty());
    CHECK(answered(hand(lost, AllowX + 1, y), Action::Allow, 7));
}

void a_pointer_a_program_moved_onto_a_button_arms_nothing() {
    const float y = answerY(1);
    Sim s = asking();
    s.wait(.6);
    s.logic.pointer(AllowX, y, s.t, false);
    CHECK(pressRelease(s, AllowX, y).empty());
    s.point(AllowX + 1, y);                  // the hand is on Allow
    s.logic.pointer(0, 29, s.t, false);      // a program takes the pointer away
    s.logic.pointer(AllowX, y, s.t, false);  // and back
    CHECK(pressRelease(s, AllowX, y).empty());
    // the island's own look at the pointer may come before the window's report of the same move
    s.logic.pointer(AllowX - 5, y, s.t, false);
    s.logic.pointer(AllowX - 5, y, s.t, true);
    CHECK(answered(pressRelease(s, AllowX - 5, y), Action::Allow, 7));
}

void press_and_release_must_be_on_the_same_button() {
    const float y = answerY(1);
    Sim s = asking();
    s.wait(.6);
    s.logic.actions();
    s.point(AllowX, y);
    s.press(AllowX, y);
    s.point(DenyX, y);
    s.release(DenyX, y);
    CHECK(s.logic.actions().empty());
    s.point(0, 29);
    s.press(0, 29);
    s.point(AllowX + 2, y);
    s.release(AllowX + 2, y);
    CHECK(s.logic.actions().empty());
    CHECK(answered(hand(s, AllowX, y), Action::Allow, 7));
}

void a_click_never_answers_another_request() {
    const float y = answerY(1);
    Sim s = asking();   // armed, and then the request is another
    s.wait(.6);
    s.point(AllowX, y);
    s.tell({request(8)});
    CHECK(pressRelease(s, AllowX, y).empty());
    s.wait(.2);
    CHECK(hand(s, AllowX + 1, y).empty());   // it has its own half second
    s.wait(.2);
    CHECK(answered(hand(s, AllowX, y), Action::Allow, 8));

    Sim held = asking();   // it changes while the button is down
    held.wait(.6);
    held.point(AllowX, y);
    held.logic.actions();
    held.press(AllowX, y);
    held.tell({request(8)});
    held.release(AllowX, y);
    CHECK(held.logic.actions().empty());

    Sim gone = asking();   // answered in Claude
    gone.wait(.6);
    gone.point(AllowX, y);
    gone.tell({request(0)});
    CHECK(pressRelease(gone, AllowX, y).empty());

    Sim next = asking();   // a new question: while its spark runs the card still has the old one, which has gone
    next.wait(.6);
    Session second = request(8);
    second.since = next.t;
    next.tell({second});
    next.wait(.1);
    CHECK(hand(next, AllowX, y).empty());
    next.wait(1.5);
    CHECK(answered(hand(next, AllowX + 1, y), Action::Allow, 8));
}

void without_the_whole_text_there_is_no_allow() {
    // where Allow would be, Deny alone lies
    Sim nine = asking(9);
    nine.wait(.6);
    CHECK(answered(hand(nine, AllowX, answerY(8)), Action::Deny, 7));
    Sim never = asking(1, false);
    never.wait(.6);
    CHECK(answered(hand(never, AllowX, answerY(1)), Action::Deny, 7));
    Sim nothing = asking(0);   // nothing to read
    nothing.wait(.6);
    CHECK(answered(hand(nothing, AllowX, answerY(0)), Action::Deny, 7));
}

void allow_lights_only_when_a_click_would_press_it() {
    const float y = answerY(1);
    Sim s = asking();
    s.wait(.1);
    s.point(AllowX, y);
    s.wait(1);
    CHECK(s.f.lit == Control::None);
    s.press(AllowX, y);
    CHECK(s.f.pressed != Control::Allow);
    s.release(AllowX, y);
    s.point(AllowX + 1, y);
    CHECK(s.f.lit == Control::Allow);
    s.press(AllowX + 1, y);
    CHECK(s.f.pressed == Control::Allow);
}

// The add-on takes a moment to say so: until then the buttons are still there, and then the rows move up under the mouse
void one_click_is_one_answer_and_the_second_half_of_a_double_click_nothing() {
    const float y = answerY(1);
    Sim s;
    const Session other = session("b", Working, 0);
    s.logic.metrics(measured(request(7), 1, 1));
    s.tell({request(7), other});
    s.to(2);
    openCard(s);
    s.wait(.6);
    CHECK(answered(hand(s, AllowX, y), Action::Allow, 7));
    CHECK(pressRelease(s, AllowX, y).empty());
    s.logic.metrics(measured(request(0), 1, 1));
    s.tell({request(0), other});
    s.wait(.1);
    CHECK(pressRelease(s, AllowX, y).empty());   // a row lies there now
    s.wait(.5);
    CHECK(one(pressRelease(s, AllowX, y), Action::OpenSession, "b"));
}

void under_a_finished_ones_answer_are_ok_and_open() {
    Session done = session("a", Done, 0);
    done.ask = L"Fixed it.";
    for (const int lines : {3, 9}) {   // never more than 3
        Sim s;
        s.logic.metrics(measured(done, lines, 1));
        s.tell({done, session("b", Working, 0)});
        s.to(2);
        openCard(s);
        s.wait(.3);
        NEAR(s.f.h, claudeHeight(3, 1, true), .05);
        CHECK(one(s.click(0, 11.3f + claudeRows(3, true) + 15), Action::OpenSession, "b"));   // the row below the two
        s.wait(.6);
        CHECK(s.click(0, 11.3f + claudeRows(3) - 12).empty());   // the lines do nothing
        CHECK(one(s.click(92, 11.3f + claudeRows(3) + 22), Action::OpenSession, "a"));
    }
}

void the_rows_stay_above_the_limits() {
    Sim s;
    s.logic.metrics(measured(session("a", Working, 1), 0, 1, true));
    s.tell({session("a", Working, 1), session("b", Working, 0)});
    s.to(2);
    openCard(s);
    s.wait(.3);
    CHECK(s.click(0, 11.3f + claudeHeight(0, 1, false, true) - 26).empty());   // the limits are no button
    CHECK(one(s.click(0, 11.3f + claudeRows(0) + 15), Action::OpenSession, "b"));
}

// ---------------------------------------------------------------- the notes, the timer and the dot

namespace {

void notice(Sim& s, NoteKind kind, double seconds) {
    s.logic.notice(kind, seconds, s.t);
    s.f = s.logic.step(s.t);
}
bool pillIs(const Frame& f, NoteKind kind) { return f.look == Look::Slim && f.front == Front::Note && f.note == kind; }

void a_short_note_borrows_the_pill_and_gives_it_back() {
    const struct { NoteKind kind; double seconds; float wide; const char* name; } notes[] = {
        {NoteKind::Power, 4, 125, "charging"}, {NoteKind::Headphones, 5, 193, "headphones"}, {NoteKind::Updated, 5, 193, "updated"},
        {NoteKind::Connected, 5, 193, "calendar connected"}};
    for (const auto& n : notes) {
        Sim s = playing();
        const double from = s.t;
        notice(s, n.kind, n.seconds);
        check(s.f.spark >= .9f, n.name, __LINE__);  // no spark
        s.wait(1);
        check(pillIs(s.f, n.kind) && std::abs(s.f.w - n.wide) < .05f && s.f.slimNote.opacity > .99f && s.f.slimMusic.opacity == 0, n.name, __LINE__);
        s.to(from + n.seconds - .01);
        check(s.f.front == Front::Note, n.name, __LINE__);
        s.to(from + n.seconds + .01);
        check(s.f.front == Front::Music, n.name, __LINE__);
        s.wait(2);
        check(std::abs(s.f.w - 193) < .05f && s.f.slimNote.opacity == 0 && s.f.note == NoteKind::None, n.name, __LINE__);
    }
}

void a_short_note_takes_the_pill_and_gives_it_back() {
    Sim s;
    notice(s, NoteKind::Headphones, 5);
    s.wait(1);
    CHECK(pillIs(s.f, NoteKind::Headphones));
    NEAR(s.f.w, 193, .05);
    s.wait(6);
    CHECK(s.f.look == Look::Slim && s.f.front == Front::None);
}

void no_circle_stands_beside_a_short_note() {
    Sim s = busy();
    notice(s, NoteKind::Power, 4);
    s.wait(2);
    CHECK(pillIs(s.f, NoteKind::Power));
    NEAR(s.f.split, 0, .01);
    s.wait(4);
    CHECK(s.f.front == Front::Music);
    NEAR(s.f.split, 1, .001);
}

void a_short_note_waits_for_the_mouse_to_leave_the_pill_and_lapses() {
    Sim s = playing();
    s.point(0, 29);
    s.wait(1);
    const double from = s.t;
    notice(s, NoteKind::Power, 4);
    s.wait(2);
    CHECK(s.f.front == Front::Music);
    s.point(0, 300);
    CHECK(pillIs(s.f, NoteKind::Power));  // for what is left of its time
    s.to(from + 4.01);
    CHECK(s.f.front == Front::Music);

    Sim l = playing();
    l.point(0, 29);
    l.wait(1);
    notice(l, NoteKind::Power, 4);
    l.wait(5);
    l.point(0, 300);
    l.wait(1);
    CHECK(l.f.front == Front::Music);
}

void a_short_note_waits_for_a_card_a_menu_a_held_button_and_a_question() {
    Sim card = playing();
    card.openOn();
    notice(card, NoteKind::Power, 30);
    card.wait(1);
    CHECK(card.f.front == Front::Music && card.f.look == Look::Large);
    card.point(0, 300);
    card.wait(2);
    CHECK(pillIs(card.f, NoteKind::Power));

    Sim menu;
    openMenu(menu);
    notice(menu, NoteKind::Power, 30);
    menu.wait(1);
    CHECK(menu.f.front == Front::Menu);
    menu.point(0, 480);
    menu.wait(2);
    CHECK(pillIs(menu.f, NoteKind::Power));

    Sim held = playing();
    held.point(0, 29);
    held.press(0, 29);
    held.point(0, 300);
    notice(held, NoteKind::Power, 30);
    held.wait(1);
    CHECK(held.f.front == Front::Music);
    held.release(0, 300);
    held.wait(1);
    CHECK(pillIs(held.f, NoteKind::Power));

    Sim asks;
    asks.tell({session("a", Needs, 0)});
    asks.to(3);
    notice(asks, NoteKind::Power, 30);
    asks.wait(1);
    CHECK(asks.f.front == Front::Claude);
    asks.tell({session("a", Working, asks.t)});
    asks.wait(2);
    CHECK(pillIs(asks.f, NoteKind::Power));
    asks.tell({session("a", Needs, asks.t)});  // and a question takes the pill from a note that is out, at once
    asks.wait(1);
    CHECK(asks.f.front == Front::Claude);
}

void a_click_on_a_short_note_only_sends_it_away() {
    Sim s = playing();
    notice(s, NoteKind::Power, 4);
    s.wait(1);
    CHECK(s.click(0, 29).empty());
    s.wait(1);
    CHECK(s.f.front == Front::Music && s.f.look == Look::Slim);

    // the note after an update is one too, and so is the calendar's: a click on it leaves a running timer alone
    for (const NoteKind kind : {NoteKind::Updated, NoteKind::Connected}) {
        Sim u = playing();
        u.logic.timer(300, u.t);
        u.wait(2);
        notice(u, kind, 5);
        u.wait(1);
        CHECK(pillIs(u.f, kind) && u.click(0, 29).empty());
        u.point(0, 300);  // under the mouse no circle would come out
        u.wait(1);
        CHECK(u.f.front == Front::Music && u.f.sign == Sign::Timer);  // the note gone, the timer still on its circle
    }

    Sim l;  // with nothing else on: back to the time
    notice(l, NoteKind::Headphones, 5);
    l.wait(1);
    CHECK(l.click(0, 29).empty());
    l.wait(2);
    CHECK(l.f.look == Look::Slim && l.f.front == Front::None);
}

void full_screen_tucked_away_or_paused_shows_no_short_note() {
    const struct { const char* name; void (*away)(Sim&, bool); } ways[] = {
        {"full screen", [](Sim& s, bool on) { s.logic.fullScreen(on, s.t); }},
        {"tucked away", [](Sim& s, bool on) { s.point(-70, 29), s.wheel(on ? 120 : -120), s.point(0, 300); }},
        {"paused", [](Sim& s, bool on) { s.logic.pauseIsland(on, s.t); }}};
    for (const auto& way : ways) {
        Sim s = playing();
        way.away(s, true);
        s.wait(2);
        check(s.f.look == Look::Strip, way.name, __LINE__);
        notice(s, NoteKind::Power, 30);
        s.wait(1);
        check(s.f.front != Front::Note && s.f.look == Look::Strip && s.f.spark >= .9f, way.name, __LINE__);
        way.away(s, false);
        if (s.f.look == Look::Strip) s.point(0, 5), s.wheel(-120), s.point(0, 300);
        s.wait(2);
        check(s.f.front == Front::Music, way.name, __LINE__);  // and none comes late
    }
}

void timer(Sim& s, double seconds) {
    s.logic.timer(seconds, s.t);
    s.f = s.logic.step(s.t);
}
int bells(const std::vector<Action>& a) {
    return static_cast<int>(std::count_if(a.begin(), a.end(), [](const Action& x) { return x.kind == Action::Ring; }));
}
// one of the two round buttons of a note's card: 48 across, 10 apart, 20 from the right end
std::vector<Action> button(Sim& s, bool stop) { return s.click(s.f.left + (stop ? 364 : 306), s.f.top + 44); }
bool cardIs(const Frame& f, NoteKind kind) { return f.look == Look::Large && f.front == Front::Note && f.note == kind; }

void a_timer_has_the_pill_for_as_long_as_it_runs() {
    Sim s;
    timer(s, 300);
    s.wait(1);
    CHECK(pillIs(s.f, NoteKind::Timer));
    NEAR(s.f.w, 193, .05);
    CHECK(s.f.slimNote.opacity > .99f && !s.f.timerEnded && !s.f.timerPaused);
    s.to(100.5);
    CHECK(pillIs(s.f, NoteKind::Timer));
    CHECK(s.f.timerLeft == 200);
    NEAR(s.f.timerShare, 200.0 / 300, .0001);
    NEAR(s.f.split, 0, .01);
}

void at_a_timers_end_one_sound_and_a_spark_every_5_seconds_until_it_is_clicked_away() {
    Sim s;
    timer(s, 10);
    s.to(9.9);
    CHECK(bells(s.logic.actions()) == 0);
    s.to(10.001);
    CHECK(bells(s.logic.actions()) == 1);
    NEAR(s.f.spark, .001, .001);
    CHECK(s.f.timerEnded && s.f.timerLeft == 0 && s.f.timerShare == 0);
    SPARKS_AT(s, 15);
    SPARKS_AT(s, 20);
    CHECK(bells(s.logic.actions()) == 0);   // one sound only
    CHECK(pillIs(s.f, NoteKind::Timer));
    CHECK(s.click(0, 29).empty());
    s.point(0, 300);
    s.wait(2);
    CHECK(s.f.look == Look::Slim && s.f.front == Front::None);
    s.to(25.01);
    CHECK(s.f.spark >= .9f);
}

void a_timers_end_in_full_screen_sparks_on_the_line_and_on_a_paused_island_is_silent() {
    Sim full;
    full.logic.fullScreen(true, full.t);
    timer(full, 10);
    full.to(10.001);
    CHECK(bells(full.logic.actions()) == 1 && full.f.look == Look::Strip);
    NEAR(full.f.spark, .001, .001);

    Sim off;
    off.logic.pauseIsland(true, off.t);
    timer(off, 10);
    off.to(12);
    CHECK(bells(off.logic.actions()) == 0 && off.f.look == Look::Strip && off.f.spark >= .9f);
    off.logic.pauseIsland(false, off.t);
    off.wait(.001);
    NEAR(off.f.spark, .001, .001);   // one at once, as for a question
}

void a_running_timer_is_the_circle_beside_a_song_and_beside_claude() {
    Sim s = playing();
    timer(s, 300);
    s.wait(2);
    CHECK(s.f.front == Front::Music && s.f.sign == Sign::Timer && s.f.circleSign == 1);
    NEAR(s.f.split, 1, .001);

    Sim c;
    c.tell({session("a", Working, 0)});
    c.to(2);
    timer(c, 300);
    c.wait(2);
    CHECK(c.f.front == Front::Claude && c.f.sign == Sign::Timer && c.f.circleSign == 1);
    NEAR(c.f.split, 1, .001);
}

void a_click_on_the_timers_circle_brings_it_into_the_pill_and_a_click_there_swaps_back() {
    for (const bool song : {true, false}) {
        Sim s;
        if (song) s.play();
        else s.tell({session("a", Working, 0)});
        s.to(2);
        timer(s, 300);
        s.wait(2);
        CHECK(s.click(circleX(s.f), 29).empty());
        s.wait(1);
        CHECK(pillIs(s.f, NoteKind::Timer));
        NEAR(s.f.split, 1, .001);
        CHECK(s.f.circleCover == (song ? 1.f : 0.f) && s.f.circleSign == 0);   // the song's cover, or Claude's mark
        CHECK(s.click(circleX(s.f), 29).empty());
        s.wait(1);
        CHECK(s.f.front == (song ? Front::Music : Front::Claude) && s.f.look == Look::Slim);
        s.point(0, 300);
        s.wait(2);
        CHECK(s.f.sign == Sign::Timer && s.f.circleSign == 1);
    }
    Sim s = busy();   // a question takes the pill from it, as from the song
    timer(s, 300);
    s.wait(2);
    s.click(circleX(s.f), 29);
    s.point(0, 300);
    s.wait(1);
    CHECK(pillIs(s.f, NoteKind::Timer));
    s.tell({session("a", Needs, s.t)});
    s.wait(2);
    CHECK(s.f.front == Front::Claude);
}

void resting_on_the_timers_pill_opens_its_card_and_its_buttons_work() {
    Sim s;
    timer(s, 300);
    s.wait(2);
    s.point(0, 29);
    s.wait(1.5);
    CHECK(cardIs(s.f, NoteKind::Timer));
    NEAR(s.f.w, 408, .05);
    NEAR(s.f.h, 88, .05);
    NEAR(s.f.rTop, 44, .05);
    CHECK(s.f.largeNote.opacity > .99f);
    CHECK(button(s, false).empty());   // pause
    const int left = s.f.timerLeft;
    CHECK(s.f.timerPaused);
    s.wait(10);
    CHECK(cardIs(s.f, NoteKind::Timer) && s.f.timerLeft == left);
    button(s, false);
    s.wait(10);
    CHECK(!s.f.timerPaused && s.f.timerLeft == left - 10);
    button(s, true);   // the X: the card goes, and the mouse is below where the pill was
    s.wait(2);
    CHECK(s.f.look == Look::Slim && s.f.front == Front::None);

    Sim e;   // an ended one: again, and the X
    timer(e, 10);
    e.wait(12);
    e.point(0, 29);
    e.wait(1.5);
    CHECK(cardIs(e.f, NoteKind::Timer) && e.f.timerEnded);
    e.logic.actions();
    button(e, false);
    CHECK(!e.f.timerEnded && e.f.timerLeft == 10);
    e.wait(10.1);
    CHECK(e.f.timerEnded && bells(e.logic.actions()) == 1);

    Sim c;   // a click on a running one's pill opens the card too
    timer(c, 300);
    c.wait(2);
    c.click(0, 29);
    c.wait(1.5);
    CHECK(cardIs(c.f, NoteKind::Timer));
}

void a_timers_card_that_is_open_keeps_its_place_until_it_closes() {
    Sim s;
    timer(s, 300);
    s.wait(2);
    s.point(0, 29);
    s.wait(1.5);
    s.tell({session("a", Working, s.t)});
    s.wait(2);
    CHECK(cardIs(s.f, NoteKind::Timer));
    s.tell({session("a", Needs, s.t)});
    s.wait(2);
    CHECK(cardIs(s.f, NoteKind::Timer));
    s.point(0, 300);
    s.wait(2);
    CHECK(s.f.look == Look::Slim && s.f.front == Front::Claude && s.f.sign == Sign::Timer);
}

void whatsapps_own_pill_goes_before_a_running_timer() {
    Sim s;
    timer(s, 300);
    s.wait(2);
    chat(s, 1);
    s.wait(2);
    CHECK(s.f.front == Front::Chat);
    s.wait(6);
    CHECK(pillIs(s.f, NoteKind::Timer));
}

void a_short_note_borrows_the_pill_from_a_running_timer() {
    Sim s;
    timer(s, 300);
    s.wait(2);
    notice(s, NoteKind::Power, 4);
    s.wait(1);
    CHECK(pillIs(s.f, NoteKind::Power));
    s.wait(5);
    CHECK(pillIs(s.f, NoteKind::Timer));
}

void the_island_sleeps_until_next_wake_with_a_timer_running_and_hidden() {
    Sim s;
    timer(s, 60);
    s.wait(3.5);
    NEAR(s.logic.nextWake(s.t), 4, .001);   // the digits, once a second
    s.logic.fullScreen(true, s.t);
    s.wait(2);
    NEAR(s.logic.nextWake(s.t), 60, .001);
    s.f = s.logic.step(s.t = 60);
    CHECK(bells(s.logic.actions()) == 1);
    NEAR(s.f.spark, 0, .001);
}

void meet(Sim& s, double start, const char* id = "m") {
    s.logic.meeting(id, start, start + 1800, s.t);
    s.f = s.logic.step(s.t);
}
void shot(Sim& s, unsigned arrived, bool waiting = true) {
    s.logic.shot(arrived, waiting, s.t);
    s.f = s.logic.step(s.t);
}

void a_meeting_has_8_seconds_and_a_spark_10_minutes_before_and_as_it_starts() {
    Sim s;
    meet(s, 1000);
    s.to(399.9);
    CHECK(s.f.look == Look::Slim && s.f.front == Front::None && s.f.spark >= .9f);
    s.to(400.001);
    NEAR(s.f.spark, .001, .001);
    s.wait(1);
    CHECK(pillIs(s.f, NoteKind::Meeting) && s.f.meetingIn == 10);
    NEAR(s.f.w, 193, .05);
    s.to(405.001);
    CHECK(s.f.spark >= .9f);   // once, not every 5 s
    s.to(410);
    CHECK(pillIs(s.f, NoteKind::Meeting));   // nothing else on: it keeps the pill
    s.point(0, 2);
    s.wait(1);
    CHECK(pillIs(s.f, NoteKind::Meeting));   // where the mouse brings the pill out
    s.point(0, 300);
    s.wait(2);
    s.to(1000.001);
    NEAR(s.f.spark, .001, .001);
    s.wait(1);
    CHECK(pillIs(s.f, NoteKind::Meeting) && s.f.meetingIn == 0);
    s.to(1010);
    CHECK(pillIs(s.f, NoteKind::Meeting));
    s.to(1299);
    s.point(0, 2);
    s.wait(.5);
    CHECK(pillIs(s.f, NoteKind::Meeting));
    s.point(0, 300);
    s.to(1302);
    s.point(0, 2);
    s.wait(1);
    CHECK(s.f.look == Look::Slim && s.f.front == Front::None);   // gone 5 minutes after the start
}

void a_meeting_told_late_shows_at_once_and_one_long_past_never() {
    Sim s;
    s.to(700);
    meet(s, 1000);
    NEAR(s.f.spark, 0, .001);
    s.wait(1);
    CHECK(pillIs(s.f, NoteKind::Meeting) && s.f.meetingIn == 5);
    Sim late;
    late.to(1400);
    meet(late, 1000);
    late.wait(1);
    CHECK(late.f.look == Look::Slim && late.f.front == Front::None && late.f.spark >= .9f);
}

void a_meetings_card_opens_it_or_sends_it_away_for_good() {
    for (const bool open : {true, false}) {
        Sim s;
        meet(s, 500);
        s.wait(2);
        s.point(0, 29);
        s.wait(1.5);
        CHECK(cardIs(s.f, NoteKind::Meeting));
        NEAR(s.f.h, 88, .05);
        s.logic.actions();
        const auto did = button(s, !open);
        CHECK(open ? did.size() == 1 && one(did, Action::OpenMeeting, "m") : did.empty());
        s.wait(2);
        CHECK(s.f.look == Look::Slim && s.f.front == Front::None);
        meet(s, 500);   // told again: it stays away, also when it starts
        s.to(501);
        CHECK(s.f.look == Look::Slim && s.f.front == Front::None && s.f.spark >= .9f);
        meet(s, 900, "n");   // the next one is another
        s.wait(1);
        CHECK(pillIs(s.f, NoteKind::Meeting));
    }
}

void a_meeting_is_the_circle_beside_a_song_and_comes_into_the_pill_by_a_click() {
    Sim s = playing();
    meet(s, s.t + 500);
    s.wait(12);
    CHECK(s.f.front == Front::Music && s.f.sign == Sign::Meeting && s.f.circleSign == 1);
    s.click(circleX(s.f), 29);
    s.wait(1);
    CHECK(pillIs(s.f, NoteKind::Meeting) && s.f.circleCover == 1 && s.f.circleSign == 0);
    s.click(circleX(s.f), 29);
    s.wait(1);
    CHECK(s.f.front == Front::Music);
    s.point(0, 300);
    s.wait(2);
    CHECK(s.f.sign == Sign::Meeting);
}

// the name is measured for the meeting's note alone
void the_meetings_pill_is_as_wide_as_measured_for_its_name_and_no_other_notes_is() {
    Metrics m;
    m.meetingSlim = 260;
    Sim s;
    s.logic.metrics(m);
    meet(s, 500);
    s.wait(2);
    CHECK(pillIs(s.f, NoteKind::Meeting));
    NEAR(s.f.w, 260, .05);
    s.logic.device(true, false, s.t);
    s.wait(1);
    NEAR(s.f.w, 272, .05);
    Sim other;
    other.logic.metrics(m);
    other.logic.timer(300, other.t);
    other.wait(2);
    CHECK(pillIs(other.f, NoteKind::Timer));
    NEAR(other.f.w, 193, .05);
}

void a_meeting_takes_the_pill_from_a_song_and_from_claude_for_its_8_seconds() {
    for (const bool song : {true, false}) {
        Sim s;
        if (song) s.play();
        else s.tell({session("a", Working, 0)});
        s.to(2);
        meet(s, s.t + 500);
        s.wait(1);
        CHECK(pillIs(s.f, NoteKind::Meeting) && s.f.circleCover == (song ? 1.f : 0.f) && s.f.circleSign == 0);
        NEAR(s.f.split, 1, .01);
        s.wait(8);
        CHECK(s.f.front == (song ? Front::Music : Front::Claude) && s.f.sign == Sign::Meeting);
    }
    Sim c = playing();   // a click on the circle gives the song the pill back at once
    meet(c, c.t + 500);
    c.wait(1);
    c.click(circleX(c.f), 29);
    c.point(0, 300);
    c.wait(2);
    CHECK(c.f.front == Front::Music && c.f.sign == Sign::Meeting);

    Sim m = playing();   // never from under the mouse
    m.point(0, 29);
    m.wait(.1);
    meet(m, m.t + 500);
    m.wait(1);
    CHECK(m.f.front == Front::Music && m.f.split == 0);
    m.point(0, 300);
    m.wait(1);
    CHECK(pillIs(m.f, NoteKind::Meeting));

    Sim q;   // nor from a question in the pill
    q.tell({session("a", Needs, 0)});
    q.to(3);
    meet(q, q.t + 500);
    q.wait(1);
    CHECK(q.f.front == Front::Claude && q.f.sign == Sign::Meeting);
}

void a_new_screenshot_has_its_pill_for_8_of_its_60_seconds_and_no_spark() {
    Sim s;
    shot(s, 1);
    CHECK(s.f.spark >= .9f);
    s.wait(1);
    CHECK(pillIs(s.f, NoteKind::Shot));
    NEAR(s.f.w, 193, .05);
    s.to(10);
    CHECK(s.f.look == Look::Slim && s.f.front == Front::None);
    s.logic.fullScreen(true, s.t);
    s.wait(1);
    s.point(0, 2);
    s.wait(1);
    CHECK(pillIs(s.f, NoteKind::Shot));
    s.wait(1);
    CHECK(s.f.look == Look::Slim);   // resting does not open
    s.point(0, 300);
    s.to(59.9);
    CHECK(s.logic.actions().empty());
    s.to(60.1);
    CHECK(one(s.logic.actions(), Action::ShotGone));
    s.point(0, 2);
    s.wait(1);
    CHECK(s.f.front == Front::None);
}

void the_mouse_on_a_screenshot_holds_it_and_a_newer_one_starts_again() {
    Sim s;
    shot(s, 1);
    s.wait(2);
    s.point(0, 29);
    s.to(70);
    CHECK(pillIs(s.f, NoteKind::Shot) && s.logic.actions().empty());
    s.point(0, 300);
    s.wait(1);
    CHECK(s.f.look == Look::Slim && s.f.front == Front::None && one(s.logic.actions(), Action::ShotGone));

    Sim n;
    shot(n, 1);
    n.to(50);
    shot(n, 2);
    n.wait(1);
    CHECK(pillIs(n.f, NoteKind::Shot));
    n.to(100);
    CHECK(n.logic.actions().empty());
    n.to(111);
    CHECK(one(n.logic.actions(), Action::ShotGone));
}

void a_click_on_a_screenshot_opens_it_and_a_drag_takes_it_along() {
    Sim s = playing();
    shot(s, 1);
    s.wait(2);
    CHECK(s.f.front == Front::Music && s.f.sign == Sign::Shot);
    CHECK(one(s.click(circleX(s.f), 29), Action::OpenShot));
    s.point(0, 300);
    s.wait(2);
    CHECK(s.f.sign == Sign::None && s.f.split == 0);
    shot(s, 1);   // the same one, told again, stays gone
    s.wait(1);
    CHECK(s.f.split == 0);

    Sim p;
    shot(p, 1);
    p.wait(2);
    CHECK(one(p.click(0, 29), Action::OpenShot));
    p.wait(2);
    CHECK(p.f.look == Look::Slim && p.f.front == Front::None);

    for (const bool circle : {true, false}) {
        Sim d;
        if (circle) d.play();
        d.to(2);
        shot(d, 1);
        d.wait(2);
        const float x = circle ? circleX(d.f) : 0;
        d.point(x, 29);
        d.press(x, 29);
        d.point(x + 2, 29);
        CHECK(d.logic.actions().empty());   // a hand that trembles drags nothing
        d.point(x + 8, 40);
        CHECK(one(d.logic.actions(), Action::DragShot));
        d.point(x + 40, 90);
        d.release(x + 40, 90);
        CHECK(d.logic.actions().empty());
        shot(d, 1, false);   // dropped: it waits no longer
        d.point(0, 300);
        d.wait(2);
        CHECK(circle ? d.f.sign == Sign::None && d.f.split == 0 : d.f.look == Look::Slim && d.f.front == Front::None);
    }
}

void the_circle_belongs_to_the_first_of_these() {
    Sim s = playing();
    s.tell({session("a", Done, s.t)});
    s.wait(20);
    CHECK(s.f.front == Front::Music && s.f.sign == Sign::None);   // Claude has finished
    timer(s, 400);
    s.wait(1);
    CHECK(s.f.sign == Sign::None);   // a running timer comes after that
    s.tell({session("a", Working, s.t)});
    s.wait(1);
    CHECK(s.f.sign == Sign::Timer);   // and before Claude at work
    s.tell({session("a", Done, s.t)});
    s.wait(20);
    shot(s, 1);
    s.wait(1);
    CHECK(s.f.sign == Sign::Shot);
    chat(s, 1);
    s.wait(1);
    CHECK(s.f.sign == Sign::Chat);
    meet(s, s.t + 100);
    s.wait(10);
    CHECK(s.f.sign == Sign::Meeting);
    timer(s, 5);
    s.wait(6);
    CHECK(s.f.sign == Sign::Timer && s.f.timerEnded);
    s.tell({session("a", Needs, s.t)});
    s.wait(20);
    CHECK(s.f.front == Front::Music && s.f.sign == Sign::None && s.f.split > .99f);   // Claude asks
}

void with_nothing_else_on_the_pill_goes_to_the_first_of_these() {
    Sim s;
    timer(s, 400);
    s.wait(1);
    shot(s, 1);
    s.wait(1);
    CHECK(pillIs(s.f, NoteKind::Shot));
    meet(s, s.t + 100);
    s.wait(1);
    CHECK(pillIs(s.f, NoteKind::Meeting));
    NEAR(s.f.split, 1, .01);   // the second thing is the circle beside it: the screenshot
    CHECK(s.f.sign == Sign::Shot);
    s.wait(8);
    CHECK(pillIs(s.f, NoteKind::Timer));   // their 8 seconds over, the running timer has it back
    Sim e;
    meet(e, 700);
    e.to(101);
    timer(e, 5);
    e.wait(6);
    CHECK(pillIs(e.f, NoteKind::Timer) && e.f.timerEnded);
}

void under_the_mouse_no_circle_comes_for_a_note() {
    Sim s = playing();
    s.point(0, 29);
    s.wait(.1);
    shot(s, 1);
    s.wait(.1);
    CHECK(s.f.split == 0);
    s.point(0, 300);
    s.wait(2);
    CHECK(s.f.sign == Sign::Shot && s.f.split > .99f);
}

void a_meetings_minutes_wake_the_island_once_a_minute() {
    Sim s;
    s.tell({session("a", Done, 0)});
    s.wait(1);
    meet(s, 1000);
    s.to(410);
    CHECK(s.f.front == Front::Claude && s.f.sign == Sign::Meeting && s.f.meetingIn == 10);
    s.to(420);
    NEAR(s.logic.nextWake(s.t), 460, .001);
}

void device(Sim& s, bool mic, bool camera = false) {
    s.logic.device(mic, camera, s.t);
    s.f = s.logic.step(s.t);
}

void every_slim_pill_grows_12_at_its_right_end_for_the_dot_and_nothing_else_moves() {
    Sim s = busy();   // a song with Claude's circle beside it
    const float left = s.f.left, w = s.f.w;
    device(s, true);
    s.wait(2);
    NEAR(s.f.w, w + 12, .02);
    NEAR(s.f.left, left, .02);
    CHECK(s.f.dot == 1 && !s.f.dotGreen);
    device(s, true, true);
    s.wait(1);
    CHECK(s.f.dot == 1 && s.f.dotGreen);   // the camera, also with the microphone
    CHECK(one(s.click(left + w / 2, 29), Action::Toggle));   // the buttons keep their distance from the left end
    device(s, false);
    s.point(0, 300);
    s.wait(2);
    NEAR(s.f.w, w, .02);
    NEAR(s.f.left, left, .02);
    CHECK(s.f.dot == 0);

    Sim c;   // Claude's
    c.tell({session("a", Working, 0)});
    device(c, false, true);
    c.wait(2);
    NEAR(c.f.w, 242, .02);
    Sim n;   // a note's
    device(n, true);
    timer(n, 300);
    n.wait(2);
    NEAR(n.f.w, 205, .02);
}

void the_dot_is_on_the_line_and_on_cards_and_never_on_a_paused_island() {
    Sim s;
    device(s, true);
    s.wait(1);
    CHECK(s.f.look == Look::Slim && s.f.dot == 1);
    NEAR(s.f.w, 205, .05);
    s.logic.fullScreen(true, s.t);
    s.wait(1);
    CHECK(s.f.look == Look::Strip && s.f.dot == 1);
    s.logic.fullScreen(false, s.t);
    s.play();
    s.openOn();
    NEAR(s.f.w, 408, .05);
    CHECK(s.f.look == Look::Large && s.f.dot == 1);
    s.logic.pauseIsland(true, s.t);
    s.wait(1);
    CHECK(s.f.dot == 0);
}

// ---------------------------------------------------------------- a question that can be answered, joined to its session

Session named(const char* id, ClaudeState state, double since, const wchar_t* project) {
    Session s = session(id, state, since);
    s.project = project;
    return s;
}

void a_request_asks_in_its_own_words_and_the_oldest_first() {
    const std::vector<Session> files = {named("a", Working, 40, L"one"), named("b", Needs, 50, L"two")};
    const auto s = withRequests(files, {{3, "b", L"git push"}, {4, "b", L"rm -r build"}}, {}, 100);
    CHECK(s.size() == 2);
    CHECK(s[0].state == Working && s[0].request == 0 && !s[0].canAllow);
    CHECK(s[1].request == 3 && s[1].canAllow && s[1].ask == L"git push" && s[1].state == Needs && s[1].project == L"two");
    CHECK(s[1].since == 50);  // as its file has it
}

void a_request_without_a_state_file_still_shows() {
    const auto s = withRequests({named("a", Working, 40, L"one")}, {{9, "z", L"git push"}}, {}, 100);
    CHECK(s.size() == 2);
    CHECK(s.size() == 2 && s[1].id == "z" && s[1].state == Needs && s[1].request == 9 && s[1].canAllow && s[1].ask == L"git push");
    CHECK(s.size() == 2 && s[1].project == L"Claude" && s[1].since == 100);
}

// The request can be here before the file says that the session waits, and is gone, answered, before the file says that
// it works again: neither is a second question.
void a_request_and_its_state_file_are_one_question() {
    const std::vector<Asks::Request> one = {{1, "a", L"git push"}};
    const auto first = withRequests({session("a", Working, 40)}, one, {}, 100);
    CHECK(first[0].state == Needs && first[0].since == 100);
    const auto still = withRequests({session("a", Working, 40)}, one, first, 101);
    CHECK(still[0].since == 100);
    const auto file = withRequests({session("a", Needs, 99.9)}, one, still, 102);
    CHECK(file[0].since == 100);
    const auto answered = withRequests({session("a", Needs, 99.9)}, {}, file, 103);
    CHECK(answered[0].since == 100 && answered[0].request == 0);
    CHECK(withRequests({session("a", Needs, 120)}, {}, answered, 121)[0].since == 120);  // a new wait is a new one
    CHECK(withRequests({session("a", Working, 130)}, {}, answered, 131)[0].since == 130);
}

// ---------------------------------------------------------------- the fix round: what the reviews found

void the_meetings_pill_takes_its_click_while_an_ended_timer_is_on_the_circle() {
    Sim s = playing();
    timer(s, 5);
    s.wait(20);
    meet(s, s.t + 300);
    s.wait(2);
    CHECK(pillIs(s.f, NoteKind::Meeting) && s.f.sign == Sign::Timer && s.f.timerEnded);
    s.click(s.f.left + 40, 29);
    s.wait(1.5);
    CHECK(cardIs(s.f, NoteKind::Meeting));
}

void a_timer_that_ended_while_the_pc_slept_rings_once_and_sparks_from_now() {
    for (const bool song : {false, true}) {
        Sim s;
        if (song) s.play();
        timer(s, 60);
        s.to(5);
        s.logic.actions();
        const double woke = 8 * 3600 + 2.5;   // not on the 5 s rhythm of its end
        s.f = s.logic.step(s.t = woke);
        CHECK(bells(s.logic.actions()) == 1 && s.f.timerEnded);
        NEAR(s.f.spark, 0, .001);
        SPARKS_AT(s, woke + 5);
        SPARKS_AT(s, woke + 10);
        CHECK(bells(s.logic.actions()) == 0);
    }
    Sim s;   // and catching up takes no time however long it was
    timer(s, 60);
    const auto from = std::chrono::steady_clock::now();
    s.f = s.logic.step(s.t = 1e8);
    CHECK(std::chrono::steady_clock::now() - from < std::chrono::seconds(1));
}

// Ids carry the start, so the same id with another start is the same meeting, told by a corrected clock
void a_meeting_told_with_a_corrected_start_is_the_same_meeting() {
    Sim away;   // sent away: it stays away
    meet(away, 500);
    away.wait(2);
    away.point(0, 29);
    away.wait(1.5);
    button(away, true);
    away.wait(2);
    meet(away, 501.2);
    away.wait(1);
    CHECK(away.f.look == Look::Slim && away.f.front == Front::None && away.f.spark >= .9f);
    away.to(501.3);   // nor at its start
    CHECK(away.f.look == Look::Slim && away.f.front == Front::None && away.f.spark >= .9f);

    Sim there = playing();   // there: its minutes, its second spark and its end move along, and no new spark
    const double start = there.t + 500;
    meet(there, start);
    there.wait(12);
    CHECK(there.f.sign == Sign::Meeting && there.f.meetingIn == 9);
    meet(there, start + 60);
    CHECK(there.f.spark >= .9f && there.f.meetingIn == 10);
    there.to(start + .001);
    CHECK(there.f.spark >= .9f);
    SPARKS_AT(there, start + 60);
    there.to(start + 359);
    CHECK(there.f.sign == Sign::Meeting);
    there.to(start + 362);
    CHECK(there.f.sign == Sign::None);

    Sim soon;   // not there yet: it appears by the new time
    meet(soon, 1000);
    meet(soon, 1001.2);
    soon.to(401.1);
    CHECK(soon.f.look == Look::Slim && soon.f.front == Front::None && soon.f.spark >= .9f);
    SPARKS_AT(soon, 401.2);
}

// The button is held, something else takes its place under the finger, the hand moves and lets go: nothing is answered
void a_press_on_allow_or_deny_belongs_to_the_request_it_began_on() {
    Session second = request(8), worded = request(7);
    worded.ask = L"another command";
    const struct { const char* name; std::vector<Session> then; int lines; } changes[] = {
        {"another request", {second}, 1}, {"gone, and back", {request(0)}, 1}, {"its words", {worded}, 1}, {"its place", {request(7)}, 2}};
    for (const auto& change : changes)
        for (const float x : {AllowX, DenyX}) {
            Sim s = asking();
            s.wait(.6);
            s.point(x, answerY(1));
            s.logic.actions();
            s.press(x, answerY(1));
            s.logic.metrics(measured(change.then[0], change.lines));
            s.tell(change.then);
            if (change.then[0].request == 0) s.wait(.2), s.logic.metrics(measured(request(7), 1)), s.tell({request(7)});
            s.wait(2);
            const float y = answerY(change.lines);
            s.point(x + 1, y);   // the hand moves onto where the button is now, still holding
            s.wait(.05);
            s.release(x + 1, y);
            check(s.logic.actions().empty(), change.name, __LINE__);
            const unsigned now = change.then[0].request == 8 ? 8 : 7;   // and a new click is one
            check(answered(hand(s, x, y), x == AllowX ? Action::Allow : Action::Deny, now), change.name, __LINE__);
        }
}

// the same for the arrow and the rows, where the conversation under the finger can change
void a_press_on_the_arrow_or_a_row_belongs_to_the_conversation_it_began_on() {
    const Session a = session("a", Working, 3), b = session("b", Working, 2), c = session("c", Working, 1);
    const float row = 11.3f + claudeRows(0) + 15;
    const auto card = [&] {
        Sim s;
        s.logic.metrics(measured(a, 0, 1));
        s.tell({a, b});
        s.to(2);
        openCard(s);
        s.wait(.3);
        s.logic.actions();
        return s;
    };
    for (const bool back : {false, true}) {   // also when the one it began on is back before the finger goes up
        Sim s = card();
        s.point(0, row);
        s.press(0, row);
        s.tell({a, c});
        if (back) s.wait(.1), s.tell({a, b});
        s.release(0, row);
        CHECK(s.logic.actions().empty());
        CHECK(one(s.click(0, row), Action::OpenSession, back ? "b" : "c"));
    }
    Sim arrow = card();
    arrow.point(158, 52.8f);
    arrow.press(158, 52.8f);
    arrow.tell({b});
    arrow.release(158, 52.8f);
    CHECK(arrow.logic.actions().empty());
    CHECK(one(arrow.click(158, 52.8f), Action::OpenSession, "b"));

    Sim pill;   // a finished one's slim pill is its arrow
    const Session done = session("a", Done, 0);
    pill.tell({done});
    pill.to(12);
    pill.point(0, 29);
    pill.press(0, 29);
    pill.tell({done, session("b", Done, pill.t)});
    pill.wait(2);
    pill.release(0, 29);
    CHECK(pill.logic.actions().empty());
}

// The note that a click brought into the pill goes: the song, paused later, leaves the pill to Claude as ever
void a_note_brought_into_the_pill_leaves_no_choice_behind() {
    for (const bool meeting : {false, true})
        for (const bool back : {false, true}) {   // back: the song was brought back by its cover meanwhile
            Sim s = busy();
            if (meeting) meet(s, s.t + 500);
            else timer(s, 300);
            s.wait(12);
            for (int click = 0; click < (back ? 2 : 1); ++click) {
                s.click(circleX(s.f), 29);
                s.point(0, 300);
                s.wait(2);
            }
            CHECK(s.f.front == (back ? Front::Music : Front::Note));
            if (meeting) s.logic.meeting("", 0, 0, s.t);
            else timer(s, 0);
            s.wait(2);
            s.pause();
            s.wait(70);
            CHECK(pillOf(s.f, Front::Claude));
        }

    Sim c;   // Claude's mark, clicked with no song there, chooses nothing either: a song that comes has the pill
    c.tell({session("a", Working, 0)});
    c.to(2);
    timer(c, 300);
    c.wait(2);
    for (int click = 0; click < 2; ++click) {
        c.click(circleX(c.f), 29);
        c.point(0, 300);
        c.wait(2);
    }
    timer(c, 0);
    c.play();
    c.wait(2);
    CHECK(pillOf(c.f, Front::Music));

    Sim kept = chosen();   // and a song chosen before stays chosen, as if the timer had never been clicked
    timer(kept, 300);
    kept.wait(2);
    kept.click(circleX(kept.f), 29);
    kept.point(0, 300);
    kept.wait(2);
    timer(kept, 0);
    kept.wait(2);
    CHECK(pillOf(kept.f, Front::Music));
}

// a song playing, Claude at work, and a timer or a meeting brought into the pill: the circle is the song's cover
Sim notedOverASong(bool meeting) {
    Sim s = busy();
    if (meeting) meet(s, s.t + 500);
    else timer(s, 300);
    s.wait(12);
    s.click(circleX(s.f), 29);
    return s;
}

void claudes_mark_stands_beside_a_note_once_claude_asks_or_has_finished() {
    for (const bool meeting : {false, true})
        for (const ClaudeState then : {Needs, Done}) {
            const NoteKind kind = meeting ? NoteKind::Meeting : NoteKind::Timer;
            Sim s = notedOverASong(meeting);
            s.point(0, 300);
            s.wait(2);
            CHECK(pillIs(s.f, kind) && s.f.circleCover == 1);
            s.tell({session("a", then, s.t)});
            s.wait(15);   // its 8 s in the pill are over
            CHECK(pillIs(s.f, kind) && s.f.circleCover == 0 && s.f.circleSign == 0 && s.f.split > .99f);
            s.click(circleX(s.f), 29);
            s.point(0, 300);
            s.wait(2);
            CHECK(pillOf(s.f, Front::Claude));
        }

    Sim q = busy();   // and in a meeting's 8 s with a question that was there before it
    q.tell({session("a", Needs, q.t)});
    q.wait(15);
    meet(q, q.t + 500);
    q.wait(2);
    CHECK(pillIs(q.f, NoteKind::Meeting) && q.f.circleCover == 0 && q.f.split > .99f);

    Sim m = notedOverASong(false);   // under the mouse the cover stays, and a click there is still the song's
    m.wait(2);
    const float x = circleX(m.f);
    m.tell({session("a", Done, m.t)});
    m.wait(2);
    CHECK(m.f.circleCover == 1);
    m.click(x, 29);
    CHECK(m.f.front == Front::Music);
}

// the pill is the note's and the song's cover is the circle beside it
bool besideCover(const Frame& f, NoteKind kind) { return pillIs(f, kind) && f.split > .99f && f.circleCover == 1 && f.circleSign == 0; }

void a_paused_song_stays_the_circle_beside_a_timer_or_a_meeting() {
    for (const bool meeting : {false, true}) {   // the note brought into the pill, and then the song paused
        const NoteKind kind = meeting ? NoteKind::Meeting : NoteKind::Timer;
        Sim s = playing();
        if (meeting) meet(s, s.t + 500);
        else timer(s, 1500);
        s.wait(12);
        s.click(circleX(s.f), 29);
        s.point(0, 300);
        s.pause();
        s.wait(70);
        CHECK(besideCover(s.f, kind));
        s.click(circleX(s.f), 29);
        s.wait(2);
        CHECK(pillOf(s.f, Front::Music) && s.f.sign == (meeting ? Sign::Meeting : Sign::Timer));
        s.click(circleX(s.f), 29);
        s.wait(2);
        CHECK(besideCover(s.f, kind));
    }

    Sim t = playing();   // a timer started long after the pause
    t.pause();
    t.to(100);
    timer(t, 1500);
    t.wait(2);
    CHECK(besideCover(t.f, NoteKind::Timer));
    t.point(0, 29);
    t.wait(.1);
    CHECK(besideCover(t.f, NoteKind::Timer));
    t.point(circleX(t.f), 29);   // the mouse on the circle swaps nothing, a click does
    t.wait(.5);
    CHECK(besideCover(t.f, NoteKind::Timer));
    t.click(circleX(t.f), 29);
    t.wait(2);
    CHECK(pillOf(t.f, Front::Music) && t.f.sign == Sign::Timer);
    t.point(0, 300);
    t.wait(25);
    CHECK(pillOf(t.f, Front::Music));   // for as long as a song just paused
    t.wait(10);
    CHECK(besideCover(t.f, NoteKind::Timer));
    timer(t, 0);   // without a note it is as ever: the time, the cover beside it
    t.wait(2);
    CHECK(t.f.look == Look::Slim && t.f.front == Front::None && t.f.split > .99f);

    Sim old = chosen();   // a song chosen by its circle long ago does not take the pill from a new timer
    old.tell({});
    old.wait(2);
    CHECK(old.f.look == Look::Slim && old.f.front == Front::None);
    timer(old, 1500);
    old.wait(2);
    CHECK(besideCover(old.f, NoteKind::Timer));

    Sim m = playing();   // a meeting's 8 s; after them it keeps the pill, the cover beside it
    m.pause();
    m.to(100);
    meet(m, m.t + 500);
    m.wait(2);
    CHECK(besideCover(m.f, NoteKind::Meeting));
    m.wait(10);
    CHECK(besideCover(m.f, NoteKind::Meeting));
}

// a note has the pill and `sign` is on the circle beside it
bool withSign(const Frame& f, NoteKind kind, Sign sign) { return pillIs(f, kind) && f.split > .99f && f.sign == sign && f.circleSign == 1; }
// a click on the circle, and the mouse away until all is still
std::vector<Action> circle(Sim& s) {
    auto did = s.click(circleX(s.f), 29);
    s.point(0, 300);
    s.wait(2);
    return did;
}

void with_nothing_else_on_a_second_thing_is_the_circle_beside_the_note() {
    Sim s;   // a running timer, and a screenshot
    timer(s, 1500);
    s.wait(2);
    NEAR(s.f.split, 0, .001);
    shot(s, 1);
    s.wait(2);
    CHECK(withSign(s.f, NoteKind::Shot, Sign::Timer));
    NEAR(s.f.left, -(193 + 44.2) / 2, .05);
    s.wait(8);
    CHECK(withSign(s.f, NoteKind::Timer, Sign::Shot));
    CHECK(one(circle(s), Action::OpenShot));
    CHECK(pillIs(s.f, NoteKind::Timer) && s.f.split == 0);

    Sim m;   // and a meeting: the two change places
    timer(m, 1500);
    m.wait(2);
    meet(m, m.t + 500);
    m.wait(2);
    CHECK(withSign(m.f, NoteKind::Meeting, Sign::Timer));
    m.wait(10);
    CHECK(withSign(m.f, NoteKind::Timer, Sign::Meeting));
    CHECK(circle(m).empty());
    CHECK(withSign(m.f, NoteKind::Meeting, Sign::Timer));
    const float x = circleX(m.f);
    m.click(x, 29);
    m.wait(1);
    CHECK(withSign(m.f, NoteKind::Timer, Sign::Meeting));
    m.click(x, 29);   // a second click where it lies swaps back
    m.wait(1);
    CHECK(withSign(m.f, NoteKind::Meeting, Sign::Timer));
    m.point(0, 300);
    m.wait(1);
    timer(m, 0);   // and with the other gone it is as if it had not been brought: nothing else on, the meeting keeps the pill
    m.wait(2);
    CHECK(pillIs(m.f, NoteKind::Meeting));

    Sim w;   // a WhatsApp message: its own pill first, as ever, then the circle
    timer(w, 1500);
    w.wait(2);
    chat(w, 1);
    w.wait(.5);
    CHECK(pillIs(w.f, NoteKind::Timer) && w.f.split < .01f);
    w.wait(2);
    CHECK(w.f.front == Front::Chat && w.f.split < .01f);
    w.wait(6);
    CHECK(withSign(w.f, NoteKind::Timer, Sign::Chat));
    chat(w, 2);   // another: the circle that is WhatsApp's already stays until the pill is
    w.wait(.5);
    CHECK(withSign(w.f, NoteKind::Timer, Sign::Chat));
    w.wait(2);
    CHECK(w.f.front == Front::Chat);
    w.wait(6);
    CHECK(opens(circle(w)));
    CHECK(pillIs(w.f, NoteKind::Timer) && w.f.split == 0);

    Sim e;   // an ended timer has the pill, the meeting is the circle
    meet(e, 700);
    e.to(101);
    timer(e, 5);
    e.wait(6);
    CHECK(e.f.timerEnded && withSign(e.f, NoteKind::Timer, Sign::Meeting));
    circle(e);
    CHECK(e.f.timerEnded && withSign(e.f, NoteKind::Meeting, Sign::Timer));

    Sim c = playing();   // the meeting's 8 s with an ended timer on the circle beside them: they change places too
    timer(c, 5);
    c.wait(20);
    meet(c, c.t + 300);
    c.wait(2);
    CHECK(withSign(c.f, NoteKind::Meeting, Sign::Timer));
    circle(c);
    CHECK(c.f.timerEnded && withSign(c.f, NoteKind::Timer, Sign::Meeting));

    Sim one;   // nor has a note with nothing waiting beside it, a meeting in its 8 s no more than another
    meet(one, 500);
    one.wait(2);
    CHECK(pillIs(one.f, NoteKind::Meeting) && one.f.split == 0);

    Sim n;   // a short note still has no circle
    timer(n, 1500);
    n.wait(2);
    shot(n, 1);
    n.wait(10);
    notice(n, NoteKind::Power, 4);
    n.wait(1);
    CHECK(pillIs(n.f, NoteKind::Power) && n.f.split < .01f);
}

void under_the_mouse_no_circle_comes_or_goes_beside_a_note_alone() {
    Sim s;   // none comes
    timer(s, 1500);
    s.wait(2);
    s.point(0, 29);
    s.wait(.1);
    shot(s, 1);
    s.wait(.1);
    CHECK(pillIs(s.f, NoteKind::Timer) && s.f.split == 0);

    Sim g;   // and none goes
    timer(g, 1500);
    shot(g, 1);
    g.wait(10);
    g.point(0, 29);
    g.wait(.05);
    shot(g, 1, false);
    g.wait(.1);
    CHECK(withSign(g.f, NoteKind::Timer, Sign::Shot));
    g.point(0, 300);
    g.wait(2);
    CHECK(g.f.split == 0);

    Sim p;   // nor when a song starts and would have the pill: that waits, and the circle with it
    timer(p, 1500);
    shot(p, 1);
    p.wait(10);
    p.point(0, 29);
    p.wait(.05);
    p.play();
    p.wait(.1);
    CHECK(withSign(p.f, NoteKind::Timer, Sign::Shot));

    Sim m;   // nor does the pill change under a mouse on the circle: the meeting starts, and has its 8 s afterwards
    timer(m, 1500);
    meet(m, 500);
    m.wait(10);
    CHECK(withSign(m.f, NoteKind::Timer, Sign::Meeting));
    m.to(499);
    m.point(circleX(m.f), 29);
    m.to(501);
    CHECK(withSign(m.f, NoteKind::Timer, Sign::Meeting));
    m.point(0, 300);
    m.wait(1);
    CHECK(withSign(m.f, NoteKind::Meeting, Sign::Timer));
}

// ---------------------------------------------------------------- the last repairs (7-nine.md, section 7)

void with_claude_at_work_a_paused_song_stays_the_circle_beside_a_note() {
    for (const bool meeting : {false, true}) {
        const NoteKind kind = meeting ? NoteKind::Meeting : NoteKind::Timer;
        const auto noted = [meeting](Sim& s) {
            if (meeting) meet(s, s.t + 500);
            else timer(s, 1500);
            s.wait(12);
        };
        Sim a = busy();   // paused, and the note brought into the pill while the song still has a claim to it
        noted(a);
        a.pause();
        a.wait(5);
        circle(a);
        a.wait(40);
        CHECK(besideCover(a.f, kind));
        circle(a);
        CHECK(pillOf(a.f, Front::Music));

        Sim b = busy();   // paused long ago: Claude has the pill, and from the note's the song is the circle
        b.pause();
        b.wait(100);
        noted(b);
        CHECK(pillOf(b.f, Front::Claude));
        circle(b);
        CHECK(besideCover(b.f, kind));
        circle(b);
        CHECK(pillOf(b.f, Front::Music));
    }
    Sim m = busy();   // and in a meeting's 8 s
    m.pause();
    m.wait(100);
    meet(m, m.t + 500);
    m.wait(2);
    CHECK(besideCover(m.f, NoteKind::Meeting));
}

// the pill is the song's and the circle is Claude's mark, with nothing on it
bool besideMark(const Frame& f) { return pillOf(f, Front::Music) && f.sign == Sign::None && f.circleSign == 0 && f.circleCover == 0; }

// a song paused long ago, Claude at work, a timer or a meeting; from the note's pill a click on the cover: the song
Sim inTheRound(bool meeting, double length = 500) {
    Sim s = busy();
    s.pause();
    s.wait(100);
    if (meeting) meet(s, s.t + length);
    else timer(s, length);
    s.wait(10);
    circle(s);
    circle(s);
    return s;
}

void the_circle_goes_round_note_song_and_claude() {
    for (const bool meeting : {false, true}) {
        const NoteKind kind = meeting ? NoteKind::Meeting : NoteKind::Timer;
        const Sign sign = meeting ? Sign::Meeting : Sign::Timer;
        Sim s = inTheRound(meeting);
        for (int round = 0; round < 2; ++round) {
            CHECK(besideMark(s.f));
            circle(s);
            CHECK(pillOf(s.f, Front::Claude) && s.f.sign == sign && s.f.circleSign == 1);
            circle(s);
            CHECK(besideCover(s.f, kind));
            circle(s);
        }

        const float x = circleX(s.f);   // and the same with the mouse staying on the circle
        const auto again = [&] { s.click(x, 29), s.wait(1); };
        again();
        CHECK(pillOf(s.f, Front::Claude) && s.f.sign == sign && s.f.circleSign == 1);
        again();
        CHECK(besideCover(s.f, kind));
        again();
        CHECK(besideMark(s.f));
    }
}

void in_the_round_whatever_else_happens_has_the_circle_at_once() {
    Sim t = inTheRound(false);   // a new timer
    timer(t, 300);
    t.wait(1);
    CHECK(pillOf(t.f, Front::Music) && t.f.sign == Sign::Timer);

    Sim e = inTheRound(false, 30);   // one that ends
    e.wait(20);
    CHECK(pillOf(e.f, Front::Music) && e.f.sign == Sign::Timer && e.f.timerEnded);

    Sim m = inTheRound(true, 30);   // a meeting that starts, after its 8 s in the pill
    m.wait(16);
    CHECK(pillIs(m.f, NoteKind::Meeting));
    m.wait(9);
    CHECK(pillOf(m.f, Front::Music) && m.f.sign == Sign::Meeting);

    Sim d = inTheRound(true);   // a finish that waits for the mouse, here on the pause button
    d.point(-22, 29);
    d.tell({session("a", Done, d.t)});
    d.wait(2);
    CHECK(pillOf(d.f, Front::Music) && d.f.sign == Sign::Meeting);

    Sim q = inTheRound(false);   // a question takes the pill, and the circle there is the timer's
    q.tell({session("a", Needs, q.t)});
    q.wait(2);
    CHECK(pillOf(q.f, Front::Claude) && q.f.sign == Sign::Timer);

    Sim p = inTheRound(false);   // the song played and paused again
    p.play();
    p.wait(1);
    CHECK(pillOf(p.f, Front::Music) && p.f.sign == Sign::Timer);
    p.pause();
    p.wait(1);
    CHECK(pillOf(p.f, Front::Music) && p.f.sign == Sign::Timer);

    Sim late = inTheRound(false);   // the song's claim run out: Claude has the pill, the timer the circle
    late.wait(40);
    CHECK(pillOf(late.f, Front::Claude) && late.f.sign == Sign::Timer);

    Sim alone = inTheRound(false);   // no Claude any more
    alone.tell({});
    alone.wait(1);
    CHECK(pillOf(alone.f, Front::Music) && alone.f.sign == Sign::Timer);

    Sim gone = inTheRound(true);   // the meeting gone while the mouse stays: its sign comes to no circle
    const float x = circleX(gone.f);
    gone.point(x, 29);
    meet(gone, 0, "");
    gone.click(x, 29);
    gone.wait(1);
    CHECK(pillOf(gone.f, Front::Claude) && gone.f.circleSign == 0);
}

void another_meeting_in_a_clicked_ones_place_has_the_pill_for_its_8_seconds_only() {
    Sim s = playing();
    meet(s, s.t + 500, "a");
    s.wait(12);
    circle(s);
    CHECK(pillIs(s.f, NoteKind::Meeting));
    meet(s, s.t + 400, "b");   // due at once
    s.wait(2);
    CHECK(pillIs(s.f, NoteKind::Meeting));
    s.wait(8);
    CHECK(pillOf(s.f, Front::Music) && s.f.sign == Sign::Meeting);

    Sim n;   // nothing else on but a timer: that has the pill again
    timer(n, 1500);
    meet(n, n.t + 500, "a");
    n.wait(12);
    circle(n);
    CHECK(withSign(n.f, NoteKind::Meeting, Sign::Timer));
    meet(n, n.t + 400, "b");
    n.wait(10);
    CHECK(withSign(n.f, NoteKind::Timer, Sign::Meeting));
}

// ---------------------------------------------------------------- two rare wrong clicks on the circle

// also where the song was chosen by its circle and has been paused for longer than its 30 s
void claudes_mark_brings_claude_whatever_was_chosen_before() {
    for (const bool meeting : {false, true})
        for (const ClaudeState then : {Needs, Done}) {
            Sim s = chosen();
            if (meeting) meet(s, s.t + 500);
            else timer(s, 500);
            s.wait(12);
            s.tell({session("a", then, s.t)});
            s.wait(15);
            circle(s);   // the note's sign: the note into the pill
            CHECK(pillIs(s.f, meeting ? NoteKind::Meeting : NoteKind::Timer) && s.f.circleCover == 0 && s.f.circleSign == 0);
            circle(s);
            CHECK(pillOf(s.f, Front::Claude));
        }
}

// a timer and a meeting: the round that two clicks with the mouse resting on the circle began is over once the other note
// is chosen by its sign
void choosing_the_other_note_ends_the_round() {
    Sim s = busy();
    s.pause();
    s.wait(100);
    timer(s, 1500);
    meet(s, s.t + 500);
    s.wait(10);
    const float x = circleX(s.f);
    for (int i = 0; i < 2; ++i) s.click(x, 29), s.wait(1);   // the meeting into the pill, then the song
    s.point(0, 300);
    s.wait(2);
    CHECK(pillOf(s.f, Front::Music) && s.f.sign == Sign::Timer);
    circle(s);
    CHECK(withSign(s.f, NoteKind::Timer, Sign::Meeting) && s.f.circleCover == 1);
}

// ---------------------------------------------------------------- the menu's API keys page

// The way back is 40 high where the first row is. The four entries are 54 each under it, their buttons 28 high in the
// middle: Get from 168 to 216 on the card, Paste from 222 and Remove from 208, both ending at 280.
constexpr float PageBack = RowSize, GetX = 42, RightX = 101, EntryName = -100;
constexpr float entryY(int i) { return 94.3f + 54 * i; }

bool asks(const std::vector<Action>& a, Action::Kind kind, unsigned entry) { return a.size() == 1 && a[0].kind == kind && a[0].request == entry; }
void toPage(Sim& s) { s.click(0, RowKeys), s.wait(1), s.logic.actions(); }
void say(Sim& s, int i, KeyLine l) { s.logic.apiKey(i, l, s.t), s.f = s.logic.step(s.t); }

void the_api_keys_row_opens_their_page_and_the_menu_opens_on_its_rows_again() {
    Sim s;
    openMenu(s);
    CHECK(asks(s.click(0, RowKeys), Action::TryKeys, 0));  // the keys that are there are tried, and the menu stays
    s.wait(1);
    CHECK(s.f.front == Front::Menu && s.f.keys.open);
    NEAR(s.f.w, 300, .01);
    NEAR(s.f.h, 288, .01);
    CHECK(s.click(0, PageBack).empty());  // the whole first row goes back
    s.wait(2);  // the taller card takes longer to come to rest
    CHECK(s.f.front == Front::Menu && !s.f.keys.open);
    NEAR(s.f.h, 432, .01);
    toPage(s);
    rightClick(s, 0, 100);  // closed
    s.gone();
    s.wait(1);
    s.point(-70, 29);
    rightClick(s, -70, 29);
    s.wait(2);
    CHECK(s.f.front == Front::Menu && !s.f.keys.open);
    NEAR(s.f.h, 432, .01);
}

void paste_comes_out_once_for_each_click() {
    Sim s;
    openMenu(s);
    toPage(s);
    CHECK(asks(s.click(RightX, entryY(0)), Action::PasteKey, 0));
    s.wait(1);
    CHECK(s.logic.actions().empty() && s.f.front == Front::Menu && s.f.keys.open);  // once, and the page stays
    // the clipboard held none: said for 4 s
    say(s, 0, KeyLine::Copy);
    s.wait(3.9);
    CHECK(s.f.keys.line[0] == KeyLine::Copy);
    s.wait(.2);
    CHECK(s.f.keys.line[0] == KeyLine::None);
    // turned down: said until the next click on that entry, also one on its name
    say(s, 1, KeyLine::Refused);
    s.wait(10);
    CHECK(s.f.keys.line[1] == KeyLine::Refused);
    CHECK(s.click(EntryName, entryY(0)).empty() && s.f.keys.line[1] == KeyLine::Refused);
    CHECK(s.click(EntryName, entryY(1)).empty() && s.f.keys.line[1] == KeyLine::None);
    // or until the menu closes
    say(s, 1, KeyLine::Workspace);
    rightClick(s, 0, 100);
    s.gone();
    s.wait(1);
    s.point(-70, 29);
    rightClick(s, -70, 29);
    s.wait(1);
    toPage(s);
    CHECK(s.f.keys.line[1] == KeyLine::None);
    // while it is tried there is no button
    say(s, 2, KeyLine::Checking);
    CHECK(s.click(RightX, entryY(2)).empty() && s.click(GetX, entryY(2)).empty());
    // Get: its page is asked for, and the menu closes
    CHECK(asks(s.click(GetX, entryY(0)), Action::GetKey, 0));
    s.wait(1);
    CHECK(s.f.front != Front::Menu);
}

void remove_needs_a_second_click_that_is_no_double_click() {
    Sim s;
    openMenu(s);
    say(s, 0, KeyLine::Works);
    toPage(s);
    CHECK(s.click(GetX, entryY(0)).empty());  // kept: there is no Get
    CHECK(s.click(RightX, entryY(0)).empty() && s.f.keys.sure == 0);
    CHECK(s.click(RightX, entryY(0)).empty() && s.f.keys.sure == 0);  // a double click's second half
    s.wait(.5);
    CHECK(asks(s.click(RightX, entryY(0)), Action::RemoveKey, 0));
    CHECK(s.f.keys.sure == -1);
    CHECK(s.click(RightX, entryY(0)).empty() && s.f.keys.sure == 0);
    s.wait(3.1);
    CHECK(s.f.keys.sure == -1);  // the word is Remove again
    CHECK(s.click(RightX, entryY(0)).empty() && s.f.keys.sure == 0);
}

// each row where it is drawn: the new one and Quit below it, with the monitors' row and without; then the page's buttons
void the_menus_new_row_and_quit_and_the_pages_buttons_are_hit_where_they_are_drawn() {
    for (const int monitors : {1, 2}) {
        const float down = monitors > 1 ? 40.f : 0;
        const auto open = [&](Sim& s) {
            s.logic.screens(monitors, 0, s.t);
            openMenu(s);
            s.wait(1);
            s.logic.actions();
        };
        for (const float y : {RowKeys - 19, RowKeys + 19}) {
            Sim s;
            open(s);
            CHECK(asks(s.click(-148, y + down), Action::TryKeys, 0));
            s.wait(1);
            CHECK(s.f.keys.open);
        }
        Sim q;
        open(q);
        const auto quit = q.click(0, RowQuit - 19 + down);
        CHECK(quit.size() == 1 && quit[0].kind == Action::Menu && quit[0].item == Control::Quit);
        Sim s;
        open(s);
        s.click(0, RowKeys + down), s.wait(1), s.logic.actions();
        // Paste: 222 to 280 on the card, 56 + 13 below its entry's top
        CHECK(s.click(70, entryY(2)).empty() && s.click(131, entryY(2)).empty());
        CHECK(s.click(RightX, entryY(2) - 16).empty() && s.click(RightX, entryY(2) + 16).empty());
        CHECK(asks(s.click(73, entryY(2) - 13), Action::PasteKey, 2));
        CHECK(asks(s.click(129, entryY(2) + 13), Action::PasteKey, 2));
        // Remove starts further left
        say(s, 1, KeyLine::Saved);
        CHECK(s.click(59, entryY(1)).empty() && s.f.keys.sure == 1);
    }
}

// The calendar's entry has no Get and no Paste: one button that ends where theirs do, 208 to 280 on the card as Remove is.
// What it brings in each of the five states.
void the_calendars_entry_has_connect_or_remove_in_every_state() {
    // not connected, the browser open, cancelled or failed, ended by Google: Connect, and the browser comes
    for (const KeyLine l : {KeyLine::None, KeyLine::Browser, KeyLine::Failed, KeyLine::Ended}) {
        Sim s;
        openMenu(s);
        say(s, 3, l);
        toPage(s);
        CHECK(s.f.keys.line[3] == l);
        CHECK(s.click(GetX, entryY(3)).empty());
        CHECK(s.click(57, entryY(3)).empty() && s.click(131, entryY(3)).empty());
        CHECK(s.click(RightX, entryY(3) - 16).empty() && s.click(RightX, entryY(3) + 16).empty());
        CHECK(asks(s.click(59, entryY(3) - 13), Action::Connect, 3));
        s.wait(1);
        CHECK(s.f.front != Front::Menu);   // the menu closes, as at Get
    }
    Sim s;   // connected: Remove, which asks "Sure?" as the others do, and the menu stays
    openMenu(s);
    say(s, 3, KeyLine::Works);
    toPage(s);
    CHECK(s.click(59, entryY(3)).empty() && s.f.keys.sure == 3);
    s.wait(.5);
    CHECK(asks(s.click(129, entryY(3) + 13), Action::RemoveKey, 3));
    s.wait(1);
    CHECK(s.f.front == Front::Menu && s.f.keys.open);
}

// Spotify's entry. Without its Client ID it has Get and Paste where every key's are. With it Paste, 58 wide from 144 to
// 202 on the card, beside Connect, which is the calendar's: and so they stay while "Copy the ID first" is shown (said over
// the line, so it is said again before each click). Signed in there is Remove alone.
void spotifys_row_has_the_buttons_of_its_state() {
    const auto page = [](Sim& s, KeyLine l, bool copy) {
        openMenu(s);
        toPage(s);
        say(s, 2, l);
        if (copy) say(s, 2, KeyLine::Copy);
    };
    for (const bool copy : {false, true}) {   // no ID
        Sim s;
        page(s, KeyLine::None, copy);
        CHECK(s.click(-4, entryY(2)).empty());
        if (copy) say(s, 2, KeyLine::Copy);
        CHECK(asks(s.click(RightX, entryY(2)), Action::PasteKey, 2));
        if (copy) say(s, 2, KeyLine::Copy);
        CHECK(asks(s.click(GetX, entryY(2)), Action::GetKey, 2));
        s.wait(1);
        CHECK(s.f.front != Front::Menu);
    }
    // the ID and no sign-in, the browser open, cancelled or failed, ended by Spotify: Paste and Connect
    for (const KeyLine l : {KeyLine::Saved, KeyLine::Browser, KeyLine::Failed, KeyLine::Ended}) {
        for (const bool copy : {false, true}) {
            Sim s;
            page(s, l, copy);
            for (const float x : {-8.f, 54.f, 57.f, 131.f}) {   // beside them and between them
                CHECK(s.click(x, entryY(2)).empty());
                if (copy) say(s, 2, KeyLine::Copy);
            }
            for (const float x : {-4.f, 23.f, 50.f}) {
                CHECK(asks(s.click(x, entryY(2)), Action::PasteKey, 2));
                if (copy) say(s, 2, KeyLine::Copy);
            }
            s.wait(1);
            CHECK(s.f.front == Front::Menu && s.f.keys.open);   // Paste leaves the menu: the clipboard may hold no ID
            CHECK(asks(s.click(129, entryY(2)), Action::Connect, 2));
            s.wait(1);
            CHECK(s.f.front != Front::Menu);   // the browser comes
        }
    }
    Sim s;   // signed in: Remove, which asks "Sure?", and no Paste beside it
    page(s, KeyLine::Works, false);
    CHECK(s.click(-4, entryY(2)).empty() && s.click(23, entryY(2)).empty() && s.f.keys.sure == -1);
    CHECK(s.click(59, entryY(2)).empty() && s.f.keys.sure == 2);
    s.wait(.5);
    CHECK(asks(s.click(129, entryY(2)), Action::RemoveKey, 2));
    s.wait(1);
    CHECK(s.f.front == Front::Menu && s.f.keys.open);
    // a pasted ID starts the sign-in at once: the menu goes then, as at Connect
    s.logic.shutMenu(s.t);
    s.wait(1);
    CHECK(s.f.front != Front::Menu);
}

void opening_the_api_keys_page_asks_for_the_try_once() {
    Sim s;
    openMenu(s);
    s.wait(1);
    CHECK(s.logic.actions().empty());   // not the menu
    CHECK(asks(s.click(0, RowKeys), Action::TryKeys, 0));
    s.wait(3);
    CHECK(s.logic.actions().empty());
    // a try that begins puts away what was said of the last one
    say(s, 1, KeyLine::Refused);
    say(s, 1, KeyLine::Checking);
    CHECK(s.f.keys.line[1] == KeyLine::Checking);
    CHECK(s.click(0, PageBack).empty());
    s.wait(2);
    CHECK(asks(s.click(0, RowKeys), Action::TryKeys, 0));   // once for each opening
}

// ---------------------------------------------------------------- the menu's update row

// what the engine says it is at, and the row's words with 0.2.0 as the newer version found
void engine(Sim& s, Updating u) { s.logic.update(u, s.t), s.f = s.logic.step(s.t); }
std::wstring updateRow(const Sim& s) { return updateWords(s.f.update, L"0.2.0"); }
void closeAndOpenAgain(Sim& s) {
    rightClick(s, 0, 100);
    s.gone();
    s.wait(1);
    s.point(-70, 29);
    rightClick(s, -70, 29);
    s.wait(1);
}

void check_for_updates_is_asked_once_and_the_menu_stays() {
    Sim s;
    openMenu(s);
    CHECK(updateRow(s) == L"Check for updates");
    CHECK(one(s.click(0, RowUpdate), Action::CheckUpdate));
    CHECK(updateRow(s) == L"Checking\x2026");  // at once
    s.wait(3);
    CHECK(s.f.front == Front::Menu && s.logic.actions().empty());
    CHECK(s.click(0, RowUpdate).empty());  // while it is under way a click is nothing
    engine(s, Updating::Getting);
    CHECK(s.click(0, RowUpdate).empty() && updateRow(s) == L"Getting 0.2.0\x2026");
    engine(s, Updating::Offline);
    CHECK(one(s.click(0, RowUpdate), Action::CheckUpdate) && updateRow(s) == L"Checking\x2026");  // the next click tries again
    engine(s, Updating::Offline);  // and how that ends is shown, though it ended as before
    CHECK(updateRow(s) == L"GitHub can't be reached");
    Sim d;  // with the demo choices nothing is asked: up to date after a second
    openMenu(d, true);
    CHECK(d.click(0, RowUpdate).empty() && updateRow(d) == L"Checking\x2026");
    d.wait(.9);
    CHECK(updateRow(d) == L"Checking\x2026");
    d.wait(.2);
    CHECK(updateRow(d) == L"Up to date" && d.logic.actions().empty() && d.f.front == Front::Menu);
}

void the_update_rows_end_stands_until_the_menu_closes() {
    const std::pair<Updating, const wchar_t*> ends[] = {{Updating::UpToDate, L"Up to date"}, {Updating::Offline, L"GitHub can't be reached"},
        {Updating::Failed, L"The update failed"}, {Updating::NotAllowed, L"Windows didn't allow it"}};
    for (const auto& [state, words] : ends) {
        Sim s;
        openMenu(s);
        s.click(0, RowUpdate);
        engine(s, state);
        s.wait(10);
        CHECK(updateRow(s) == words);
        closeAndOpenAgain(s);
        engine(s, state);  // the engine says it still: that is nothing new
        CHECK(s.f.front == Front::Menu && updateRow(s) == L"Check for updates");
    }
    Sim s;  // under way it is there again when the menu is opened again, how it ends while the menu is closed is not
    openMenu(s);
    s.click(0, RowUpdate);
    engine(s, Updating::Getting);
    closeAndOpenAgain(s);
    CHECK(updateRow(s) == L"Getting 0.2.0\x2026");
    s.point(0, 480);  // the mouse leaves
    s.wait(1);
    CHECK(s.f.front != Front::Menu);
    engine(s, Updating::Failed);
    s.gone();
    s.wait(1);
    s.point(-70, 29);
    rightClick(s, -70, 29);
    s.wait(1);
    CHECK(s.f.front == Front::Menu && updateRow(s) == L"Check for updates");
}

// the row and Quit below it, with the monitors' row and without, and the made-up player's choices below those
void the_update_row_and_quit_are_hit_where_they_are_drawn() {
    for (const int monitors : {1, 2}) {
        const float down = monitors > 1 ? 40.f : 0;
        const auto open = [&](Sim& s, bool demo) {
            s.logic.screens(monitors, 0, s.t);
            openMenu(s, demo);
            s.wait(1);
            s.logic.actions();
        };
        for (const float y : {RowUpdate - 19, RowUpdate + 19}) {
            Sim s;
            open(s, false);
            CHECK(one(s.click(-148, y + down), Action::CheckUpdate));
        }
        Sim q;
        open(q, false);
        const auto quit = q.click(0, RowQuit - 19 + down);
        CHECK(quit.size() == 1 && quit[0].kind == Action::Menu && quit[0].item == Control::Quit);
        Sim d;
        open(d, true);
        NEAR(d.f.h, 544 + down, .01);
        const auto first = d.click(-89, DemoFirst + down);
        CHECK(first.size() == 1 && first[0].item == Control::Demo);
    }
}

// ---------------------------------------------------------------- the menu's Monitor row

// With more than one monitor a row lies under the timer's, where Pause lies with one; all below it is 40 lower. Its
// numbers are where the sizes are.
constexpr float RowScreen = RowPause, Lower = 40;
constexpr float screenX(int i) { return -29.f + 46 * i; }
Control screenAt(int i) { return static_cast<Control>(static_cast<int>(Control::Screen1) + i); }

// music in the slim pill on monitor `at` of `count`, and the menu opened on it
Sim menuOn(int count, int at = 0, bool demo = false) {
    Sim s;
    s.logic.screens(count, at, s.t);
    openMenu(s, demo);
    s.wait(1);  // the card at rest
    s.logic.actions();
    return s;
}
// frame by frame until it asks for the move, `most` seconds at the longest. The actions before it are thrown away.
bool untilMove(Sim& s, double most = 2) {
    for (const double end = s.t + most; s.t < end;) {
        s.wait(1.0 / 60);
        for (const Action& a : s.logic.actions())
            if (a.kind == Action::Move) return true;
    }
    return false;
}
void moved(Sim& s) { s.logic.moved(s.t), s.f = s.logic.step(s.t); }

void with_one_monitor_the_menu_has_no_monitor_row() {
    Sim s = menuOn(1);
    NEAR(s.f.h, 432, .01);
    const std::vector<Action> asked = s.click(screenX(1), RowScreen);  // where the row would be: Pause, as ever
    CHECK(asked.size() == 1 && asked[0].kind == Action::Menu && asked[0].item == Control::Pause);
    NEAR(menuOn(1, 0, true).f.h, 544, .01);
}

void with_two_to_four_monitors_the_menu_has_a_row_of_their_numbers() {
    for (int n = 2; n <= 4; ++n) {
        NEAR(menuOn(n).f.h, 472, .01);
        for (int k = 1; k < n; ++k) {
            Sim s = menuOn(n);
            s.point(screenX(k), RowScreen);
            s.wait(.3);
            CHECK(s.f.lit == screenAt(k));
            const std::vector<Action> asked = s.click(screenX(k), RowScreen);
            CHECK(asked.size() == 1 && asked[0].kind == Action::Menu && asked[0].item == screenAt(k));
        }
        Sim s = menuOn(n);
        CHECK(s.click(-100, RowScreen).empty() && s.f.front == Front::Menu);  // the word
        if (n < 4) CHECK(s.click(screenX(n), RowScreen).empty() && s.f.front == Front::Menu);  // past the last
    }
    // the boxes: 46 each, from card x 98, as the sizes'
    for (const auto& [x, k] : {std::pair{143.f, -1}, {145.f, 1}, {189.f, 1}, {191.f, 2}, {235.f, 2}, {237.f, 3}, {281.f, 3}, {283.f, -1}}) {
        Sim s = menuOn(4);
        const std::vector<Action> asked = s.click(x - 150, RowScreen);
        check(k < 0 ? asked.empty() : asked.size() == 1 && asked[0].item == screenAt(k), std::to_string(x).c_str(), __LINE__);
    }
}

void the_rows_under_the_monitors_are_40_lower() {
    struct Row { float x, y; Control is; };
    for (const Row& row : {Row{0, RowPause, Control::Pause}, Row{0, RowStartup, Control::Startup}, Row{0, RowQuit, Control::Quit},
                           Row{-89, DemoFirst, Control::Demo}, Row{0, DemoFirst + 84, Control::DemoEnd}}) {
        Sim s = menuOn(2, 0, true);
        NEAR(s.f.h, 584, .01);
        const std::vector<Action> asked = s.click(row.x, row.y + Lower);
        CHECK(asked.size() == 1 && asked[0].item == row.is);
    }
}

void the_number_it_is_on_does_nothing() {
    for (int at = 0; at < 3; ++at) {
        Sim s = menuOn(3, at);
        CHECK(s.click(screenX(at), RowScreen).empty());
        CHECK(!untilMove(s, 1));
        CHECK(s.f.front == Front::Menu && s.f.look == Look::Large);
    }
    // on a fifth monitor none of the four numbers is the one it is on
    Sim s = menuOn(4, -1);
    CHECK(s.click(screenX(0), RowScreen).size() == 1);
}

void a_choice_slides_into_the_line_asks_for_the_move_once_and_comes_out() {
    Sim s = menuOn(2);
    s.click(screenX(1), RowScreen);
    CHECK(s.f.front != Front::Menu);
    const double chosen = s.t;
    double asked = 0;
    int moves = 0;
    float last = s.f.h;
    for (const double end = s.t + 2; s.t < end;) {
        s.wait(1.0 / 60);
        CHECK(s.f.h <= last);  // only ever into the line
        last = s.f.h;
        if (s.t - chosen > .1) CHECK(s.f.largeMenu.opacity == 0);  // as a turn of the wheel up: the light goes out first
        const double wake = s.logic.nextWake(s.t);
        for (const Action& a : s.logic.actions()) {
            CHECK(a.kind == Action::Move);
            CHECK(wake == 0);  // the caller is not left asleep on it
            CHECK(s.f.look == Look::Strip && s.f.h == 4 && s.f.w == 120 && s.f.top == 0);  // only in the line
            ++moves, asked = s.t;
        }
    }
    CHECK(moves == 1);
    CHECK(asked - chosen < .45);  // at once, as the wheel's way
    CHECK(s.f.look == Look::Strip);  // the line until it is told that it has moved
    moved(s);
    const Frame& early = s.wait(.05);
    CHECK(early.look == Look::Slim && early.h > 4 && early.h < 36);
    s.wait(2);
    CHECK(s.f.look == Look::Slim && s.f.front == Front::Music);
    NEAR(s.f.h, 36.7, .01);
    CHECK(s.logic.actions().empty());
    moved(s);  // nothing was asked: nothing happens
    CHECK(s.wait(1).look == Look::Slim);
}

void it_comes_out_of_the_line_as_by_a_turn_of_the_wheel_down_on_it() {
    Sim s = menuOn(2);
    s.click(screenX(1), RowScreen);
    CHECK(untilMove(s));
    Sim w = playing();
    w.point(-70, 29);
    w.wheel();
    w.gone();
    w.wait(1);
    w.point(-50, 5);
    w.wheel(-15);
    moved(s);
    const double a = s.t, b = w.t;
    for (const double at : {.05, .1, .2}) {  // then the pointer of the other has rested on it long enough to open it
        NEAR(s.to(a + at).h, w.to(b + at).h, .05);
        NEAR(s.f.slimMusic.opacity, w.f.slimMusic.opacity, .02);
    }
}

void with_reduced_motion_it_changes_monitor_without_a_slide() {
    Sim s = menuOn(2);
    s.logic.reducedMotion(true);
    s.click(screenX(1), RowScreen);
    bool asked = false;
    for (const double end = s.t + .3; s.t < end && !asked;) {
        CHECK(s.wait(1.0 / 60).h == 4);
        for (const Action& a : s.logic.actions()) asked |= a.kind == Action::Move;
    }
    CHECK(asked);
    moved(s);
    NEAR(s.wait(1.0 / 60).h, 36.7, .01);
}

void with_nothing_to_show_only_the_line_changes_monitor() {
    Sim s;
    s.logic.screens(2, 0, s.t);
    rightClick(s, 0, 2);
    s.wait(1);
    s.click(screenX(1), RowScreen);
    CHECK(untilMove(s));
    moved(s);
    s.wait(2);
    CHECK(s.f.look == Look::Slim && s.f.front == Front::None);
}

void on_the_way_nothing_opens_it_and_nothing_stops_it() {
    struct Disturbance { const char* name; void (*does)(Sim&); };
    const Disturbance all[] = {
        {"a right click on the line", [](Sim& s) { rightClick(s, 0, 2); }},
        {"a right click where the menu was", [](Sim& s) { rightClick(s, screenX(0), RowScreen); }},
        {"a turn of the wheel up", [](Sim& s) { s.point(0, 2), s.wheel(); }},
        {"a turn of the wheel down", [](Sim& s) { s.point(0, 2), s.wheel(-120); }},
        {"a new song", [](Sim& s) { s.logic.newSong(s.t), s.play(false); }},
        {"the pointer on the line, and on the menu's place", [](Sim& s) { s.point(0, 2), s.point(-70, 29); }},
        {"a click on the line", [](Sim& s) { s.press(0, 2), s.release(0, 2); }},
    };
    for (const Disturbance& d : all) {
        Sim s = menuOn(2);
        s.click(screenX(1), RowScreen);
        s.logic.actions();
        s.wait(.1);
        d.does(s);
        check(s.f.front != Front::Menu && s.f.look == Look::Strip, d.name, __LINE__);
        check(untilMove(s), d.name, __LINE__);
        check(s.f.look == Look::Strip, d.name, __LINE__);
        d.does(s);  // and in the line, before it has moved
        check(s.f.front != Front::Menu && s.f.look == Look::Strip, d.name, __LINE__);
        check(!untilMove(s, .5), d.name, __LINE__);  // asked once
        moved(s);
        s.gone();
        s.wait(2);
        check(s.f.look == Look::Slim && s.f.front == Front::Music, d.name, __LINE__);
    }
    // Claude's question: it sparks on the line and has the pill on the other monitor
    Sim s = menuOn(2);
    s.click(screenX(1), RowScreen);
    s.wait(.1);
    s.tell({session("a", Needs, s.t)});
    CHECK(s.f.look == Look::Strip && s.f.spark < .9f);
    CHECK(untilMove(s));
    moved(s);
    s.gone();
    s.wait(2);
    CHECK(pillOf(s.f, Front::Claude));
    // full screen on the way: it still moves, and stays the line until that is over
    Sim full = menuOn(2);
    full.click(screenX(1), RowScreen);
    full.wait(.1);
    full.logic.fullScreen(true, full.t);
    CHECK(untilMove(full));
    moved(full);
    CHECK(full.wait(2).look == Look::Strip);
    full.logic.fullScreen(false, full.t);
    CHECK(full.wait(2).look == Look::Slim);
}

void the_pointer_left_on_the_old_monitor_opens_nothing() {
    for (const float x : {-1600.f, 1600.f}) {
        Sim s = menuOn(2);
        s.click(screenX(1), RowScreen);
        CHECK(untilMove(s));
        moved(s);
        s.point(x, RowScreen);  // where the pointer is now, as seen from the other monitor
        for (const double end = s.t + 3; s.t < end;) {
            s.wait(1.0 / 60);
            CHECK(s.f.look == Look::Slim && s.f.idle && s.f.lit == Control::None);
        }
    }
}

// What it heard of the pointer on the way was as seen from the monitor it left: after the move that is no place on it.
void a_pointer_heard_on_the_way_is_not_on_the_island_after_the_move() {
    Sim s = menuOn(2);
    s.click(screenX(1), RowScreen);
    CHECK(untilMove(s));
    s.point(-70, 29);  // the slim pill's place, on the monitor it leaves
    moved(s);
    s.wait(2);
    s.keys(true);
    CHECK(!s.logic.onShape() && !s.logic.seeThrough());
}

// another monitor lies above: a pointer over the top edge is off the island in every look
void a_pointer_above_the_top_edge_is_outside_in_every_look() {
    struct State { const char* name; float x, y; void (*make)(Sim&); };
    const State states[] = {
        {"the line", 0, 2, [](Sim& s) { s.logic.fullScreen(true, 0); }},
        {"the slim pill", -70, 29, [](Sim& s) { s.play(); }},
        {"a pill out of the line", 0, 5, [](Sim& s) { s.logic.fullScreen(true, 0); }},
        {"the open player", -70, 29, [](Sim& s) { s.play(), s.openOn(); }},
        {"Claude's card", 0, 29, [](Sim& s) { s.tell({session("a", Working, 0)}), s.wait(2), s.click(0, 29); }},
        {"the menu", -70, 29, [](Sim& s) { openMenu(s); }},
        {"the circle", ClaudeCircle, 29, [](Sim& s) { s.play(), s.tell({session("a", Working, 0)}); }},
    };
    for (const State& state : states)
        for (const float above : {-1.f, -400.f}) {
            Sim s;
            state.make(s);
            s.wait(2);
            s.point(state.x, state.y);
            s.wait(2);
            check(!s.f.idle, state.name, __LINE__);
            s.point(state.x, above);
            s.wait(1);
            check(s.f.idle && s.f.lit == Control::None, state.name, __LINE__);
            Sim fresh;  // and coming from nowhere it is no use of it either
            state.make(fresh);
            fresh.wait(2);
            fresh.gone();
            fresh.wait(1);
            fresh.point(state.x, above);
            check(fresh.f.idle, state.name, __LINE__);  // not even for the moment until a leaving would end it
            fresh.wait(1);
            check(fresh.f.idle, state.name, __LINE__);
        }
}

void a_monitor_that_comes_or_goes_while_the_menu_is_open_takes_its_row_along() {
    Sim s = menuOn(2);
    s.logic.screens(1, 0, s.t);
    s.wait(1);
    CHECK(s.f.front == Front::Menu);
    NEAR(s.f.h, 432, .01);
    s.logic.screens(3, 2, s.t);
    s.wait(1);
    NEAR(s.f.h, 472, .01);
    CHECK(s.click(screenX(2), RowScreen).empty());  // where it is now
    CHECK(s.click(screenX(0), RowScreen).size() == 1);
}

// ---------------------------------------------------------------- the wheel: the hand's way, and from near the island
//

void a_touchpads_delta_is_turned_round_where_the_page_follows_the_fingers() {
    CHECK(handWay(120, false, 0) == 120);   // a mouse's wheel turned up is up, however the touchpad is set
    CHECK(handWay(-120, false, 0) == -120);
    CHECK(handWay(120, false, 1) == 120);
    CHECK(handWay(-40, true, 0) == 40);     // fingers up: the page follows them, and goes down
    CHECK(handWay(40, true, 0) == -40);
    CHECK(handWay(40, true, 1) == 40);      // "Down motion scrolls down"
    CHECK(handWay(-40, true, 0xffffffff) == -40);
}

// what stays once the pointer has gone
Look left(Sim s) {
    s.gone();
    s.wait(1);
    return s.f.look;
}

// measured on the owner's touchpad: one swipe, its steps 7 to 20 ms apart, and one the other way in its middle
constexpr int kSwipe[] = {313, 152, 162, 180, 257, 318, 109, -376, 408, 324};

void a_lone_step_the_other_way_is_none_of_a_touchpads_swipe() {
    for (const int way : {1, -1}) {   // up hides it, and down brings it back
        Sim s = playing();
        s.point(0, 29);
        if (way < 0) s.wheel(), s.wait(1), s.point(-50, 5), s.wait(.31);
        for (const int step : kSwipe) {
            s.swipe(way * step);
            CHECK(left(s) == (way > 0 ? Look::Strip : Look::Slim));
            s.wait(.012);
        }
    }
    Sim down = playing();   // down on the island: it is pressed, and the stray step up hides nothing
    down.point(0, 29);
    for (const int step : kSwipe) {
        down.swipe(-step);
        CHECK(down.f.look == Look::Slim);
        down.wait(.012);
    }
    Sim little = playing();   // nor does a stray step down press it
    little.point(0, 29);
    little.swipe(7);
    little.swipe(-376);
    CHECK(little.wait(.05).squish == 0);
    little.swipe(408);
    CHECK(left(little) == Look::Strip);
}

void a_touchpad_turned_round_while_the_swipe_still_runs_out_counts_from_the_second_step() {
    for (const int way : {1, -1}) {
        Sim s = playing();
        s.point(0, 29);
        if (way < 0) s.wheel(), s.wait(1), s.point(-50, 5), s.wait(.31);
        const Look did = way > 0 ? Look::Strip : Look::Slim, undone = way > 0 ? Look::Slim : Look::Strip;
        for (const int step : {313, 152, 162, 60, 31, 12, 7}) s.swipe(way * step), s.wait(.015);
        s.swipe(way * -9);
        CHECK(left(s) == did);   // one alone may be a stray
        s.wait(.01);
        s.swipe(way * -150);
        CHECK(left(s) == undone);
    }
    Sim again = playing();   // and a new swipe's first step counts at once, whichever way the last one went
    again.point(0, 29);
    again.swipe(20);
    again.wait(.31);
    again.point(-50, 5);
    again.wait(.1);
    again.swipe(-20);
    CHECK(left(again) == Look::Slim);
}

// 80 beside the slim pill and its circle, 50 below it, up to the screen's edge. The song's pill is 193 wide and 36.7 high
// at 11.3; with Claude at work beside it there is the circle too, and the two are 237.2 wide.
void a_turn_near_the_slim_pill_is_the_islands_too() {
    struct Spot { float x, y; bool near, claude = false; };
    for (const Spot& at : {Spot{-176, 29, true}, Spot{176, 29, true}, Spot{0, 97.5f, true}, Spot{170, 0, true}, Spot{-176, 97, true},
                           Spot{-178, 29, false}, Spot{178, 29, false}, Spot{0, 99, false}, Spot{0, -1, false},
                           Spot{198, 29, true, true}, Spot{-198, 29, true, true}, Spot{200, 29, false, true}}) {
        Sim s = at.claude ? busy() : playing();
        s.point(at.x, at.y);
        s.wheel();
        const bool hid = s.wait(1).look == Look::Strip;
        check(hid == at.near, ("up at " + std::to_string(at.x) + ", " + std::to_string(at.y)).c_str(), __LINE__);
        if (!hid) continue;
        s.wait(.31);
        s.wheel(-120);   // the other way from the same spot
        check(s.wait(1).look == Look::Slim, "... and back from there", __LINE__);
    }
    Sim down = playing();   // down there presses it, as on it
    down.point(0, 90);
    down.wheel(-120);
    CHECK(down.wait(.05).squish > 2);
}

// while only the line shows, it is near the pill it would be: 193 wide with nothing on
void near_the_pill_it_would_be_while_it_is_only_the_line() {
    for (const float x : {174.f, 178.f}) {
        Sim s;
        s.point(x, 90);
        s.wheel();
        s.gone();
        s.play();
        s.wait(2);
        check(s.f.look == (x < 176.5f ? Look::Strip : Look::Slim), "tucked away before there was anything", __LINE__);
    }
}

// the pill can be another one by then: a lyric pill of 420 is the line, and the next song has no lyrics
void where_it_was_hidden_the_other_way_brings_it_back_though_the_pill_would_be_narrower() {
    Sim s = wideLyrics(false);
    s.point(280, 60);
    s.wheel();
    s.wait(.31);
    s.play(false);
    s.wait(5);
    const Logic::Box heard = s.logic.reach();
    CHECK(heard.r >= 290);   // and it is still heard there
    s.wheel(-120);
    CHECK(left(s) == Look::Slim);
    s.wait(.31);
    s.wheel(-120);   // shown again, it is near the pill that is there now: 280 is not
    CHECK(s.wait(.05).squish == 0);
}

void near_an_open_card_counts_and_so_does_the_card_itself() {
    Sim s = wideLyrics(false);   // a lyric pill 420 wide: it reaches 80 past itself, to 290, and its card only to 204
    s.openOn(0, 29);
    CHECK(s.f.look == Look::Large);
    s.point(250, 60);
    s.wheel();
    CHECK(s.wait(1).look == Look::Strip);
    Sim beyond = wideLyrics(false);
    beyond.openOn(0, 29);
    beyond.point(300, 60);
    beyond.wheel();
    beyond.point(0, 100);
    CHECK(beyond.wait(1).look == Look::Large);
    const Logic::Box card = beyond.logic.reach();   // what hears the wheel: near the pill, and all of the card
    CHECK(card.l <= -290 && card.r >= 290 && card.t <= 0 && card.b >= 11.3 + beyond.f.h - .01);
    const Logic::Box pill = playing().logic.reach();
    NEAR(pill.l, -176.5, .01);
    NEAR(pill.r, 176.5, .01);
    NEAR(pill.t, 0, .01);
    NEAR(pill.b, 98, .01);
}

void near_it_nothing_but_the_wheel_is_different() {
    Sim s = playing();
    s.point(170, 60);
    s.wait(2);
    CHECK(s.f.look == Look::Slim && !s.logic.onShape() && !s.logic.pointerMatters());
    CHECK(s.click(170, 60).empty());
    s.wait(2);
    CHECK(s.f.look == Look::Slim);
    Sim line;
    line.logic.fullScreen(true, 0);
    line.point(100, 5);   // beside the line's 160: still nothing comes out
    CHECK(line.wait(2).look == Look::Strip);
}

void near_it_a_key_or_button_down_full_screen_pause_menu_and_a_held_bar_keep_the_turn() {
    Sim held = playing();
    held.point(170, 29);
    held.keys(true);   // Ctrl there is the zoom of the window below, not see-through
    held.heldWheel();
    CHECK(held.wait(1).look == Look::Slim && !held.logic.seeThrough());
    held.heldWheel(-120);
    CHECK(held.wait(.05).squish == 0);
    held.point(0, 29);   // on the island they are as they were: Alt, or a button down, and the wheel still counts
    held.heldWheel();
    CHECK(held.wait(1).look == Look::Strip);

    Sim through = playing();   // see-through: just under the pill the pointer has not left it yet
    through.point(0, 29);
    through.keys(true);
    through.point(0, 52);
    through.wheel();
    CHECK(through.logic.seeThrough() && through.wait(1).look == Look::Slim);

    Sim gone = playing();   // the screen is locked: there is no pointer near anything
    gone.point(170, 29);
    gone.gone();
    gone.wheel();
    CHECK(gone.wait(2).look == Look::Slim);

    Sim full = playing();
    full.logic.fullScreen(true, full.t);
    full.point(170, 29);
    full.wheel();
    full.logic.fullScreen(false, full.t);
    CHECK(full.wait(2).look == Look::Slim);

    Sim paused = playing();
    paused.logic.pauseIsland(true, paused.t);
    paused.point(170, 29);
    paused.wheel();
    paused.logic.pauseIsland(false, paused.t);
    CHECK(paused.wait(2).look == Look::Slim);

    Sim menu;
    openMenu(menu);
    menu.point(170, 29);   // beside the menu's 300
    menu.wheel();
    menu.wait(2);
    CHECK(menu.f.look == Look::Slim);

    Sim bar = onBar();
    bar.press(barX(100), BarY);
    bar.point(170, 5);
    bar.wheel();
    bar.release(170, 5);
    CHECK(bar.wait(2).look != Look::Strip);

    Sim moving = menuOn(2);   // the island is on its way to another monitor
    moving.click(screenX(1), RowScreen);
    CHECK(untilMove(moving));
    moving.play();
    moving.point(100, 29);
    moving.wheel();
    moving.logic.moved(moving.t);
    moving.gone();
    CHECK(moving.wait(2).look == Look::Slim);
}

// ---------------------------------------------------------------- a call rings (10-calls.md, section 1)

// The card's left edge is at -204 and its top at 11.3: the middles of its two buttons.
constexpr float DeclineX = -204 + kNoteMain, AcceptX = -204 + kNoteStop, CallY = 11.3f + kNoteCard / 2;

void rings(Sim& s, unsigned id) {
    Call c;
    c.id = id, c.name = L"Marin Vale";
    s.logic.call(c, s.t);
    s.f = s.logic.step(s.t);
}
void stops(Sim& s) {
    s.logic.call({}, s.t);
    s.f = s.logic.step(s.t);
}
bool callCard(const Frame& f) { return f.look == Look::Large && f.front == Front::Note && f.note == NoteKind::Call; }
bool did(const std::vector<Action>& a, Action::Kind kind, unsigned id) { return a.size() == 1 && a[0].kind == kind && a[0].request == id; }
// call 7 rings where nothing else is on, and 2 s later its card lies still and its buttons are armed
Sim called() {
    Sim s;
    rings(s, 7);
    s.wait(2);
    return s;
}

void a_call_sparks_and_opens_its_card_by_itself() {
    for (bool song : {false, true}) {
        Sim s;
        if (song) s.play();
        s.to(2);
        rings(s, 1);
        CHECK(s.f.spark < .1f);
        s.wait(1.5);
        CHECK(callCard(s.f));
        NEAR(s.f.w, 408, .01);
        NEAR(s.f.h, 88, .01);
        NEAR(s.f.top, 11.3, .01);
        NEAR(s.f.left, -204, .01);
        CHECK(s.f.largeNote.opacity > .99f);
    }
}

void a_call_stays_open_wherever_the_mouse_is_and_sparks_every_5_seconds() {
    Sim s;
    s.play();
    s.to(2);
    rings(s, 1);
    s.point(-70, 29);
    s.wait(1);
    s.point(0, 320);
    s.wait(1);
    s.gone();
    s.wait(1);
    CHECK(callCard(s.f));
    SPARKS_AT(s, 7);
    SPARKS_AT(s, 12);
    s.wait(120);
    CHECK(callCard(s.f));
}

void a_call_goes_over_everything_with_no_circle() {
    struct Before { const char* name; std::function<void(Sim&)> set; };
    const Before befores[] = {
        {"nothing", [](Sim&) {}},
        {"a song", [](Sim& s) { s.play(); }},
        {"a question beside a song", [](Sim& s) { s.play(), s.tell({session("a", Needs, 0)}); }},
        {"a timer and a song", [](Sim& s) { s.play(), s.logic.timer(300, s.t); }},
        {"a meeting's pill", [](Sim& s) { s.play(), s.logic.meeting("m", s.t + 500, 0, s.t); }},
        {"a short note", [](Sim& s) { s.logic.notice(NoteKind::Power, 30, s.t); }},
        {"a screenshot", [](Sim& s) { s.logic.shot(1, true, s.t); }},
        {"the open player", [](Sim& s) { s.play(), s.openOn(); }},
        {"the open Claude card", [](Sim& s) { s = asking(); }},
        {"the open menu", [](Sim& s) { openMenu(s); }},
        {"full screen", [](Sim& s) { s.logic.fullScreen(true, s.t), s.play(); }},
        {"tucked away", [](Sim& s) { s.play(), s.wait(2), s.point(-70, 29), s.wheel(), s.gone(); }},
    };
    for (const Before& before : befores) {
        Sim s;
        before.set(s);
        s.wait(3);
        rings(s, 1);
        s.wait(2);
        check(callCard(s.f), before.name, __LINE__);
        check(std::abs(s.f.w - 408) < .01f && std::abs(s.f.h - 88) < .01f && std::abs(s.f.left + 204) < .01f && s.f.split < .001f, before.name, __LINE__);
        check(s.f.largeMusic.opacity == 0 && s.f.largeClaude.opacity == 0 && s.f.largeMenu.opacity == 0, before.name, __LINE__);
    }
}

void no_menu_opens_over_a_call() {
    Sim s = called();
    rightClick(s, 0, CallY);
    s.wait(1);
    CHECK(callCard(s.f) && s.f.largeMenu.opacity == 0);
    NEAR(s.f.h, 88, .01);

    Sim was;   // nor does the one the call closed come back with the mouse
    openMenu(was);
    rings(was, 1);
    was.point(0, 320);
    was.point(0, CallY);
    was.wait(1);
    CHECK(callCard(was.f) && was.f.largeMenu.opacity == 0);
    NEAR(was.f.h, 88, .01);
}

// the menu closes, and an open player is not open again after the call
void after_a_call_nothing_that_was_open_is_open_again() {
    for (bool menu : {false, true}) {
        Sim s;
        if (menu) openMenu(s);
        else s.play(), s.openOn();
        rings(s, 1);
        s.wait(2);
        stops(s);
        s.wait(2);
        CHECK(s.f.look == Look::Slim && s.f.front == Front::Music);
    }
}

void a_held_button_of_the_mouse_holds_the_call_back_until_it_is_let_go() {
    for (bool cancel : {false, true}) {
        Sim s;
        s.play();
        s.wait(2);
        s.point(0, 29);
        s.press(0, 29);
        rings(s, 1);
        CHECK(s.f.spark < .1f);   // it rings, the card waits
        s.wait(3);
        CHECK(s.f.front == Front::Music && s.f.pressed == Control::Toggle);
        s.logic.actions();
        cancel ? s.cancel() : s.release(0, 29);
        CHECK(cancel ? s.logic.actions().empty() : one(s.logic.actions(), Action::Toggle));   // the press was still the song's
        s.wait(1.5);
        CHECK(callCard(s.f));
    }
    Sim shot;   // a press on the screenshot's pill
    shot.logic.shot(1, true, shot.t);
    shot.wait(2);
    shot.point(0, 29);
    shot.press(0, 29);
    rings(shot, 1);
    shot.wait(2);
    CHECK(shot.f.note == NoteKind::Shot);
    shot.release(0, 29);
    shot.wait(1.5);
    CHECK(callCard(shot.f));
}

void scroll_up_puts_this_call_into_the_line_and_the_mouse_or_a_scroll_down_brings_it_back() {
    Sim s;
    s.play();
    s.to(2);
    rings(s, 1);
    s.wait(1);
    s.point(0, CallY);
    s.wheel();
    s.gone();
    s.wait(1);
    CHECK(s.f.look == Look::Strip);
    NEAR(s.f.h, 4, .01);
    SPARKS_AT(s, 7);   // the sparks go on
    s.point(0, 5);     // the mouse on the line brings the card back, for as long as it is there
    s.wait(1);
    CHECK(callCard(s.f));
    s.gone();
    s.wait(1);
    CHECK(s.f.look == Look::Strip);
    s.point(1, 5);
    s.wait(.5);
    s.wheel(-120);     // and a scroll down there for good
    s.wait(.5);
    s.gone();
    s.wait(2);
    CHECK(callCard(s.f));
    s.point(0, CallY);
    s.wheel();
    s.gone();
    s.wait(1);
    stops(s);
    s.wait(2);
    CHECK(s.f.look == Look::Slim && s.f.front == Front::Music);   // not tucked away: it was not before the call
    rings(s, 2);
    s.wait(1);
    CHECK(callCard(s.f));   // the line was that call's alone
}

void after_a_call_a_tucked_or_full_screen_island_is_the_line_again() {
    for (bool scrolled : {false, true}) {
        Sim s;
        s.play();
        s.wait(2);
        s.point(-70, 29);
        s.wheel();   // tucked away
        s.gone();
        s.wait(1);
        rings(s, 1);
        s.wait(1);
        CHECK(callCard(s.f));
        if (scrolled) {
            s.point(0, CallY);
            s.wheel();
            s.gone();
            s.wait(1);
            CHECK(s.f.look == Look::Strip);
        }
        stops(s);
        s.wait(2);
        CHECK(s.f.look == Look::Strip);
        s.point(0, 5);   // tucked as before: the line's mouse brings out the song
        s.wait(.2);      // before resting there opens it
        CHECK(s.f.look == Look::Slim && s.f.front == Front::Music);
    }
    Sim full;
    full.logic.fullScreen(true, 0);
    rings(full, 1);
    full.wait(1);
    CHECK(callCard(full.f));
    full.point(0, CallY);
    full.wheel();
    full.gone();
    full.wait(1);
    CHECK(full.f.look == Look::Strip);
    full.point(0, 5);
    full.wait(.5);
    full.wheel(-120);
    full.wait(.5);
    full.gone();
    full.wait(1);
    CHECK(callCard(full.f));
    stops(full);
    full.wait(2);
    CHECK(full.f.look == Look::Strip);
}

void a_click_of_the_hand_answers_the_call_that_rings() {
    for (bool accept : {false, true}) {
        Sim s = called();
        CHECK(did(hand(s, accept ? AcceptX : DeclineX, CallY), accept ? Action::Accept : Action::Decline, 7));
    }
    Sim body = called();   // the rest of the card does nothing
    CHECK(hand(body, -100, CallY).empty());
    body.wait(1);
    CHECK(callCard(body.f));
}

void the_calls_buttons_arm_as_allow_and_deny_do_and_an_unarmed_press_does_nothing() {
    Sim early;   // with reduced motion the card is at rest after a tenth of a second
    early.logic.reducedMotion(true);
    rings(early, 7);
    early.wait(.5);
    early.point(AcceptX, CallY);
    CHECK(early.f.lit == Control::None);
    early.press(AcceptX, CallY);
    CHECK(early.f.pressed == Control::None);   // not even the card's
    early.logic.actions();
    early.release(AcceptX, CallY);
    CHECK(early.logic.actions().empty());
    early.wait(.3);
    early.point(AcceptX, CallY);   // the same place again is no move
    CHECK(pressRelease(early, AcceptX, CallY).empty());
    early.point(AcceptX + 1, CallY);
    CHECK(early.f.lit == Control::Accept);
    early.press(AcceptX + 1, CallY);
    CHECK(early.f.pressed == Control::Accept);
    early.release(AcceptX + 1, CallY);
    CHECK(did(early.logic.actions(), Action::Accept, 7));

    Sim program = called();   // a pointer a program moved, and a press or a release that is not the hand's
    program.logic.pointer(DeclineX, CallY, program.t, false);
    CHECK(pressRelease(program, DeclineX, CallY).empty());
    program.point(DeclineX + 1, CallY);
    CHECK(pressRelease(program, DeclineX + 1, CallY, false, true).empty());
    CHECK(pressRelease(program, DeclineX + 1, CallY, true, false).empty());
    CHECK(callCard(program.f));
    CHECK(did(hand(program, DeclineX, CallY), Action::Decline, 7));
}

void after_a_click_the_card_goes_at_once_and_the_island_is_what_it_was() {
    Sim line = called();
    CHECK(did(hand(line, AcceptX, CallY), Action::Accept, 7));
    CHECK(line.f.front != Front::Note);
    rings(line, 7);   // the other side has not heard yet: it is told again
    line.wait(2);
    CHECK(line.f.look == Look::Slim && line.f.front == Front::None);
    line.wait(10);
    CHECK(line.f.spark >= .9f && std::isinf(line.logic.nextWake(line.t)));   // no spark, and nothing wakes

    Sim song;
    song.play();
    song.wait(2);
    rings(song, 7);
    song.wait(2);
    CHECK(did(hand(song, DeclineX, CallY), Action::Decline, 7));
    song.wait(2);
    CHECK(song.f.look == Look::Slim && song.f.front == Front::Music);
}

void a_call_that_stops_takes_its_card_and_for_half_a_second_a_click_there_does_nothing() {
    Sim s;
    s.play();
    s.wait(2);
    rings(s, 1);
    s.wait(1);
    stops(s);
    CHECK(s.f.front == Front::Music);
    s.wait(.2);
    CHECK(s.click(0, 29).empty());
    CHECK(s.f.lit == Control::None && s.f.pressed == Control::None);   // what lights up is what a click would press
    s.wait(.4);   // and the still mouse lights it once it would
    CHECK(s.f.lit == Control::Toggle);
    CHECK(one(s.click(1, 29), Action::Toggle));

    Sim held = called();   // a press held on the card as it goes asks for nothing
    held.point(-100, CallY);
    held.press(-100, CallY);
    stops(held);
    held.logic.actions();
    held.release(-100, CallY);
    CHECK(held.logic.actions().empty());

    Sim answered = called();   // and the second half of a double click that answered
    answered.logic.shot(1, true, answered.t);
    hand(answered, AcceptX, CallY);
    CHECK(answered.click(0, 29).empty());
}

void a_second_call_in_the_firsts_place_comes_out_and_arms_anew() {
    Sim s = called();
    s.point(AcceptX, CallY);
    s.wheel();   // the first is put into the line
    s.gone();
    s.wait(2);
    CHECK(s.f.look == Look::Strip);
    const double at = s.t;
    rings(s, 8);
    CHECK(s.f.spark < .1f);
    s.wait(1);
    CHECK(callCard(s.f));
    SPARKS_AT(s, at + 5);

    Sim up = called();   // while its card is up
    up.point(AcceptX, CallY);
    up.press(AcceptX, CallY);
    rings(up, 8);
    up.logic.actions();
    up.release(AcceptX, CallY);
    CHECK(up.logic.actions().empty());
    CHECK(hand(up, AcceptX + 2, CallY).empty());
    up.wait(.6);
    CHECK(did(hand(up, AcceptX + 1, CallY), Action::Accept, 8));
}

void a_paused_island_shows_nothing_of_a_call() {
    Sim s;
    s.logic.pauseIsland(true, 0);
    rings(s, 1);
    CHECK(s.f.spark >= .9f);
    s.wait(12);
    CHECK(s.f.look == Look::Strip && s.f.front != Front::Note && s.f.spark >= .9f);
    CHECK(std::isinf(s.logic.nextWake(s.t)));
    s.logic.pauseIsland(false, s.t);   // it still rings: now it is shown
    s.f = s.logic.step(s.t);
    CHECK(s.f.spark < .1f);
    s.wait(1);
    CHECK(callCard(s.f));
    s.logic.pauseIsland(true, s.t);
    s.wait(1);
    CHECK(s.f.look == Look::Strip);
}

void claudes_8_seconds_do_not_run_out_unseen_under_a_call() {
    Sim s;
    s.play();
    s.wait(2);
    s.tell({session("a", Needs, 2)});   // the spark, then 8 s from 2.9
    s.to(5);                            // 2.1 of them have run
    rings(s, 1);
    s.wait(30);
    stops(s);
    s.wait(5);
    CHECK(s.f.front == Front::Claude);
    s.wait(1.5);
    CHECK(s.f.front == Front::Music);

    for (ClaudeState state : {Needs, Done}) {   // one that came during the call has its turn after it
        Sim later;
        later.play();
        later.wait(2);
        later.tell({session("a", Working, 0)});
        rings(later, 1);
        later.wait(2);
        later.tell({session("a", state, later.t)});
        later.wait(30);
        CHECK(callCard(later.f));
        stops(later);
        later.wait(7);
        CHECK(later.f.front == Front::Claude);
        later.wait(2);
        CHECK(later.f.front == Front::Music);
    }

    Sim paused;   // over a paused song it keeps the pill, as ever
    paused.play();
    paused.wait(2);
    paused.pause();
    rings(paused, 1);
    paused.tell({session("a", Needs, paused.t)});
    paused.wait(20);
    stops(paused);
    paused.wait(20);
    CHECK(paused.f.front == Front::Claude);
}

void a_call_holds_on_another_monitor_with_reduced_motion_and_at_every_size() {
    Sim moving = menuOn(2);
    moving.click(screenX(1), RowScreen);
    rings(moving, 1);
    CHECK(untilMove(moving));
    CHECK(moving.f.look == Look::Strip);   // on its way it is the line
    moved(moving);
    moving.wait(1);
    CHECK(callCard(moving.f));

    for (double size : {.8, .9, 1.1}) {
        Sim s;
        s.logic.size(size, 0);
        rings(s, 7);
        s.wait(2);
        CHECK(callCard(s.f));
        CHECK(did(hand(s, AcceptX, CallY), Action::Accept, 7));
    }

    Sim still;
    still.logic.reducedMotion(true);
    rings(still, 7);
    still.wait(1);
    CHECK(callCard(still.f));
    CHECK(did(hand(still, DeclineX, CallY), Action::Decline, 7));
}

void a_ringing_call_wakes_the_island_only_for_its_sparks() {
    Sim s = called();
    NEAR(s.logic.nextWake(s.t), 5, 1e-9);
    stops(s);
    s.wait(2);
    CHECK(std::isinf(s.logic.nextWake(s.t)));
}

// ---------------------------------------------------------------- what the film of the ringing showed (10b)

void accept_and_decline_arm_half_a_second_after_they_can_be_seen() {
    Sim s;
    s.play();
    s.wait(2);
    rings(s, 7);
    for (int i = 0; i < 60 && s.f.largeNote.opacity == 0; ++i) s.wait(1.0 / 60);
    const double seen = s.t;
    s.to(seen + .4);
    s.point(AcceptX, CallY);
    CHECK(pressRelease(s, AcceptX, CallY).empty());
    s.to(seen + .6);
    CHECK(pressRelease(s, AcceptX, CallY).empty());   // it lay there: it must move first
    Call named;   // the name comes late: nothing sparks or moves for it, nor do the buttons arm again
    named.id = 7, named.name = L"Somebody else";
    const Frame before = s.f;
    s.logic.call(named, s.t);
    s.f = s.logic.step(s.t);
    CHECK(s.f.spark == before.spark && s.f.h == before.h && s.f.largeNote.opacity == before.largeNote.opacity);
    s.point(AcceptX + 1, CallY);
    CHECK(s.f.lit == Control::Accept);
    CHECK(did(pressRelease(s, AcceptX + 1, CallY), Action::Accept, 7));
}

void a_note_cards_words_begin_while_it_grows() {
    Sim s;
    s.play();
    s.wait(2);
    rings(s, 1);
    s.wait(.16);
    CHECK(s.f.largeNote.opacity > .5f && s.f.h < 80);
}

// 10b: the cover and the wave come in only when the card's words are gone and the shape is nearly the pill's height
void the_songs_cover_and_wave_wait_for_a_card_to_be_a_pill() {
    const auto timerCard = [](Sim& s) {
        s.logic.timer(300, s.t), s.wait(1);
        s.click(circleX(s.f), 29);
        s.gone(), s.wait(1);
        s.openOn(0, 29);
        CHECK(s.f.look == Look::Large && s.f.note == NoteKind::Timer);
    };
    struct Way { const char* name; std::function<void(Sim&)> card, away; };
    const Way ways[] = {
        {"a call that stops", [](Sim& s) { rings(s, 1), s.wait(2); }, [](Sim& s) { stops(s); }},
        {"a call declined", [](Sim& s) { rings(s, 1), s.wait(2); }, [](Sim& s) { hand(s, DeclineX, CallY); }},
        {"the timer's card crossed out", timerCard, [](Sim& s) { s.click(DeclineX + 58, CallY); }},
        {"the meeting's card crossed out",
         [](Sim& s) {
             s.logic.meeting("m", s.t + 500, 0, s.t), s.wait(1);
             s.openOn(0, 29);
             CHECK(s.f.look == Look::Large && s.f.note == NoteKind::Meeting);
         },
         [](Sim& s) { s.click(DeclineX + 58, CallY); }},
    };
    for (const Way& way : ways) {
        Sim s;
        s.play();
        s.wait(2);
        way.card(s);
        check(s.f.look == Look::Large && s.f.shared.opacity == 0, way.name, __LINE__);
        way.away(s);
        int early = 0;
        for (int i = 0; i < 60; ++i) {
            s.wait(1.0 / 60);
            early += s.f.shared.opacity > 0 && (s.f.h > 45 || s.f.largeNote.opacity > 0);
        }
        check(early == 0, way.name, __LINE__);
        check(s.f.look == Look::Slim && s.f.shared.opacity > .99f, way.name, __LINE__);
    }
}

void a_right_click_from_the_line_opens_the_menu_also_while_it_rings_and_the_card_waits() {
    Sim s = called();
    s.point(0, CallY);
    s.wheel();   // into the line
    s.gone();
    s.wait(1);
    CHECK(s.f.look == Look::Strip);
    s.point(0, 5);
    rightClick(s, 0, 5);
    s.wait(1);
    CHECK(s.f.front == Front::Menu && s.f.largeMenu.opacity > .99f && s.f.largeNote.opacity == 0);
    s.point(0, 100);   // on it, and it stays
    s.wait(1);
    CHECK(s.f.front == Front::Menu);
    SPARKS_AT(s, 10);   // it began at 0
    s.point(0, 600);   // gone: the menu closes, and the card has waited for that
    s.wait(1);
    CHECK(s.f.front == Front::Note && s.f.note == NoteKind::Call && s.f.look == Look::Strip);
    s.point(0, 5);
    s.wait(1);
    CHECK(callCard(s.f));
}

// ---------------------------------------------------------------- a call that runs (10b-running-call.md)

constexpr float MuteX = DeclineX, HangX = AcceptX;   // the two buttons of its card

// what is said of call 7 after it was accepted
void tellCall(Sim& s, CallStage stage, double since = 0, double until = 0, const wchar_t* name = L"Marin Vale") {
    Call c;
    c.id = 7, c.name = name, c.stage = stage, c.since = since, c.until = until;
    s.logic.call(c, s.t);
    s.f = s.logic.step(s.t);
}
// call 7 rang, was accepted on the island and has run for 2 s; `before` sets what else there is
Sim talking(const std::function<void(Sim&)>& before = {}) {
    Sim s;
    if (before) before(s);
    s.wait(2);
    rings(s, 7);
    s.wait(2);
    CHECK(did(hand(s, AcceptX, CallY), Action::Accept, 7));
    s.gone();
    tellCall(s, CallStage::Runs, s.t);
    s.wait(2);
    return s;
}
bool callPill(const Frame& f) { return f.look == Look::Slim && f.front == Front::Note && f.note == NoteKind::Call && f.slimNote.opacity > .99f; }
void working(Sim& s) { s.tell({session("a", Working, 0)}); }
void singing(Sim& s) { s.play(); }

void an_accepted_voice_call_is_the_pill_with_its_time_for_as_long_as_it_runs() {
    Sim s = talking();
    CHECK(callPill(s.f));
    NEAR(s.f.w, 193, .01);
    CHECK(s.f.split < .001f);
    const double since = s.t - 2;
    CHECK(s.f.callTime == 2);
    s.to(since + 42.2);
    CHECK(callPill(s.f) && s.f.callTime == 42);
    s.f = s.logic.step(s.t = since + 3727.5);   // from an hour on
    CHECK(callPill(s.f) && s.f.callTime == 3727);
    CHECK(callClock(0) == L"0:00" && callClock(42) == L"0:42" && callClock(605) == L"10:05" && callClock(3727) == L"1:02:07");
    s.logic.device(true, false, s.t);   // the microphone's dot as always
    s.wait(1);
    CHECK(s.f.dot > .99f && !s.f.dotGreen);
    NEAR(s.f.w, 205, .01);

    Sim connecting = talking();   // 10 s of it may pass before the button is there
    tellCall(connecting, CallStage::Connects);
    connecting.wait(8);
    CHECK(callPill(connecting.f) && connecting.f.callTime == 0);
}

void a_song_or_claude_is_the_circle_beside_a_running_call_and_a_click_swaps_them() {
    for (bool claude : {false, true}) {
        Sim s = talking(claude ? working : singing);
        CHECK(callPill(s.f) && s.f.split > .99f && s.f.circleSign == 0);
        CHECK(claude ? s.f.circleCover == 0 : s.f.circleCover > .99f);
        CHECK(s.click(circleX(s.f), 29).empty());
        s.wait(1);
        CHECK(s.f.front == (claude ? Front::Claude : Front::Music));
        CHECK(s.f.split > .99f && s.f.sign == Sign::Call && s.f.circleSign > .99f);
        CHECK(s.click(circleX(s.f), 29).empty());
        s.wait(1);
        CHECK(callPill(s.f) && s.f.circleSign == 0);
    }
    Sim asked = talking(singing);   // the call is the circle, and a question takes the song's pill as ever
    asked.click(circleX(asked.f), 29);
    asked.gone();
    asked.tell({session("a", Needs, asked.t)});
    asked.wait(2);
    CHECK(asked.f.front == Front::Claude && asked.f.sign == Sign::Call && asked.f.split > .99f);

    Sim timed = talking();   // nothing but a timer: it and the call change places
    timed.logic.timer(300, timed.t);
    timed.wait(1);
    CHECK(callPill(timed.f) && timed.f.sign == Sign::Timer && timed.f.split > .99f);
    timed.click(circleX(timed.f), 29);
    timed.wait(1);
    CHECK(timed.f.front == Front::Note && timed.f.note == NoteKind::Timer && timed.f.sign == Sign::Call);
    timed.click(circleX(timed.f), 29);
    timed.wait(1);
    CHECK(callPill(timed.f) && timed.f.sign == Sign::Timer);
}

void claudes_question_is_the_circle_and_nothing_takes_the_pill_from_a_running_call() {
    for (ClaudeState state : {Needs, Done}) {
        Sim s = talking([](Sim& s) { s.play(), working(s); });
        s.tell({session("a", state, s.t)});
        CHECK(s.f.spark < .1f);
        s.wait(2);
        CHECK(callPill(s.f) && s.f.split > .99f && s.f.circleCover == 0 && s.f.circleSign == 0);   // Claude's mark
        s.wait(9);
        CHECK(callPill(s.f));
    }
    Sim notes = talking(singing);
    notes.logic.notice(NoteKind::Power, 4, notes.t);
    notes.wait(2);
    CHECK(callPill(notes.f));
    notes.logic.meeting("m", notes.t + 500, 0, notes.t);
    notes.wait(2);
    CHECK(callPill(notes.f) && notes.f.sign == Sign::Meeting);
    Sim others = talking();
    others.logic.shot(1, true, others.t);
    others.wait(2);
    CHECK(callPill(others.f) && others.f.sign == Sign::Shot);
    chat(others, 1);
    others.wait(3);
    CHECK(callPill(others.f));
}

void resting_on_a_running_calls_pill_or_a_click_opens_its_card() {
    for (bool click : {false, true}) {
        Sim s = talking(singing);
        click ? void(s.click(0, 29)) : s.point(0, 29);
        s.wait(2);
        CHECK(callCard(s.f) && s.f.largeNote.opacity > .99f);
        NEAR(s.f.w, 408, .01);
        NEAR(s.f.h, 88, .01);
        s.point(0, 320);
        s.wait(1);
        CHECK(callPill(s.f));
    }
    Sim connecting = talking();   // there is nothing to press yet
    tellCall(connecting, CallStage::Connects);
    connecting.click(0, 29);
    connecting.wait(1);
    CHECK(callPill(connecting.f));
}

void the_running_calls_two_buttons_take_the_hand_alone_armed_as_accept_is() {
    Sim s = talking([](Sim& before) { timer(before, 300); });   // a timer behind the call is left to run
    s.point(0, 29);
    for (int i = 0; i < 60 && s.f.largeNote.opacity == 0; ++i) s.wait(1.0 / 60);
    s.wait(.3);
    CHECK(hand(s, MuteX, CallY).empty());   // not yet
    s.wait(.5);
    s.point(MuteX + 1, CallY);
    s.logic.pointer(MuteX, CallY, s.t, false);
    CHECK(pressRelease(s, MuteX, CallY, false, true).empty());
    CHECK(did(hand(s, MuteX + 1, CallY), Action::Mute, 7));
    s.wait(.5);
    CHECK(callCard(s.f) && !s.f.timerPaused);
    CHECK(pressRelease(s, MuteX + 1, CallY).empty());   // one move, one click
    CHECK(did(hand(s, HangX, CallY), Action::HangUp, 7));
    s.wait(1);
    CHECK(callPill(s.f) && !s.f.timerPaused);
}

void a_click_on_the_logo_or_the_name_asks_for_whatsapps_window_and_the_call_stays() {
    for (float x : {-204 + 44.f, -204 + 150.f}) {
        Sim s = talking();
        s.point(0, 29);
        s.wait(1);
        s.point(x, CallY);
        CHECK(s.f.lit == Control::None);   // the two buttons do not step back for it
        CHECK(did(s.click(x, CallY), Action::ShowCall, 7));
        s.wait(1);
        CHECK(callPill(s.f));
    }
    Sim rest = talking();   // beside them the card does nothing
    rest.point(0, 29);
    rest.wait(1);
    CHECK(rest.click(-204 + 278.f, CallY).empty() && rest.click(0, 94).empty());
}

void call_ended_stands_on_the_pill_for_2_seconds() {
    for (bool card : {false, true}) {
        Sim s = talking(singing);
        const double since = s.t - 2;
        s.to(since + 41);
        if (card) s.point(0, 29), s.wait(1);
        const double over = s.t;
        tellCall(s, CallStage::Ended, since, over);
        s.wait(.8);
        CHECK(callPill(s.f) && s.f.callTime == static_cast<int>(over - since + 1e-7));
        s.click(0, 29);
        s.to(over + 1.95);
        CHECK(callPill(s.f));
        s.to(over + 2.6);
        tellCall(s, CallStage::Ended, since, over);   // it is told of for a second more
        s.wait(.5);
        CHECK(s.f.front == Front::Music && s.f.sign != Sign::Call);
    }
    Sim aside = talking(singing);   // also where the call was the circle
    aside.click(circleX(aside.f), 29);
    aside.gone();
    tellCall(aside, CallStage::Ended, aside.t - 5, aside.t);
    aside.wait(1);
    CHECK(callPill(aside.f));

    Sim alone = talking();   // and then the island is what it was; a click on it sends no timer away
    alone.logic.timer(300, alone.t);
    tellCall(alone, CallStage::Ended, alone.t - 5, alone.t);
    alone.wait(.5);
    alone.click(0, 29);
    alone.gone();
    alone.wait(2.5);
    CHECK(alone.f.front == Front::Note && alone.f.note == NoteKind::Timer && alone.f.timerLeft > 290);
    Sim nothing = talking();
    tellCall(nothing, CallStage::Ended, nothing.t - 5, nothing.t);
    nothing.wait(3);
    CHECK(nothing.f.look == Look::Slim && nothing.f.front == Front::None && std::isinf(nothing.logic.nextWake(nothing.t)));
}

void in_full_screen_or_tucked_a_running_call_is_the_line_with_a_green_end() {
    const std::function<void(Sim&)> ways[] = {
        [](Sim& s) { s.logic.fullScreen(true, s.t); },
        [](Sim& s) { s.play(), s.wait(2), s.point(-70, 29), s.wheel(), s.gone(); },
    };
    for (const auto& way : ways) {
        Sim s = talking(way);
        s.wait(10);   // it does not come out by itself
        CHECK(s.f.look == Look::Strip && s.f.dot > .99f && s.f.dotGreen);
        s.logic.device(true, false, s.t);
        s.wait(.5);
        CHECK(s.f.dot > .99f && s.f.dotGreen);
        s.point(0, 5);
        s.wait(1);
        CHECK(callPill(s.f) && !s.f.dotGreen);
        rightClick(s, 0, 5);
        s.wait(1);
        CHECK(s.f.front == Front::Menu);
    }
    Sim away = talking(singing);   // scrolled away while it runs, as any pill
    away.point(0, 29);
    away.wheel();
    away.gone();
    away.wait(1);
    CHECK(away.f.look == Look::Strip && away.f.dot > .99f && away.f.dotGreen);
    away.logic.pauseIsland(true, away.t);
    away.wait(1);
    CHECK(away.f.look == Look::Strip && away.f.dot == 0);
}

void a_running_call_wakes_the_island_once_a_second_only_while_it_is_seen() {
    Sim s = talking();
    const double since = s.t - 2;
    s.to(since + 7.3);
    NEAR(s.logic.nextWake(s.t), since + 8, 1e-6);
    s.to(since + 8);
    CHECK(s.f.callTime == 8);
    s.point(0, 29);
    s.wait(2);
    NEAR(s.logic.nextWake(s.t), since + std::floor(s.t - since) + 1, 1e-6);   // the card's time too
    s.point(0, 29);
    s.wheel();
    s.gone();
    s.wait(3);
    CHECK(std::isinf(s.logic.nextWake(s.t)));
}

void a_click_meant_to_open_a_running_calls_card_is_not_one_on_its_name() {
    for (double apart : {.15, .25, .35, .5}) {   // a double click on the pill's lower half, where the name comes to lie
        Sim s = talking();
        s.click(0, 38);
        s.wait(apart - .05);
        CHECK(s.click(0, 38).empty() && callCard(s.f));
    }
    for (double rested : {.4, .8}) {   // or a mouse that comes to rest there, and a click as the card has just come
        Sim s = talking();
        s.point(0, 38);
        s.wait(rested - .05);
        CHECK(s.click(0, 38).empty() && callCard(s.f));
        s.wait(2);
        CHECK(did(s.click(0, 38), Action::ShowCall, 7));   // on a card that has been up for a while it is one
    }
}

// over or not known any more: the card closes under the pointer, and what is there for a click comes half a second later
void a_running_calls_card_that_goes_by_itself_leaves_nothing_to_hit_for_half_a_second() {
    for (auto before : {singing, working})
        for (bool ended : {false, true}) {
            Sim s = talking(before);
            s.point(0, 29);
            s.wait(1);
            ended ? tellCall(s, CallStage::Ended, s.t - 3, s.t) : stops(s);
            s.wait(.05);
            s.point(1, 29);   // a move onto what comes instead, while the card still closes
            s.wait(.25);
            CHECK(s.f.look == Look::Slim);
            CHECK(s.click(MuteX, CallY).empty() && s.click(HangX, CallY).empty() && s.click(0, 29).empty());
            CHECK(s.f.look == Look::Slim);
        }
}

// ---------------------------------------------------------------- who wrote, in the main pill

void wrote(Sim& s, unsigned arrived, const wchar_t* who = L"Marin Vale") {
    s.logic.chat(arrived, true, s.t, who);
    s.f = s.logic.step(s.t);
}
bool theirs(const Frame& f) { return f.look == Look::Slim && f.front == Front::Chat; }   // WhatsApp's pill has the island

void whatsapps_pill_borrows_the_main_pill_for_5_s_and_gives_it_back() {
    for (int what = 0; what < 3; ++what) {  // a playing song, a paused one, Claude at work
        Sim s = what == 2 ? busy(false) : playing();
        if (what == 1) s.pause(), s.wait(1);
        const Front before = what == 2 ? Front::Claude : Front::Music;
        const double from = s.t;
        wrote(s, 1);
        CHECK(s.f.spark < .1f);
        s.to(from + .89);
        CHECK(s.f.front == before && s.f.sign != Sign::Chat);  // the spark first
        s.to(from + .91);
        CHECK(theirs(s.f));
        s.to(from + 3);
        CHECK(s.f.slimChat.opacity > .99f && s.f.split < .01f);  // no circle beside it
        NEAR(s.f.w, kChatPill, .05);
        s.to(from + 5.89);
        CHECK(theirs(s.f));
        s.to(from + 5.91);
        CHECK(s.f.look == Look::Slim && s.f.front == before);
        s.wait(2);
        NEAR(s.f.split, 1, .001);  // and the circle is WhatsApp's
        CHECK(s.f.sign == Sign::Chat && s.f.slimChat.opacity == 0);
    }
}

void whatsapps_pill_is_as_wide_as_the_name_needs_and_12_more_with_the_dot() {
    Sim s = playing();
    Metrics m;
    m.chatSlim = 300;
    s.logic.metrics(m);
    wrote(s, 1);
    s.wait(3);
    NEAR(s.f.w, 300, .05);
    s.logic.device(true, false, s.t);
    s.wait(1);
    NEAR(s.f.w, 312, .05);
}

// at once only if no mouse is on the pill or its circle, no card or menu is open and no button is held; else it waits for
// that, and lapses when its 5 s are over
void whatsapps_pill_waits_for_the_mouse_a_card_the_menu_and_a_held_button_and_lapses() {
    const struct { const char* name; void (*take)(Sim&); void (*leave)(Sim&); } ways[] = {
        {"the mouse on the pill", [](Sim& s) { s.point(-22, 29), s.wait(1); }, [](Sim& s) { s.point(0, 300); }},
        {"the mouse on its circle", [](Sim& s) { s.point(circleX(s.f), 29.65f), s.wait(1); }, [](Sim& s) { s.point(0, 300); }},
        {"a card", [](Sim& s) { s.openOn(-100, 29); }, [](Sim& s) { s.point(0, 300); }},
        {"the menu", [](Sim& s) { s.logic.rightClick(-100, 29, false, s.t), s.wait(1); }, [](Sim& s) { s.point(0, 480); }},
        {"a button held", [](Sim& s) { s.point(-22, 29), s.press(-22, 29), s.point(0, 300); }, [](Sim& s) { s.release(0, 300); }}};
    for (const auto& way : ways)
        for (const bool late : {false, true}) {
            Sim s = busy();
            way.take(s);
            const double from = s.t;
            wrote(s, 1);
            s.wait(2);
            check(s.f.front != Front::Chat, way.name, __LINE__);
            if (late) s.to(from + 6);
            way.leave(s);
            if (late) {
                for (int i = 0; i < 20; ++i) s.wait(.1), check(s.f.front != Front::Chat, way.name, __LINE__);
            } else {
                s.wait(1.5);
                check(theirs(s.f), way.name, __LINE__);  // for what is left of its time
                s.to(from + 5.91);
                check(s.f.front != Front::Chat, way.name, __LINE__);
            }
        }
}

void the_mouse_keeps_whatsapps_pill_and_a_click_anywhere_on_it_opens_whatsapp() {
    Sim s = busy();
    wrote(s, 1);
    s.wait(2);
    s.point(0, 29);
    s.wait(8);
    CHECK(theirs(s.f));  // also past its time, and never large
    s.tell({session("a", Needs, s.t)});  // and a question does not take it from under the mouse
    s.wait(2);
    CHECK(theirs(s.f));
    s.point(0, 300);
    s.wait(.5);
    CHECK(s.f.front == Front::Claude);

    for (const float x : {-110.f, 0.f, 110.f}) {
        Sim c = busy();
        wrote(c, 1);
        c.wait(2);
        CHECK(opens(c.click(x, 29)));
        c.wait(2);
        CHECK(c.f.front == Front::Music && c.f.sign == Sign::None);
    }
}

void running(Sim& s, CallStage stage) {
    Call c;
    c.id = 7, c.name = L"Marin Vale", c.stage = stage, c.since = s.t, c.until = s.t;
    s.logic.call(c, s.t);
    s.f = s.logic.step(s.t);
}

// a question, a finish in its 8 s, a call, a short note that is out and a meeting in its 8 s have the pill: WhatsApp's
// takes it from none of them, and takes none back from one that comes while it is out
void whatsapps_pill_takes_nothing_from_a_question_a_finish_a_call_a_note_or_a_meeting() {
    const struct { const char* name; void (*come)(Sim&); Front front; bool circle; } ways[] = {
        {"a question", [](Sim& s) { s.tell({session("a", Needs, s.t)}); }, Front::Claude, true},
        {"a finish", [](Sim& s) { s.tell({session("a", Done, s.t)}); }, Front::Claude, true},
        {"a ringing call", [](Sim& s) { running(s, CallStage::Rings); }, Front::Note, false},
        {"a connecting call", [](Sim& s) { running(s, CallStage::Connects); }, Front::Note, true},
        {"a running call", [](Sim& s) { running(s, CallStage::Runs); }, Front::Note, true},
        {"a short note", [](Sim& s) { notice(s, NoteKind::Power, 30); }, Front::Note, false},
        {"a meeting", [](Sim& s) { meet(s, s.t + 500); }, Front::Note, true}};
    for (const auto& way : ways) {
        Sim before = busy();  // it is there first
        way.come(before);
        before.wait(1.5);
        check(before.f.front == way.front, way.name, __LINE__);
        wrote(before, 1);
        for (int i = 0; i < 55; ++i) before.wait(.1), check(before.f.front == way.front, way.name, __LINE__);
        if (way.circle) check(before.f.sign == Sign::Chat && before.f.circleSign > .99f, way.name, __LINE__);  // it says it

        Sim after = busy();  // it comes while WhatsApp's pill is out
        wrote(after, 1);
        after.wait(2);
        check(theirs(after.f), way.name, __LINE__);
        way.come(after);
        after.wait(1.5);
        check(after.f.front == way.front, way.name, __LINE__);
    }
    // nothing else on, where a meeting has the empty island
    Sim m;
    meet(m, m.t + 500);
    m.wait(1);
    wrote(m, 1);
    for (int i = 0; i < 55; ++i) m.wait(.1), CHECK(m.f.front == Front::Note);

    // "Call ended" has its 2 s, and then WhatsApp's pill what is left of its own
    Sim e = busy();
    running(e, CallStage::Runs);
    e.wait(1.5);
    running(e, CallStage::Ended);
    wrote(e, 1);
    e.wait(1.9);
    CHECK(e.f.front == Front::Note);
    e.wait(.2);
    CHECK(theirs(e.f));

    // a finish that keeps the pill over a paused song after its 8 s lends it
    Sim p = playing();
    p.pause();
    p.tell({session("a", Done, p.t)});
    p.wait(12);
    CHECK(p.f.front == Front::Claude);
    wrote(p, 1);
    p.wait(1);
    CHECK(theirs(p.f));
}

void the_same_person_does_not_keep_whatsapps_pill_and_another_has_5_s() {
    Sim s = playing();
    const double from = s.t;
    wrote(s, 1);
    s.to(from + 3);
    wrote(s, 2);  // the same: nothing changes
    s.to(from + 5.89);
    CHECK(theirs(s.f));
    s.to(from + 5.91);
    CHECK(s.f.front == Front::Music);

    Sim o = playing();
    const double at = o.t;
    wrote(o, 1);
    o.to(at + 3);
    wrote(o, 2, L"Ada Brook");  // somebody else: 5 s from now
    o.to(at + 7.99);
    CHECK(theirs(o.f));
    o.to(at + 8.01);
    CHECK(o.f.front == Front::Music);

    Sim a = playing();  // 5 s after the last spark, with the pill still out: the spark, and no more time
    const double t0 = a.t;
    wrote(a, 1);
    a.to(t0 + 5.5);
    wrote(a, 2);
    CHECK(a.f.spark < .1f);
    for (double t = t0 + 6; t < t0 + 9; t += .2) {
        a.to(t);
        CHECK(a.f.front == Front::Music);
    }
    a.to(t0 + 9);
    wrote(a, 3);  // within 5 s of that spark: none, and no pill
    a.wait(1);
    CHECK(a.f.spark >= .9f && a.f.front == Front::Music);
    a.to(t0 + 11);
    wrote(a, 4);
    a.wait(1);
    CHECK(theirs(a.f));
}

void full_screen_takes_whatsapps_pill_away_and_brings_none_back() {
    Sim s = busy();
    wrote(s, 1);
    s.wait(2);
    CHECK(theirs(s.f));
    s.logic.fullScreen(true, s.t);
    s.wait(.5);
    CHECK(s.f.look == Look::Strip);
    s.logic.fullScreen(false, s.t);
    for (int i = 0; i < 10; ++i) {
        s.wait(.5);
        CHECK(s.f.front == Front::Music);
    }
}

}  // namespace

// ---------------------------------------------------------------- dictation (14-dictation.md, 5)

// The news as the engine tells it
void dictate(Sim& s, Dictating state, unsigned troubles = 0, Trouble trouble = Trouble::None, bool choosing = false) {
    Dictation::News n;
    n.state = state, n.troubles = troubles, n.trouble = trouble, n.choosing = choosing;
    s.logic.dictation(n, s.t);
    s.f = s.logic.step(s.t);
}
// as the app has it: a loudness with every frame
void speak(Sim& s, float level, double seconds) {
    for (const double end = s.t + seconds; s.t < end - 1e-6;) s.logic.voice(level), s.wait(1.0 / 60);
}
bool wave(const Frame& f) { return f.look == Look::Slim && f.front == Front::Voice && std::abs(f.w - 193) < .01f && f.split == 0 && f.slimVoice.opacity > .99f; }
bool onCircle(const Frame& f) { return f.look == Look::Slim && f.sign == Sign::Voice && f.split > .99f && f.circleSign > .99f; }

void with_nothing_on_or_only_the_line_the_wave_has_the_pill() {
    struct Place { const char* name; std::function<void(Sim&)> before; Look rest = Look::Strip; };
    const Place places[] = {
        {"nothing on", [](Sim&) {}, Look::Slim},
        {"a song paused for long", [](Sim& s) { s.play(), s.wait(1), s.pause(), s.wait(40); }, Look::Slim},
        {"a song in full screen", [](Sim& s) { s.play(), s.logic.fullScreen(true, s.t); }},
        {"Claude in full screen", [](Sim& s) { s.tell({session("a", Working, 0)}), s.logic.fullScreen(true, s.t); }},
        {"a song tucked away", [](Sim& s) { s.play(), s.wait(2), s.point(-70, 29), s.wheel(), s.gone(); }},
    };
    for (const Place& place : places) {
        Sim s;
        s.to(1);
        place.before(s);
        s.wait(2);
        check(s.f.look == place.rest, place.name, __LINE__);
        dictate(s, Dictating::Listening);
        s.wait(1);
        check(wave(s.f) && std::abs(s.f.h - 36.7f) < .01f, place.name, __LINE__);
        check(s.f.sign == Sign::None && s.f.shared.opacity == 0, place.name, __LINE__);
        dictate(s, Dictating::No);
        s.wait(1);
        check(s.f.look == place.rest && s.f.slimVoice.opacity == 0, place.name, __LINE__);
    }
    Sim p;  // paused from the menu there is none
    p.logic.pauseIsland(true, p.t);
    dictate(p, Dictating::Listening);
    p.wait(1);
    CHECK(p.f.look == Look::Strip && p.f.front != Front::Voice && p.f.sign != Sign::Voice);
}

void the_mouse_on_the_wave_opens_nothing_and_a_click_ends_it() {
    Sim s;
    dictate(s, Dictating::Listening);
    s.wait(1);
    s.point(0, 29);
    s.wait(1);
    CHECK(wave(s.f));
    CHECK(one(s.click(0, 29), Action::Finish));
    rightClick(s, 0, 29);  // and only a ringing call takes the pill: no menu
    s.wait(1);
    CHECK(wave(s.f));
}

void beside_what_is_in_the_pill_the_circle_is_the_wave() {
    struct Case { const char* name; std::function<void(Sim&)> before; };
    const Case cases[] = {
        {"a song", [](Sim& s) { s.play(); }},
        {"a paused song", [](Sim& s) { s.play(), s.wait(1), s.pause(); }},
        {"Claude at work", [](Sim& s) { s.tell({session("a", Working, 0)}); }},
        {"a song and Claude", [](Sim& s) { s.play(), s.tell({session("a", Working, 0)}); }},
        {"a timer", [](Sim& s) { s.logic.timer(600, s.t); }},
        {"a timer and a song", [](Sim& s) { s.play(), s.logic.timer(600, s.t); }},
        {"WhatsApp's pill", [](Sim& s) { s.logic.chat(1, true, s.t); }},
        {"the charger's note", [](Sim& s) { s.logic.notice(NoteKind::Power, 8, s.t); }},
    };
    for (const Case& c : cases) {
        Sim s;
        s.to(1);
        c.before(s);
        s.wait(2);
        const Frame before = s.f;
        check(before.look == Look::Slim && before.sign != Sign::Voice, c.name, __LINE__);
        Sim plain = s;  // the same with no dictation: what the circle goes back to
        dictate(s, Dictating::Listening);
        s.wait(2);
        check(onCircle(s.f) && s.f.front == before.front && s.f.note == before.note && s.f.slimVoice.opacity == 0, c.name, __LINE__);
        check(one(s.click(circleX(s.f), 29), Action::Finish), c.name, __LINE__);  // and no swap, no WhatsApp
        s.gone();
        s.wait(.5);
        check(onCircle(s.f) && s.f.front == before.front, c.name, __LINE__);
        dictate(s, Dictating::No);
        s.wait(2);
        plain.to(s.t);
        check(s.f.front == plain.f.front && std::abs(s.f.split - plain.f.split) < .01f && s.f.sign == plain.f.sign &&
              std::abs(s.f.circleCover - plain.f.circleCover) < .01f, c.name, __LINE__);
    }
}

void the_wave_in_the_pill_keeps_it_and_what_starts_meanwhile_waits() {
    Sim s;
    dictate(s, Dictating::Listening);
    s.wait(1);
    s.play();
    s.wait(1);
    CHECK(wave(s.f));
    s.tell({session("a", Needs, s.t)});
    CHECK(s.f.spark < .9f);  // it sparks
    s.wait(12);
    CHECK(wave(s.f));
    dictate(s, Dictating::No);
    s.wait(1);
    CHECK(s.f.front == Front::Claude);  // its 8 s begin now
    s.wait(6);
    CHECK(s.f.front == Front::Claude);
    s.wait(2);
    CHECK(s.f.front == Front::Music);
    Sim r;  // a ringing call takes it, and gives it back
    dictate(r, Dictating::Listening);
    r.wait(1);
    r.play();
    rings(r, 3);
    r.wait(2);
    CHECK(callCard(r.f));
    stops(r);
    r.wait(2);
    CHECK(wave(r.f));
}

void as_dictation_begins_a_card_and_the_menu_close_to_the_pill_and_a_calls_card_stays() {
    struct Case { const char* name; std::function<void(Sim&)> open; Front then; };
    const Case cases[] = {
        {"the player", [](Sim& s) { s.play(), s.openOn(); }, Front::Music},
        {"Claude's card", [](Sim& s) { s.tell({session("a", Working, 0)}), s.click(0, 29), s.wait(1); }, Front::Claude},
        {"the menu", [](Sim& s) { openMenu(s); }, Front::Music},
        {"the menu from the line", [](Sim& s) { rightClick(s, 0, 2), s.wait(1); }, Front::Voice},
    };
    for (const Case& c : cases) {
        Sim s;
        c.open(s);
        check(s.f.look == Look::Large, c.name, __LINE__);
        dictate(s, Dictating::Listening);
        s.wait(2);
        check(s.f.look == Look::Slim && s.f.front == c.then && (c.then == Front::Voice ? wave(s.f) : onCircle(s.f)), c.name, __LINE__);
    }
    Sim m;  // a menu the mouse has left, still closing: moving back onto it does not bring it back
    openMenu(m);
    m.point(0, 320);
    m.wait(.35);
    dictate(m, Dictating::Listening);
    m.point(0, 100);
    m.wait(1);
    CHECK(m.f.front != Front::Menu);
    Sim r = called();
    dictate(r, Dictating::Listening);
    r.wait(1);
    CHECK(callCard(r.f));
    Sim w;  // let go before the app had looked: the first news is that it is written
    w.play(), w.openOn();
    dictate(w, Dictating::Writing);
    w.wait(2);
    CHECK(w.f.look == Look::Slim && onCircle(w.f));
}

void the_wave_that_goes_leaves_the_pill_under_the_mouse_and_the_circle_waits_for_it() {
    Sim s;
    dictate(s, Dictating::Listening);
    s.wait(1);
    s.click(0, 29);
    dictate(s, Dictating::Writing);
    s.wait(1);
    CHECK(wave(s.f));
    dictate(s, Dictating::No);
    CHECK(s.click(0, 29).empty());  // nothing came up under the mouse to be clicked
    s.gone();
    s.wait(2);
    CHECK(s.f.look == Look::Slim && s.f.front == Front::None);
    Sim c;  // on the circle: it stays until the mouse has left, as every circle does
    c.play();
    c.wait(2);
    dictate(c, Dictating::Listening);
    c.wait(2);
    c.point(circleX(c.f), 29);
    c.wait(.3);
    dictate(c, Dictating::No);
    c.wait(2);
    CHECK(c.f.split > .99f);
    c.gone();
    c.wait(1);
    CHECK(c.f.split == 0);
}

void the_bars_are_the_voice_from_the_middle_outwards() {
    Sim s;
    dictate(s, Dictating::Listening);
    speak(s, 0, 1);
    for (const float v : s.f.voice) CHECK(v == 0);  // silent: dots
    speak(s, 1, 1.0 / 60);
    CHECK(s.f.voice[0] < .2f);  // each follows softly
    speak(s, 1, .1);
    CHECK(s.f.voice[0] > .3f && s.f.voice[6] == 0);  // the middle is now
    speak(s, 0, .22);
    CHECK(s.f.voice[8] > .25f && s.f.voice[0] < .1f);  // further out is a moment ago
    speak(s, 0, 1.5);
    for (const float v : s.f.voice) CHECK(v == 0);
    speak(s, .2f, 1);  // a quiet voice moves them too
    for (const float v : s.f.voice) NEAR(v, .2, .02);
    speak(s, NAN, .5);
    for (const float v : s.f.voice) CHECK(std::isfinite(v));
}

void writing_the_bars_sink_and_a_ripple_runs_outwards_once_a_second() {
    Sim s;
    dictate(s, Dictating::Listening);
    speak(s, 1, .7);
    const Frame before = s.f;
    dictate(s, Dictating::Writing);
    s.wait(1.0 / 60);
    for (int i = 0; i < kVoice; ++i) NEAR(s.f.voice[i], before.voice[i], .11);  // no jump
    s.wait(2 - 1.0 / 60);
    const int at[] = {2, 6, 10};
    double when[3] = {}, most[3] = {}, least[3] = {1, 1, 1}, first[60] = {};
    for (int step = 0; step < 60; ++step) {
        s.wait(1.0 / 60);
        first[step] = s.f.voice[6];
        for (int k = 0; k < 3; ++k) {
            if (s.f.voice[at[k]] > most[k]) most[k] = s.f.voice[at[k]], when[k] = step / 60.0;
            least[k] = std::min<double>(least[k], s.f.voice[at[k]]);
        }
    }
    CHECK(when[0] < when[1] && when[1] < when[2]);
    for (int k = 0; k < 3; ++k) CHECK(most[k] > .15 && most[k] < .6 && least[k] < .02);
    for (int step = 0; step < 60; ++step) s.wait(1.0 / 60), NEAR(s.f.voice[6], first[step], .02);  // the next one as this
    dictate(s, Dictating::No);
    s.wait(2);
    for (const float v : s.f.voice) CHECK(v == 0);
}

void with_animations_off_the_bars_follow_the_voice_and_the_ripple_stands_still() {
    Sim s;
    s.logic.reducedMotion(true);
    dictate(s, Dictating::Listening);
    speak(s, 1, .2);
    CHECK(s.f.voice[0] > .5f);
    dictate(s, Dictating::Writing);
    s.wait(2);
    const Frame a = s.f;
    s.wait(.4);
    float most = 0;
    for (int i = 0; i < kVoice; ++i) NEAR(s.f.voice[i], a.voice[i], .001), most = std::max(most, s.f.voice[i]);
    CHECK(most > .15f);
}

void at_rest_after_a_dictation_nothing_wakes_the_island() {
    Sim s;
    CHECK(s.logic.nextWake(s.to(2).now) == INFINITY);
    dictate(s, Dictating::Listening);
    s.wait(2);
    CHECK(s.logic.nextWake(s.t) <= s.t + 1.0 / 30 + 1e-9);  // silent, but the next loudness comes
    speak(s, 1, .5);
    dictate(s, Dictating::No);
    s.wait(3);
    CHECK(s.logic.nextWake(s.t) == INFINITY);
}

void a_trouble_is_a_short_note_for_5_seconds() {
    Sim s;
    dictate(s, Dictating::Listening);
    s.wait(1);
    dictate(s, Dictating::No, 1, Trouble::NoKey);
    s.wait(1);
    CHECK(s.f.front == Front::Note && s.f.note == NoteKind::Trouble && s.f.trouble == Trouble::NoKey);
    CHECK(s.f.look == Look::Slim && std::abs(s.f.w - 193) < .01f && s.f.split == 0 && s.f.slimNote.opacity > .99f);
    s.wait(3.8);
    CHECK(s.f.note == NoteKind::Trouble);
    s.wait(1);
    CHECK(s.f.look == Look::Strip);
    dictate(s, Dictating::No, 1, Trouble::NoKey);  // the same one told again is no news
    s.wait(.5);
    CHECK(s.f.look == Look::Strip);
    dictate(s, Dictating::No, 2, Trouble::Offline);
    s.wait(1);
    CHECK(s.f.note == NoteKind::Trouble && s.f.trouble == Trouble::Offline);
    CHECK(s.click(0, 29).empty());  // a click sends it away
    s.gone();
    s.wait(1);
    CHECK(s.f.look == Look::Strip);
    Sim p;  // beside a song it takes the pill and gives it back, with the wave on the circle for the next one
    p.play();
    p.wait(2);
    dictate(p, Dictating::Listening, 1, Trouble::Limit);
    p.wait(1);
    CHECK(p.f.note == NoteKind::Trouble && onCircle(p.f));
    p.wait(5);
    CHECK(p.f.front == Front::Music && onCircle(p.f));
    Sim w;  // while the wave has the pill it waits, as short notes do
    dictate(w, Dictating::Listening);
    w.wait(1);
    dictate(w, Dictating::Listening, 1, Trouble::KeyRefused);
    w.wait(1);
    CHECK(wave(w.f));
    dictate(w, Dictating::No, 1, Trouble::KeyRefused);
    w.wait(1);
    CHECK(w.f.note == NoteKind::Trouble && w.f.trouble == Trouble::KeyRefused);
}

void the_menus_dictation_key_row_asks_for_a_key_until_one_is_chosen_or_the_menu_closes() {
    Sim s;
    openMenu(s);
    s.wait(1);
    NEAR(s.f.h, 432, .01);
    s.point(0, RowKey);
    s.wait(.3);
    CHECK(s.f.lit == Control::Key);
    CHECK(one(s.click(0, RowKey), Action::ChooseKey));
    s.wait(1);
    CHECK(s.f.front == Front::Menu);  // the menu does not close by it
    dictate(s, Dictating::No, 0, Trouble::None, true);
    CHECK(one(s.click(0, RowKey), Action::StopChoosing));  // another click
    CHECK(one(s.click(0, RowKey), Action::ChooseKey));
    const auto both = s.click(17, RowSize);  // another click elsewhere does its own thing too
    CHECK(both.size() == 2 && both[0].kind == Action::StopChoosing && both[1].kind == Action::Menu && both[1].item == Control::Size90);
    s.click(0, RowKey);
    dictate(s, Dictating::No, 0, Trouble::None, true);
    dictate(s, Dictating::No, 0, Trouble::None, false);  // chosen, or Esc
    CHECK(one(s.click(17, RowSize), Action::Menu));
    s.click(0, RowKey);
    s.point(0, 480);  // the mouse leaves: the menu closes
    s.wait(.5);
    CHECK(one(s.logic.actions(), Action::StopChoosing));
    Sim r;
    openMenu(r);
    r.click(0, RowKey);
    rightClick(r, 0, RowKey);  // a second right click
    CHECK(one(r.logic.actions(), Action::StopChoosing));
    Sim q;
    openMenu(q);
    q.click(0, RowKey);
    const auto quit = q.click(0, RowQuit);  // one row lower than it was
    CHECK(quit.size() == 2 && quit[0].kind == Action::StopChoosing && quit[1].item == Control::Quit);
}

// ---------------------------------------------------------------- OK and the pin

// the pill's OK is at x 70, with a song beside it or none
void ok_on_the_pill_clears_and_asks_for_no_window() {
    Sim s = busy(false);
    s.tell({session("a", Done, 3), session("b", Done, 2)});
    s.wait(3);
    CHECK(s.click(70, 29).empty() && order(s.logic) == "b");
    s.wait(.2);
    CHECK(s.click(70, 29).empty() && order(s.logic) == "b");  // the second half of a double click
    s.wait(.5);
    const bool asked = !s.click(0, 29).empty();  // beside it
    s.wait(1);
    CHECK(!asked && order(s.logic) == "b" && s.f.look == Look::Large);
}

void ok_and_open_on_the_card() {
    Sim s = busy(false);
    s.tell({session("a", Done, 3), session("b", Done, 2), session("c", Done, 1)});
    s.wait(3);
    s.openOn(0, 29);
    CHECK(s.click(62.5f, 182.3f).empty() && order(s.logic) == "ab");  // the last row's OK
    s.wait(.5);
    CHECK(s.click(-92, 116).empty() && order(s.logic) == "b" && s.f.look == Look::Large);  // the top one's
    s.wait(.5);
    CHECK(one(s.click(92, 116), Action::OpenSession, "b"));
}

void a_pinned_one_keeps_the_pill() {
    Sim s = busy(false);
    s.tell({session("a", Working, 1), session("b", Working, 2)});  // b on top, a on the row
    s.wait(3);
    s.openOn(0, 29);
    s.click(171.5f, 182.3f);  // the row's pin
    s.point(0, 300);
    s.wait(1);
    s.play();
    s.wait(10);
    CHECK(s.f.front == Front::Claude && order(s.logic) == "ab");
    s.tell({session("a", Working, 1), session("b", Needs, s.t)});
    s.wait(2);
    const bool held = s.f.front == Front::Claude && order(s.logic) == "ab";
    s.tell({session("a", Working, 1), session("b", Done, s.t)});
    s.wait(2);
    CHECK(held && s.f.front == Front::Claude && order(s.logic) == "ab");  // neither a question nor a finish takes it
    s.tell({session("a", Working, 1), session("b", Needs, s.t)});
    s.wait(2);
    s.openOn(0, 29);
    CHECK(order(s.logic) == "ba");  // only the top has Deny and Allow
    s.click(171.5f, 182.3f);  // a's pin again: none is pinned
    s.point(0, 300);
    s.wait(1);
    s.tell({session("a", Working, 1), session("b", Working, 2)});
    s.wait(10);
    CHECK(s.f.front == Front::Music && order(s.logic) == "ba");
}

// a works since "10:00", b finishes at "10:05", the owner writes in a at "10:10"
void the_newest_is_on_top_and_a_finish_below_keeps_its_dot() {
    Sim s = busy(false);
    s.to(300);
    s.tell({session("a", Working, 0), session("b", Done, 300)});
    s.wait(3);
    CHECK(order(s.logic) == "ba");
    s.to(600);
    s.tell({session("a", Working, 600), session("b", Done, 300)});
    s.wait(3);
    CHECK(order(s.logic) == "ab");
    CHECK(urgent(s.logic.shown(), 1) == Done);  // what the dot on the logo says
}

void a_done_from_before_the_island_started_is_not_there() {
    Sim s;  // its island starts at 0
    s.play();
    const auto before = session("a", Done, -36000);
    s.tell({before, session("w", Working, -36000)});
    CHECK(s.f.spark >= .9f);
    s.wait(3);
    CHECK(order(s.logic) == "w" && s.f.front == Front::Music);
    s.tell({session("a", Working, s.t), session("w", Working, -36000)});
    s.tell({session("a", Done, s.t), session("w", Working, -36000)});
    s.wait(1);
    CHECK(order(s.logic) == "aw" && s.f.front == Front::Claude);
}

// ---------------------------------------------------------------- the assistant (16-assistant.md, 8)

// the news as the engine tells it; a target of no width: no ring
void help(Sim& s, Helping state, Logic::Box at = {}) {
    Assistant::News n;
    n.state = state, n.say = L"It's the plus button.", n.name = L"Attach";
    s.logic.assistant(n, at, s.t);
    s.f = s.logic.step(s.t);
}
// what is said with its key
void hear(Sim& s, Dictating state) {
    Dictation::News n;
    n.state = state, n.forAssistant = true;
    s.logic.dictation(n, s.t);
    s.f = s.logic.step(s.t);
}
// a click where the pointer already lies
std::vector<Action> clickHere(Sim& s, float x, float y) {
    s.logic.actions();
    s.press(x, y);
    s.release(x, y);
    return s.logic.actions();
}
// far from the island; under its card but not its pill, the second only by the 8 round it; under both
const Logic::Box Far{300, 400, 340, 440}, UnderCard{150, 60, 190, 90}, JustUnder{150, 157, 190, 177}, UnderPill{-20, 20, 20, 40};

void the_assistants_ok_takes_the_owners_hand_once() {
    // the OK of the card, of one line, and of the narrow pill
    struct Place { const char* name; Logic::Box at; float x, y; };
    for (const Place& p : {Place{"the card", Far, 92, 11.3f + helpButtons(1) + 22}, Place{"the pill", UnderCard, 65, 29.65f}}) {
        Sim s;
        help(s, Helping::Asking, p.at);
        s.wait(2);
        s.logic.pointer(p.x, p.y, s.t, false);   // a program's pointer, and its click
        s.wait(1);
        check(clickHere(s, p.x, p.y).empty(), p.name, __LINE__);
        s.point(p.x + 1, p.y);
        const bool first = one(clickHere(s, p.x + 1, p.y), Action::HelpOk);
        check(first && clickHere(s, p.x + 1, p.y).empty(), p.name, __LINE__);
    }
}

void the_assistant_never_covers_what_is_ringed() {
    struct Case { const char* name; Helping state; Logic::Box at; Look look; bool through; };
    for (const Case& c : {Case{"far", Helping::Asking, Far, Look::Large, false}, Case{"under the card", Helping::Showing, UnderCard, Look::Slim, false},
                          Case{"just under the card", Helping::Asking, JustUnder, Look::Slim, false},
                          Case{"under the pill", Helping::Asking, UnderPill, Look::Slim, true},
                          Case{"being clicked under the pill", Helping::Doing, UnderPill, Look::Slim, true}}) {
        Sim s;
        help(s, c.state, c.at);
        s.wait(1);
        s.point(0, 29), s.wait(1), s.point(0, 300), s.wait(1);   // unlike Ctrl's, a pointer come and gone changes nothing
        check(s.f.front == Front::Help && s.f.look == c.look && s.logic.seeThrough() == c.through, c.name, __LINE__);
        help(s, Helping::No);
        s.wait(1);
        check(!s.logic.seeThrough(), c.name, __LINE__);
    }
}

void after_the_assistant_the_island_is_as_it_was() {
    struct Case { const char* name; std::function<void(Sim&)> before; };
    const Case cases[] = {
        {"nothing on", [](Sim&) {}},
        {"a song and a question of Claude's", [](Sim& s) { s.play(), s.tell({session("a", Needs, s.t)}); }},
        {"a song in full screen", [](Sim& s) { s.play(), s.logic.fullScreen(true, s.t); }},
        {"a song tucked away, with a timer", [](Sim& s) { s.play(), s.logic.timer(600, s.t), s.wait(2), s.point(-70, 29), s.wheel(), s.gone(); }},
    };
    for (const Case& c : cases) {
        Sim s;
        s.to(1);
        c.before(s);
        s.wait(2);
        Sim plain = s;   // the same with no assistant
        int throughout = 0;
        const auto step = [&] { s.wait(1), throughout += s.f.front == Front::Help && s.f.split == 0 && s.f.look != Look::Strip; };
        hear(s, Dictating::Listening), step();
        hear(s, Dictating::Writing), help(s, Helping::Looking), hear(s, Dictating::No), step();
        help(s, Helping::Showing, Far), step();
        help(s, Helping::Doing, Far), step();
        help(s, Helping::Showing), s.logic.actions(), step();   // an answer: read for 6 s and .05 for each of its 21 letters
        s.wait(5.8);
        const bool early = !s.logic.actions().empty();
        s.wait(.4);
        const bool over = one(s.logic.actions(), Action::HelpStop);
        help(s, Helping::No);
        s.wait(10);
        plain.to(s.t);
        check(throughout == 5 && !early && over, c.name, __LINE__);
        check(s.f.look == plain.f.look && s.f.front == plain.f.front && std::abs(s.f.w - plain.f.w) < .01f &&
              std::abs(s.f.split - plain.f.split) < .01f && s.f.sign == plain.f.sign && s.f.slimHelp.opacity == 0, c.name, __LINE__);
    }
}

void a_ringing_call_goes_before_the_assistant() {
    Sim s;
    help(s, Helping::Asking, Far);
    s.wait(1);
    rings(s, 3);
    s.wait(2);
    CHECK(callCard(s.f));
    stops(s);
    s.wait(2);
    CHECK(s.f.front == Front::Help && s.f.look == Look::Large);
}

// while it looks and works the pill takes a click, for its Stop, unless what is ringed lies under it
void clicks_pass_only_where_what_is_ringed_lies_under_the_pill() {
    Sim s;
    help(s, Helping::Looking);
    const bool looking = !s.logic.seeThrough();
    help(s, Helping::Doing, Far);
    const bool beside = !s.logic.seeThrough();
    help(s, Helping::Doing, UnderPill);
    const bool under = s.logic.seeThrough();
    rings(s, 3);
    const bool ringing = s.logic.seeThrough();   // a call's buttons are always there to click
    CHECK(looking && beside && under && !ringing);
}

// The round Stop, 28, at the right end of the pill that looks or works (17-hands.md, 6): the first press of the hand is a
// stop, with no move before it and while the pill still grows to a new sentence.
void the_assistants_stop_takes_the_first_press() {
    for (const Helping state : {Helping::Looking, Helping::Doing}) {
        Sim s;
        help(s, state);
        s.wait(1);
        s.logic.actions();
        s.logic.press(78, 29.65f, s.t, false), s.logic.release(78, 29.65f, s.t, false);   // a program's click
        const bool program = s.logic.actions().empty();
        s.press(78, 29.65f);
        const bool atOnce = one(s.logic.actions(), Action::HelpStop);
        s.release(78, 29.65f);
        check(program && atOnce && s.logic.actions().empty(), state == Helping::Looking ? "looking" : "working", __LINE__);
        check(s.click(0, 29.65f).empty(), "beside it", __LINE__);
    }
    Sim s;
    help(s, Helping::Doing);
    s.wait(1);
    Metrics m;
    m.helpSlim = 340;
    s.logic.metrics(m);
    Assistant::News n;
    n.state = Helping::Doing, n.say = L"A longer sentence";
    s.logic.assistant(n, {}, s.t);
    s.wait(.1);
    const float stop = s.f.left + s.f.w - 18.35f;   // where it is drawn now, not where it will come to rest
    CHECK(s.f.w > 200 && s.f.w < 330);
    s.logic.actions();
    s.press(stop, 29.65f);
    CHECK(one(s.logic.actions(), Action::HelpStop));
}

// Stop stands where the small OK was: the second half of a double click on that must not end what was just allowed. At
// x 78 the pointer is on both.
void a_double_click_on_the_pills_ok_does_not_stop() {
    Sim s;
    help(s, Helping::Asking, UnderCard);
    s.wait(2);
    s.point(78, 29.65f);
    const bool allowed = one(clickHere(s, 78, 29.65f), Action::HelpOk);
    help(s, Helping::Doing, UnderCard);
    s.wait(.2);
    const bool second = clickHere(s, 78, 29.65f).empty();
    s.wait(.4);
    CHECK(allowed && second && one(clickHere(s, 78, 29.65f), Action::HelpStop));
}

// another question is another OK: one armed for "Send" does not answer "Delete", on the card and on the pill
void a_new_question_arms_the_ok_anew() {
    struct Place { const char* name; Logic::Box at; float x, y; };
    for (const Place& p : {Place{"the card", Far, 92, 11.3f + helpButtons(1) + 22}, Place{"the pill", UnderCard, 65, 29.65f}}) {
        Sim s;
        Assistant::News n;
        n.state = Helping::Asking, n.say = L"It goes next.", n.ask = L"Click \u201cSend\u201d?";
        s.logic.assistant(n, p.at, s.t);
        s.wait(2);
        s.point(p.x, p.y);
        n.ask = L"Press Delete?";
        s.logic.assistant(n, p.at, s.t);
        s.wait(2);
        check(clickHere(s, p.x, p.y).empty(), p.name, __LINE__);
        s.point(p.x + 1, p.y);
        check(one(clickHere(s, p.x + 1, p.y), Action::HelpOk), p.name, __LINE__);
    }
}

void the_menus_assistant_key_row_chooses_its_own_key() {
    Sim s;
    openMenu(s);
    CHECK(one(s.click(0, RowAskKey), Action::ChooseAskKey));
    const auto other = s.click(0, RowKey);   // the dictation's: the assistant's is chosen no longer
    CHECK(other.size() == 2 && other[0].kind == Action::StopChoosingAsk && other[1].kind == Action::ChooseKey);
}

// ---------------------------------------------------------------- the empty island: its pill and its card "Today"

// The pill the mouse brings out of the line with nothing on, clicked: the card, at rest.
Sim today(const std::function<void(Sim&)>& before = [](Sim&) {}) {
    Sim s;
    before(s);
    s.point(0, 5);
    s.wait(1);
    s.click(0, 29);
    s.wait(2);
    return s;
}
// its round buttons on the screen: at 64, 157.33, 250.67 and 344 from the card's left edge, which is 204 left of the middle,
// and Timer's four minutes in the same places; 123 from its top without a meeting's row and 36 lower with one
const float TodayX[4] = {-140, -46.67f, 46.67f, 140};
const float PickX[4] = {-140, -46.67f, 46.67f, 140};
constexpr float TodayY = 11.3f + 123, TodayRowY = TodayY + 36;
bool isToday(const Frame& f) { return f.look == Look::Large && f.front == Front::None; }

void a_click_on_the_empty_pill_opens_today() {
    Sim s;
    s.point(0, 5);
    s.wait(1);
    CHECK(s.click(0, 29).empty());
    s.wait(2);
    CHECK(isToday(s.f));
    NEAR(s.f.w, 408, .01);
    NEAR(s.f.h, 190, .01);
    NEAR(s.f.rTop, 44, .01);
    CHECK(s.f.today.opacity > .99f && s.f.slimNone.opacity == 0 && !s.f.later && !s.f.picking);
    CHECK(s.click(0, 60).empty());  // nothing to click there
    s.wait(1);
    CHECK(isToday(s.f));
    s.point(0, 300);  // and it closes as any card does
    s.wait(2);
    CHECK(s.f.look == Look::Slim && s.f.front == Front::None && s.f.today.opacity == 0);
}

void each_button_of_today_asks_for_its_thing_and_closes_it() {
    const std::pair<int, Action::Kind> buttons[] = {{0, Action::OpenSpotify}, {3, Action::OpenClaude}};
    for (const auto& [i, kind] : buttons) {
        Sim s = today();
        s.point(TodayX[i], TodayY);
        s.wait(.3);
        CHECK(s.f.lit != Control::None);
        CHECK(one(s.click(TodayX[i], TodayY), kind));
        s.wait(2);
        CHECK(s.f.look == Look::Slim && s.f.front == Front::None && s.f.today.opacity == 0);  // closed, and the pointer is below the pill
    }
}

void todays_timer_has_the_four_minutes_as_a_second_step() {
    const double minutes[] = {5, 10, 25, 60};
    for (int i = 0; i < 4; ++i) {
        Sim s = today();
        CHECK(s.click(TodayX[2], TodayY).empty());
        s.wait(1);
        CHECK(isToday(s.f) && s.f.picking);
        NEAR(s.f.h, 190, .01);
        CHECK(s.click(PickX[i], TodayY).empty());  // no app, the logic's own timer
        s.wait(2);
        CHECK(s.f.look == Look::Slim && s.f.front == Front::Note && s.f.note == NoteKind::Timer);
        NEAR(s.f.timerLeft, 60 * minutes[i] - 2, 1.5);
    }
    Sim s = today();  // leaving the card forgets the choice
    s.click(TodayX[2], TodayY);
    s.click(PickX[1], TodayY);  // a double click's second half starts no timer
    s.wait(1);
    CHECK(isToday(s.f) && s.f.picking);
    s.point(0, 300);
    s.wait(2);
    s.point(0, 5);
    s.wait(1);
    s.click(0, 29);
    s.wait(2);
    CHECK(isToday(s.f) && !s.f.picking);
}

void what_comes_while_today_is_open_waits_until_it_has_closed() {
    Sim s = today();
    s.play();
    s.wait(3);
    CHECK(isToday(s.f));
    s.point(0, 300);
    s.wait(2);
    CHECK(s.f.look == Look::Slim && s.f.front == Front::Music);

    Sim q = today();
    q.tell({session("a", Needs, q.t)});
    q.wait(3);
    CHECK(isToday(q.f));
    q.point(0, 300);
    q.wait(1);
    CHECK(q.f.front == Front::Claude);

    Sim c = today();  // a ringing call does not wait
    Call ring;
    ring.id = 1;
    c.logic.call(ring, c.t);
    c.wait(2);
    CHECK(c.f.look == Look::Large && c.f.front == Front::Note && c.f.note == NoteKind::Call);

    Sim d = today();  // nor do a dictation and the menu
    dictate(d, Dictating::Listening);
    d.wait(1);
    CHECK(d.f.look == Look::Slim && d.f.front == Front::Voice);
    Sim m = today();
    rightClick(m, 0, 60);
    m.wait(1);
    CHECK(m.f.front == Front::Menu);
}

void a_meeting_of_today_is_in_the_pill_from_an_hour_before_and_on_the_card() {
    Sim s;
    Metrics m;
    m.soonSlim = 240;
    s.logic.metrics(m);
    s.point(0, 5);
    s.wait(1);
    s.point(0, 29);
    s.press(0, 29);   // held down, it does not open
    const double start = s.t + 3700;
    s.logic.meeting("a", start, start + 1800, s.t, start + 40000);
    s.wait(1);
    CHECK(s.f.front == Front::None && s.f.later && !s.f.soon);
    NEAR(s.f.w, 193, .01);
    NEAR(s.logic.nextWake(s.t), start - 3600, .01);  // asleep until the hour begins
    s.to(start - 3598);
    CHECK(s.f.front == Front::None && s.f.soon);
    NEAR(s.f.w, 240, 1);
    s.to(start - 598);  // at ten minutes the meeting's own takes no pill from under the mouse, which goes on saying it
    CHECK(s.f.front == Front::None && s.f.soon);
    s.point(0, 300);
    s.wait(1);
    CHECK(s.f.front == Front::Note && s.f.note == NoteKind::Meeting);

    Sim c = today([](Sim& s) { s.logic.meeting("a", s.t + 7200, s.t + 9000, s.t, s.t + 40000); });
    CHECK(c.f.later);
    NEAR(c.f.h, 226, .01);
    CHECK(one(c.click(TodayX[0], TodayRowY), Action::OpenSpotify));

    Sim t = today([](Sim& s) { s.logic.meeting("a", s.t + 1800, s.t + 3600, s.t, s.t + 900); });  // that one is tomorrow's
    CHECK(!t.f.later && !t.f.soon);
    NEAR(t.f.h, 190, .01);
}

// The town's name, where the renderer says it begins, up to 388 from the card's left edge, on the date's line: a click
// opens its page, whose rows are 40 high from 76
const float TownX = 130, TownY = 11.3f + 75;
float townRowY(int i) { return 11.3f + 96 + 40 * i; }
Sim townCard() {
    return today([](Sim& s) {
        Metrics m;
        m.townX = 300;
        s.logic.metrics(m);
    });
}
Sim townPage() {
    Sim s = townCard();
    s.click(TownX, TownY);
    s.wait(1);
    return s;
}
std::vector<Action> key(Sim& s, TownKey k) {
    s.logic.townKey(k, s.t);
    s.f = s.logic.step(s.t);
    return s.logic.actions();
}
bool took(const std::vector<Action>& a, unsigned row) {
    return a.size() == 2 && a[0].kind == Action::TakeTown && a[0].request == row && a[1].kind == Action::CloseTown;
}

void a_click_on_the_towns_name_opens_its_page() {
    Sim s = townCard();
    s.point(TownX, TownY);
    s.wait(.3);
    CHECK(s.f.lit == Control::Town);
    CHECK(one(s.click(TownX, TownY), Action::TypeTown));   // the front, asked for once
    s.wait(1);
    CHECK(isToday(s.f) && s.f.typing);
    NEAR(s.f.h, 210, .01);
    NEAR(s.f.w, 408, .01);
    s.point(0, 300);   // and it stays without the mouse
    s.wait(3);
    CHECK(isToday(s.f) && s.f.typing && s.logic.actions().empty());
    s.point(0, 100);   // Ctrl does not make it see-through: AltGr is Ctrl and Alt
    s.keys(true);
    CHECK(!s.logic.seeThrough() && s.f.typing);

    Sim n = today();   // no weather, no button
    CHECK(n.click(TownX, TownY).empty());
    n.wait(1);
    CHECK(!n.f.typing);
}

void enter_and_a_click_take_a_row_of_the_towns_page() {
    Sim s = townPage();
    s.logic.towns(3, false, s.t);
    CHECK(key(s, TownKey::Down).empty() && s.f.marked == 1);
    CHECK(key(s, TownKey::Down).empty() && key(s, TownKey::Down).empty() && s.f.marked == 2);
    CHECK(key(s, TownKey::Up).empty() && s.f.marked == 1);
    CHECK(took(key(s, TownKey::Enter), 1));
    s.wait(1);
    CHECK(isToday(s.f) && !s.f.typing);
    NEAR(s.f.h, 190, .01);

    Sim m = townPage();   // the mouse marks a row, and its click takes it
    m.logic.towns(3, false, m.t);
    m.point(0, townRowY(2));
    CHECK(m.f.marked == 2);
    CHECK(took(m.click(0, townRowY(2)), 2));

    Sim q = townPage();   // Enter before the answer is there: the first is taken as it comes
    q.logic.towns(0, true, q.t);
    CHECK(key(q, TownKey::Enter).empty() && q.f.typing);
    q.logic.towns(2, false, q.t);
    CHECK(took(q.logic.actions(), 0));
}

void esc_a_lost_front_and_a_call_close_the_towns_page_with_nothing_changed() {
    Sim s = townPage();   // the app tells both as Esc
    s.logic.towns(3, false, s.t);
    CHECK(one(key(s, TownKey::Esc), Action::CloseTown));
    s.wait(1);
    CHECK(isToday(s.f) && !s.f.typing);
    CHECK(key(s, TownKey::Esc).empty());   // and nothing once it is shut

    Sim e = townPage();   // so does a click on the card beside its field and rows
    CHECK(e.click(0, 11.3f + 195).size() == 1 && !e.f.typing);

    Sim c = townPage();
    Call ring;
    ring.id = 1;
    c.logic.call(ring, c.t);
    c.wait(1);
    CHECK(c.f.front == Front::Note && c.f.note == NoteKind::Call && !c.logic.typing());
    CHECK(one(c.logic.actions(), Action::CloseTown));
}

void the_times_pill_opens_under_a_resting_mouse_and_not_as_it_comes_under_one() {
    Sim s;
    s.to(2);
    s.point(0, 29);
    s.wait(.2);
    CHECK(s.f.look == Look::Slim);
    s.wait(1);
    CHECK(isToday(s.f));
    s.point(0, 300);
    s.wait(.45);   // closing, and back onto what still shows of it
    CHECK(s.f.look == Look::Slim && s.f.h > 60);
    s.point(0, s.f.top + s.f.h - 5);
    s.wait(1);
    CHECK(isToday(s.f));

    Sim q = playing();   // the song ends under a mouse that rests on a button
    q.point(0, 29);
    q.wait(1);
    q.logic.music(Music::None, false, q.t);
    q.wait(2);
    CHECK(q.f.look == Look::Slim && q.f.front == Front::None);
    Sim r = playing();   // or before the player's .25 s were over
    r.point(-70, 29);
    r.wait(.1);
    r.logic.music(Music::None, false, r.t);
    r.wait(2);
    CHECK(r.f.look == Look::Slim && r.f.front == Front::None);
}

void todays_whatsapp_button_opens_it_and_nothing_waits() {
    Sim s = today([](Sim& s) { s.to(1), chat(s, 1), s.wait(8); });
    CHECK(one(s.click(TodayX[1], TodayY), Action::OpenWhatsApp));
    s.wait(2);
    CHECK(s.f.look == Look::Slim && s.f.front == Front::None && s.f.split < .01f);
}

// ---------------------------------------------------------------- the message's card

void message(Sim& s, unsigned arrived, const std::wstring& words, const wchar_t* who = L"Marin Vale") {
    s.logic.chat(arrived, true, s.t, who, words);
    s.f = s.logic.step(s.t);
}
const std::wstring Short = L"I am downstairs", Long(300, L'a');   // 5 and 12 s to be read
bool isCard(const Frame& f) { return f.look == Look::Large && f.front == Front::Chat; }
bool isSong(const Frame& f) { return f.look == Look::Slim && f.front == Front::Music; }

void a_message_with_words_is_a_card_over_a_song_that_goes_by_itself_after_its_reading_time() {
    Sim s = playing();
    const double at = s.t;
    message(s, 1, Short);
    CHECK(s.f.spark < .1f);
    s.to(at + .8);
    CHECK(isSong(s.f));   // the spark first
    s.to(at + 2.5);
    CHECK(isCard(s.f));
    NEAR(s.f.w, 408, .1);
    NEAR(s.f.h, 154, .1);
    s.to(at + 5.7);
    CHECK(isCard(s.f));
    s.to(at + 6.1);
    CHECK(isSong(s.f));

    Metrics m;
    m.chatLines = 3;
    Sim l = playing();   // a longer one stays longer, 12 s at most
    l.logic.metrics(m);
    const double from = l.t;
    message(l, 1, Long);
    l.to(from + 3);
    NEAR(l.f.h, 200, .1);
    l.to(from + 12.7);
    CHECK(isCard(l.f));
    l.to(from + 13.1);
    CHECK(isSong(l.f));

    m.chatBubbles = 2;   // two messages, three lines between them
    Sim two = playing();
    two.logic.metrics(m);
    message(two, 1, Short);
    two.wait(3);
    NEAR(two.f.h, 231, .1);

    Sim h = playing();   // the mouse on it keeps it, and a click anywhere on it opens WhatsApp
    message(h, 1, Short);
    h.wait(2);
    h.point(150, 140);
    h.wait(20);
    CHECK(isCard(h.f));
    h.point(0, 300);
    h.wait(.45);   // closing, and back onto what still shows of it
    h.point(0, h.f.top + h.f.h - 5);
    h.wait(1);
    CHECK(isCard(h.f));
    h.point(0, 300);
    h.wait(2);
    CHECK(isSong(h.f) && h.f.sign == Sign::Chat);
    Sim c = playing();
    message(c, 1, Short);
    c.wait(2);
    CHECK(opens(c.click(-150, 140)));
    c.wait(2);
    CHECK(isSong(c.f) && c.f.split < .01f);
}

void another_message_changes_the_card_in_place_and_it_ends_15_s_after_it_came_out() {
    Sim s = playing();
    const double at = s.t;
    message(s, 1, Short);
    s.to(at + 3);
    message(s, 2, Short);   // the same one: the words have their time from now
    s.to(at + 7.8);
    CHECK(isCard(s.f));
    s.to(at + 8.3);
    CHECK(isSong(s.f));

    Sim l = playing();
    const double from = l.t;
    message(l, 1, Long);
    l.to(from + 8);
    message(l, 2, Long, L"Ada Brook");
    CHECK(isCard(l.f));
    l.to(from + .9 + 14.8);
    CHECK(isCard(l.f));
    l.to(from + .9 + 15.3);
    CHECK(isSong(l.f));

    Sim late = playing();   // one that comes near the end of those 15 s still has 5 s of its own
    const double out = late.t + .9;
    message(late, 1, Long);
    late.to(out + 7);
    message(late, 2, Long);
    late.to(out + 14);
    message(late, 3, Short);
    late.to(out + 18.8);
    CHECK(isCard(late.f));
    late.to(out + 19.3);
    CHECK(isSong(late.f));
}

void no_card_comes_from_a_wave_or_the_assistant_and_a_question_goes_first() {
    Sim w;
    dictate(w, Dictating::Listening);
    w.wait(.5);
    message(w, 1, Short);
    w.wait(2);
    CHECK(w.f.look == Look::Slim && w.f.front == Front::Voice);
    Sim b = playing();   // nor with the wave on the circle
    dictate(b, Dictating::Listening);
    b.wait(.5);
    message(b, 1, Short);
    b.wait(2);
    CHECK(isSong(b.f));

    Sim h = playing();
    Assistant::News looks;
    looks.state = Helping::Looking;
    h.logic.assistant(looks, {}, h.t);
    h.wait(1);
    message(h, 1, Short);
    h.wait(2);
    CHECK(h.f.front == Front::Help);

    Sim q = playing();
    message(q, 1, Short);
    q.wait(2);
    q.tell({session("a", Needs, q.t)});
    q.wait(2);
    CHECK(q.f.look == Look::Slim && q.f.front == Front::Claude);
}

void resting_on_whatsapps_circle_opens_the_card_and_leaving_closes_it() {
    Sim s = playing();
    message(s, 1, Short);
    s.wait(10);
    CHECK(isSong(s.f) && s.f.sign == Sign::Chat);
    const float x = circleX(s.f);
    s.point(x, 29);
    s.wait(.2);
    CHECK(isSong(s.f));
    s.wait(1.5);
    CHECK(isCard(s.f));
    s.wait(30);
    CHECK(isCard(s.f));   // for as long as the mouse is on it
    s.point(0, 300);
    s.wait(.45);   // closing, and back onto what still shows of it
    s.point(0, s.f.top + s.f.h - 5);
    s.wait(1);
    CHECK(isCard(s.f));
    s.point(0, 300);
    s.wait(2);
    CHECK(isSong(s.f) && s.f.sign == Sign::Chat);
    CHECK(opens(s.click(circleX(s.f), 29)));   // a click there opens WhatsApp as ever

    Sim c;   // whatever has the pill: here the time, and a question that comes meanwhile goes first
    message(c, 1, Short);
    c.wait(10);
    c.point(circleX(c.f), 29);
    c.wait(1);
    CHECK(isCard(c.f));
    c.tell({session("a", Needs, c.t)});
    c.wait(2);
    CHECK(c.f.look == Look::Slim && c.f.front == Front::Claude);

    Sim f;   // out of the line the slim pill comes as ever, and resting on it opens the card
    f.logic.fullScreen(true, 0);
    message(f, 1, Short);
    f.wait(3);
    CHECK(f.f.look == Look::Strip);
    f.point(0, 5);
    f.wait(1);
    CHECK(f.f.look == Look::Slim && f.f.front == Front::Chat);
    f.point(0, 29);
    f.wait(1);
    CHECK(isCard(f.f));
    f.point(0, 300);
    f.wait(2);
    CHECK(f.f.look == Look::Strip);
}

// ---------------------------------------------------------------- with nothing on the pill stays

bool isTime(const Frame& f) { return f.look == Look::Slim && f.front == Front::None; }

void with_nothing_on_the_pill_is_there_with_no_mouse() {
    Sim s;
    s.to(2);
    CHECK(isTime(s.f) && s.f.slimNone.opacity > .99f);
    NEAR(s.f.w, 193, .01);
    s.point(0, 29);
    s.wait(1);
    s.gone();
    s.wait(2);
    CHECK(isTime(s.f));
}

void the_wheel_up_hides_the_pill_and_down_brings_it_back() {
    Sim s;
    s.point(0, 29);
    s.wait(1);
    s.wheel(120);
    s.wait(2);
    CHECK(s.f.look == Look::Strip);
    s.wheel(-120);   // where it was hidden
    s.wait(2);
    CHECK(isTime(s.f));
    s.point(0, 300);
    s.wait(2);
    CHECK(isTime(s.f));
}

void a_paused_song_gives_way_to_the_time_and_is_the_circle_beside_it() {
    Sim s = playing();
    s.pause();
    s.to(s.t + 35);
    CHECK(isTime(s.f) && s.f.split > .99f && s.f.circleCover == 1 && s.f.circleSign == 0);
    s.point(-22, 29);   // the mouse on the pill does not change it into the song
    s.wait(.2);
    CHECK(isTime(s.f) && s.f.split > .99f);
    CHECK(s.click(circleX(s.f), 29).empty());
    s.wait(2);
    CHECK(s.f.look == Look::Slim && s.f.front == Front::Music && s.f.split < .01f);
    s.point(0, 300);
    s.wait(40);
    CHECK(isTime(s.f) && s.f.split > .99f);

    Sim q;   // under the mouse no circle comes
    q.point(0, 29);
    q.press(0, 29);   // held down, it does not open
    q.wait(1);
    q.pause();
    q.wait(1);
    CHECK(isTime(q.f) && q.f.split < .01f);
    q.point(0, 300);
    q.release(0, 300);
    q.wait(2);
    CHECK(isTime(q.f) && q.f.split > .99f);
}

void what_waits_is_the_circle_beside_the_time() {
    Sim s;
    s.to(1);
    chat(s, 1);
    s.wait(3);
    CHECK(s.f.front == Front::Chat);   // its own pill in the first seconds, as ever
    s.wait(8);
    CHECK(isTime(s.f) && s.f.sign == Sign::Chat && s.f.split > .99f && s.f.circleSign == 1);
    CHECK(opens(s.click(circleX(s.f), 29)));
    s.wait(2);
    CHECK(isTime(s.f) && s.f.split < .01f);

    Sim p;
    p.to(1);
    shot(p, 1);
    p.wait(12);   // its pill has been, its minute is not over
    CHECK(isTime(p.f) && p.f.sign == Sign::Shot && p.f.split > .99f);
    CHECK(one(p.click(circleX(p.f), 29), Action::OpenShot));
    p.wait(2);
    CHECK(isTime(p.f) && p.f.split < .01f);
}

// the minute is the app's to wake for: the logic has no wake of its own
void the_pill_of_the_time_wakes_for_nothing_of_the_logics() {
    Sim s;
    s.to(3);
    CHECK(isTime(s.f) && s.logic.nextWake(s.t) == INFINITY);
    chat(s, 1);
    s.wait(20);
    CHECK(isTime(s.f) && s.logic.nextWake(s.t) == INFINITY);   // with WhatsApp's circle
    Sim p = playing();
    p.pause();
    p.wait(40);
    CHECK(isTime(p.f) && p.logic.nextWake(p.t) == INFINITY);   // and with a paused song's
}

int main() {
    RUN(a_request_asks_in_its_own_words_and_the_oldest_first);
    RUN(a_request_without_a_state_file_still_shows);
    RUN(a_request_and_its_state_file_are_one_question);
    RUN(the_card_with_buttons_and_limits_is_as_high_as_what_is_on_it);
    RUN(a_click_of_the_hand_on_allow_or_deny_answers_the_request_shown);
    RUN(allow_takes_nothing_that_is_not_from_the_hardware);
    RUN(a_button_arms_half_a_second_after_it_came_to_rest);
    RUN(a_button_needs_a_hardware_move_over_it_since_it_armed);
    RUN(a_pointer_a_program_moved_onto_a_button_arms_nothing);
    RUN(press_and_release_must_be_on_the_same_button);
    RUN(a_click_never_answers_another_request);
    RUN(without_the_whole_text_there_is_no_allow);
    RUN(allow_lights_only_when_a_click_would_press_it);
    RUN(one_click_is_one_answer_and_the_second_half_of_a_double_click_nothing);
    RUN(under_a_finished_ones_answer_are_ok_and_open);
    RUN(the_rows_stay_above_the_limits);
    RUN(every_slim_pill_grows_12_at_its_right_end_for_the_dot_and_nothing_else_moves);
    RUN(the_dot_is_on_the_line_and_on_cards_and_never_on_a_paused_island);
    RUN(a_meeting_has_8_seconds_and_a_spark_10_minutes_before_and_as_it_starts);
    RUN(a_meeting_told_late_shows_at_once_and_one_long_past_never);
    RUN(a_meeting_takes_the_pill_from_a_song_and_from_claude_for_its_8_seconds);
    RUN(a_meetings_card_opens_it_or_sends_it_away_for_good);
    RUN(a_meeting_is_the_circle_beside_a_song_and_comes_into_the_pill_by_a_click);
    RUN(the_meetings_pill_is_as_wide_as_measured_for_its_name_and_no_other_notes_is);
    RUN(a_new_screenshot_has_its_pill_for_8_of_its_60_seconds_and_no_spark);
    RUN(the_mouse_on_a_screenshot_holds_it_and_a_newer_one_starts_again);
    RUN(a_click_on_a_screenshot_opens_it_and_a_drag_takes_it_along);
    RUN(the_circle_belongs_to_the_first_of_these);
    RUN(with_nothing_else_on_the_pill_goes_to_the_first_of_these);
    RUN(under_the_mouse_no_circle_comes_for_a_note);
    RUN(a_meetings_minutes_wake_the_island_once_a_minute);
    RUN(a_timer_has_the_pill_for_as_long_as_it_runs);
    RUN(at_a_timers_end_one_sound_and_a_spark_every_5_seconds_until_it_is_clicked_away);
    RUN(a_timers_end_in_full_screen_sparks_on_the_line_and_on_a_paused_island_is_silent);
    RUN(a_running_timer_is_the_circle_beside_a_song_and_beside_claude);
    RUN(a_click_on_the_timers_circle_brings_it_into_the_pill_and_a_click_there_swaps_back);
    RUN(resting_on_the_timers_pill_opens_its_card_and_its_buttons_work);
    RUN(a_timers_card_that_is_open_keeps_its_place_until_it_closes);
    RUN(whatsapps_own_pill_goes_before_a_running_timer);
    RUN(a_short_note_borrows_the_pill_from_a_running_timer);
    RUN(the_island_sleeps_until_next_wake_with_a_timer_running_and_hidden);
    RUN(a_short_note_borrows_the_pill_and_gives_it_back);
    RUN(a_short_note_takes_the_pill_and_gives_it_back);
    RUN(no_circle_stands_beside_a_short_note);
    RUN(a_short_note_waits_for_the_mouse_to_leave_the_pill_and_lapses);
    RUN(a_short_note_waits_for_a_card_a_menu_a_held_button_and_a_question);
    RUN(a_click_on_a_short_note_only_sends_it_away);
    RUN(full_screen_tucked_away_or_paused_shows_no_short_note);
    RUN(nothing_on_is_the_pill);
    RUN(pointer_in_the_top_zone_shows_the_empty_pill);
    RUN(playing_is_the_slim_pill);
    RUN(lyric_pill_is_as_wide_as_the_longest_line);
    RUN(a_new_width_is_animated_even_after_a_long_rest);
    RUN(paused_music_lingers_30_seconds);
    RUN(lingering_music_gives_way_to_claude);
    RUN(a_song_paused_for_an_hour_keeps_its_circle_beside_claude);
    RUN(hover_brings_the_paused_song_back);
    RUN(hover_with_a_session_keeps_claude_in_front_and_shows_the_song_in_the_circle);
    RUN(large_sizes);
    RUN(full_screen_is_the_strip_until_hovered);
    RUN(needs_first_oldest_then_done_and_working_newest_first_at_most_five);
    RUN(the_newest_is_on_top_and_a_finish_below_keeps_its_dot);
    RUN(a_done_from_before_the_island_started_is_not_there);
    RUN(needs_takes_the_pill_after_the_spark_for_8_seconds);
    RUN(needs_without_music_simply_stays);
    RUN(done_takes_the_pill_for_8_seconds_and_leaves_the_circle);
    RUN(a_finish_sparks_and_takes_the_pill_whatever_window_is_in_front);
    RUN(an_answer_ends_the_alert_at_once);
    RUN(two_needs_a_second_apart_are_one_takeover);
    RUN(the_same_state_told_again_is_not_a_new_alert);
    RUN(full_screen_sparks_once_for_done_and_every_5_seconds_for_needs);
    RUN(full_screen_and_back_leave_the_rhythm_alone);
    RUN(the_pause_ends_with_a_spark_and_then_every_5_seconds);
    RUN(needs_sparks_every_5_seconds_until_answered);
    RUN(after_a_sleep_or_a_late_loop_one_spark_and_no_catching_up);
    RUN(rest_250_ms_opens_and_300_ms_away_closes);
    RUN(resting_on_a_button_or_beside_the_pill_never_opens);
    RUN(on_the_island_means_where_it_will_be);
    RUN(the_lyric_pill_it_opened_from_still_counts);
    RUN(a_shape_passing_under_a_still_pointer_never_opens_it);
    RUN(a_pill_that_comes_up_or_widens_under_a_pointer_nothing_had_read_does_not_open);
    RUN(a_move_off_a_shrinking_card_counts_even_when_the_window_saw_it_first);
    RUN(moving_onto_a_closing_island_reopens_it_at_once);
    RUN(moving_back_onto_what_still_shows_reopens_a_closing_island);
    RUN(leaving_through_any_edge_never_reopens_and_coming_back_does);
    RUN(a_click_that_shrinks_the_open_island_keeps_it_open_until_the_pointer_moves_away);
    RUN(a_press_and_release_on_one_control_is_one_action);
    RUN(a_press_on_a_button_never_opens_large);
    RUN(after_a_slim_click_the_pointer_must_move_before_resting_counts);
    RUN(the_mode_button_is_dead_without_lyrics);
    RUN(the_new_buttons_are_where_the_drawing_has_them);
    RUN(a_button_that_is_not_allowed_does_nothing_and_does_not_light);
    RUN(the_frame_carries_what_the_player_says_and_a_save_starts_the_swap);
    RUN(a_title_that_reaches_the_plus_scrolls);
    RUN(a_press_on_the_bar_asks_for_that_place_once_when_let_go);
    RUN(the_held_dot_follows_the_mouse_and_stops_at_both_ends);
    RUN(the_card_stays_while_the_bar_is_held_and_closes_300_ms_after_letting_go_outside);
    RUN(the_time_under_the_mouse_is_told_on_the_whole_bar);
    RUN(every_way_a_hold_ends_without_a_jump);
    RUN(after_a_jump_older_reports_do_not_move_the_dot_back);
    RUN(a_paused_song_is_moved_and_stays_paused);
    RUN(a_bar_that_cannot_be_moved_is_no_control);
    RUN(the_buttons_below_the_bar_and_the_title_above_keep_their_clicks);
    RUN(ctrl_the_wheel_and_the_right_button_do_nothing_while_the_bar_is_held);
    RUN(a_claude_alert_waits_while_the_bar_is_held);
    RUN(the_button_under_the_mouse_is_lit);
    RUN(the_large_looks_buttons_are_lit_too);
    RUN(a_mouse_that_only_lies_there_lights_nothing);
    RUN(between_two_buttons_nothing_flashes);
    RUN(when_the_buttons_slide_away_what_is_then_under_the_mouse_lights_up);
    RUN(nothing_stays_lit_once_the_island_is_no_longer_in_use);
    RUN(an_alert_taking_the_pill_over_keeps_the_look_while_the_buttons_fade);
    RUN(a_held_button_is_the_only_one_that_reacts);
    RUN(the_mode_button_of_a_song_without_lyrics_changes_nothing);
    RUN(a_mouse_resting_on_a_button_costs_nothing);
    RUN(claudes_pill_opens_from_anywhere_on_it_and_not_from_the_songs_circle);
    RUN(a_click_on_claudes_pill_opens_the_card_and_its_arrow_the_session);
    RUN(out_of_the_line_crossing_the_middle_opens_nothing_and_the_circle_shows_the_player);
    RUN(claude_taking_the_pill_under_a_still_mouse_opens_nothing);
    RUN(the_claude_card_is_as_high_as_what_is_on_it);
    RUN(claude_pill_open_button_and_rows_open_a_session);
    RUN(an_opened_done_session_stays_away_until_it_works_again);
    RUN(an_opened_done_that_then_asks_shows_nothing_green_first);
    RUN(an_alert_waits_for_the_open_player_to_close);
    RUN(a_takeover_does_not_end_under_the_pointer);
    RUN(the_circle_swaps_and_stays_put_until_the_pointer_leaves);
    RUN(the_open_claude_card_keeps_its_order_until_it_closes);
    RUN(the_open_claude_card_is_not_swapped_for_the_player);
    RUN(a_claude_card_reopened_before_it_has_closed_keeps_its_order);
    RUN(a_claude_card_reopened_before_it_has_closed_is_not_the_player);
    RUN(opening_moves_like_the_mockup);
    RUN(closing_moves_like_the_mockup);
    RUN(splitting_moves_like_the_mockup);
    RUN(strip_to_slim_moves_like_the_mockup);
    RUN(the_motion_does_not_depend_on_the_frame_rate);
    RUN(the_circle_is_born_only_once_the_pill_is_slim);
    RUN(the_circle_is_stretched_on_its_way_out_and_round_again_at_rest);
    RUN(the_circle_comes_and_goes_without_a_jump);
    RUN(the_circle_leaves_a_closing_card_as_a_drop_on_its_middle_line);
    RUN(the_circle_stays_on_its_line_beside_an_opening_card);
    RUN(the_circle_swings_out_past_its_place_and_glides_back);
    RUN(the_pill_does_not_swing_with_the_circle);
    RUN(the_neck_thins_along_apples_curve_and_breaks_once);
    RUN(out_of_the_line_and_into_it_the_circle_is_as_high_as_the_pill);
    RUN(reduced_motion_has_short_fades_no_spring_and_no_blur);
    RUN(bars_follow_the_levels_rising_twice_as_fast_as_they_fall);
    RUN(without_levels_the_wave_moves_calmly_and_no_two_bars_in_step);
    RUN(the_wave_flattens_in_350_ms_and_returns_after_a_wait);
    RUN(music_that_starts_or_stops_from_nothing_grows_from_dots_and_flattens_again);
    RUN(position_runs_while_playing);
    RUN(the_title_clock_starts_with_the_large_look_and_with_a_new_song);
    RUN(the_small_animations_have_their_own_clocks);
    RUN(at_rest_it_sleeps_for_ever);
    RUN(while_something_moves_it_wakes_at_once_and_for_the_wave_alone_30_times_a_second);
    RUN(it_wakes_exactly_for_the_timers);
    RUN(the_large_claude_look_wakes_each_second_for_its_times);
    RUN(a_long_title_wakes_when_it_starts_to_scroll);
    RUN(a_still_pointer_never_flaps_in_lyrics_mode);
    RUN(random_events_for_10_minutes_under_200_seeds);
    RUN(the_controls_work_with_reduced_motion);
    RUN(switching_reduced_motion_does_not_blink_the_content);
    RUN(a_press_that_never_gets_its_release_does_not_block_opening);
    RUN(after_opening_a_session_the_island_leaves_even_under_a_still_pointer);
    RUN(a_takeover_is_not_lost_when_the_player_closes_in_the_same_instant);
    RUN(an_opened_session_that_works_again_shows_its_next_done);
    RUN(a_click_holds_nothing_open_once_the_pointer_itself_is_gone);
    RUN(full_screen_told_again_does_not_restart_the_spark);
    RUN(a_song_that_expired_under_the_pointer_stays_a_second_longer);
    RUN(a_takeover_that_ran_out_under_the_pointer_stays_300_ms_longer);
    RUN(after_the_open_button_the_pill_does_not_open_again_before_the_pointer_left);
    RUN(a_pill_held_down_does_not_open);
    RUN(a_circle_that_is_not_there_yet_cannot_be_clicked);
    RUN(opening_a_question_ends_its_takeover);
    RUN(one_click_goes_to_a_finished_conversation);
    RUN(a_double_click_opens_one_conversation);
    RUN(a_click_meant_for_the_song_never_opens_claude);
    RUN(a_finish_waits_for_the_mouse_to_leave);
    RUN(music_picked_with_the_circle_stays);
    RUN(the_choice_ends_with_claudes_circle_or_no_song_and_not_with_the_last_session);
    RUN(a_question_over_a_paused_song_keeps_the_island_until_it_is_answered);
    RUN(a_question_while_music_plays_has_8_seconds_over_a_chosen_song_too);
    RUN(the_songs_circle_takes_the_island_back_until_a_new_question);
    RUN(a_song_played_over_a_held_question_has_the_island_again);
    RUN(a_finish_over_a_paused_song_keeps_the_island_until_it_works_again_or_the_songs_circle);
    RUN(a_question_goes_before_a_finish);
    RUN(full_screen_during_the_spark_cancels_the_takeover);
    RUN(the_pointer_matters_only_while_the_island_is_in_use_or_moving);
    RUN(a_paused_island_is_only_the_line_and_says_nothing);
    RUN(two_clicks_by_a_resting_pointer_swap_the_circle_and_back);
    RUN(a_click_by_a_resting_pointer_opens_the_card_and_it_stays);
    RUN(a_resting_pointer_that_never_clicks_holds_nothing);
    RUN(a_press_beside_the_island_is_not_use_of_it);
    RUN(a_press_by_a_pointer_in_use_starts_nothing_new);
    RUN(a_resting_click_is_like_a_moved_one_in_every_place);
    RUN(a_resting_click_opens_the_card_anywhere_on_claudes_pill_beside_a_long_paused_song);
    RUN(on_claudes_pill_over_an_expired_song_a_resting_and_a_moved_click_are_one);
    RUN(no_other_press_keeps_an_expired_song_away);
    RUN(a_resting_click_is_like_a_moved_one_under_200_seeds);
    RUN(the_rhythm_lasts_as_long_as_any_session_waits);
    RUN(a_done_sparks_once_and_moves_a_running_rhythm);
    RUN(an_answer_in_the_middle_of_a_spark_lets_it_run_out);
    RUN(what_a_click_opens_does_not_answer_and_reduced_motion_repeats_too);
    RUN(a_repeat_is_only_light_in_every_look);
    RUN(ctrl_on_the_pill_makes_it_see_through_until_the_pointer_has_left);
    RUN(altgr_is_not_ctrl_and_a_lost_pointer_ends_see_through);
    RUN(ctrl_on_the_card_closes_it_and_stays_see_through_meanwhile);
    RUN(a_press_with_ctrl_down_does_nothing_but_start_see_through);
    RUN(a_turn_of_the_wheel_tucks_it_away_and_one_on_the_line_brings_it_back);
    RUN(a_card_tucked_away_does_not_come_back_as_the_pointer_crosses_it);
    RUN(small_steps_count_together_and_a_turn_changes_once);
    RUN(a_turn_the_other_way_counts_at_once);
    RUN(the_wheels_collapse_goes_straight_to_the_line_at_once);
    RUN(the_wheels_collapse_never_turns_back);
    RUN(the_wheels_collapse_puts_the_light_out_before_anything_is_cut);
    RUN(scrolling_back_grows_faster_than_a_peek_with_the_same_soft_end);
    RUN(after_a_tuck_the_rest_keeps_its_motion);
    RUN(only_up_hides_it_and_only_down_brings_it_back);
    RUN(a_notch_down_presses_it_at_once_and_it_bounces_back);
    RUN(down_on_the_island_squishes_it_in_every_look);
    RUN(the_squish_is_the_pictures_alone);
    RUN(the_turn_that_brought_it_back_does_not_squish_it_as_well);
    RUN(many_notches_press_no_deeper_than_1_3);
    RUN(a_touchpads_small_steps_press_in_proportion);
    RUN(a_low_island_is_squished_no_more_than_it_can_take);
    RUN(reduced_motion_has_no_squish);
    RUN(full_screen_and_the_wheel_leave_each_other_alone);
    RUN(with_ctrl_the_wheel_is_not_the_islands);
    RUN(a_touchpads_delta_is_turned_round_where_the_page_follows_the_fingers);
    RUN(a_lone_step_the_other_way_is_none_of_a_touchpads_swipe);
    RUN(a_touchpad_turned_round_while_the_swipe_still_runs_out_counts_from_the_second_step);
    RUN(a_turn_near_the_slim_pill_is_the_islands_too);
    RUN(near_the_pill_it_would_be_while_it_is_only_the_line);
    RUN(where_it_was_hidden_the_other_way_brings_it_back_though_the_pill_would_be_narrower);
    RUN(near_an_open_card_counts_and_so_does_the_card_itself);
    RUN(near_it_nothing_but_the_wheel_is_different);
    RUN(near_it_a_key_or_button_down_full_screen_pause_menu_and_a_held_bar_keep_the_turn);

    RUN(a_right_click_on_any_look_opens_the_menu);
    RUN(the_menu_closes_when_the_mouse_has_left_and_by_a_second_right_click);
    RUN(nothing_else_takes_the_island_while_the_menu_is_open);
    RUN(a_size_and_the_switch_leave_the_menu_open_and_every_other_choice_closes_it);
    RUN(a_change_of_size_never_closes_the_menu);
    RUN(the_menus_timer_row_starts_a_timer_of_5_10_25_or_60_minutes_and_closes_it);
    RUN(the_line_stays_4_px_at_every_size);
    RUN(the_four_sizes_are_46_apart_and_end_with_the_switch);
    RUN(with_the_menu_open_the_wheel_does_nothing);
    RUN(ctrl_on_the_menu_closes_it_and_no_right_click_opens_it_while_see_through);
    RUN(a_player_that_lost_its_content_does_not_open_again_by_itself);
    RUN(a_press_whose_release_went_elsewhere_blocks_nothing);
    RUN(two_quick_clicks_on_shuffle_and_loop_are_two);
    RUN(the_frame_says_when_the_island_is_not_in_use);
    RUN(a_question_asked_while_the_island_was_away_has_the_pill_when_it_is_back);
    RUN(a_question_the_island_left_during_its_spark_has_the_pill_when_it_is_back);
    RUN(a_question_waiting_for_the_menu_that_pauses_the_island_has_the_pill_afterwards);
    RUN(a_question_put_aside_stays_aside_when_the_island_comes_back);
    RUN(a_playing_song_is_as_before_when_the_island_comes_back);
    RUN(coming_back_takes_no_open_player_and_opens_nothing);
    RUN(a_question_waiting_behind_a_player_that_is_tucked_away_has_not_had_the_pill);
    RUN(a_finish_that_came_while_the_island_was_away_has_the_pill_when_it_is_back);

    RUN(a_message_sparks_once_and_the_circle_is_whatsapps);
    RUN(another_message_sparks_again_but_never_within_5_s_of_whatsapps_last);
    RUN(a_waiting_question_keeps_claudes_orange_circle);
    RUN(working_and_done_give_the_circle_to_whatsapp_and_have_it_back);
    RUN(a_click_on_whatsapps_circle_opens_it_and_nothing_else);
    RUN(read_elsewhere_ends_the_waiting);
    RUN(with_nothing_else_on_whatsapps_own_pill_comes_for_5_s);
    RUN(a_song_or_a_session_takes_the_pill_and_whatsapp_has_the_circle);
    RUN(full_screen_and_the_wheel_see_only_the_spark);
    RUN(paused_from_the_menu_a_message_does_nothing_until_resumed);
    RUN(an_open_card_or_menu_stays_and_the_circle_is_whatsapps_after_it);
    RUN(nothing_under_the_mouse_is_exchanged_as_a_message_comes_or_goes);
    RUN(a_song_that_ends_under_the_mouse_leaves_the_empty_pill_and_no_circle_comes_there);
    RUN(the_circles_sign_is_whatsapps_until_it_has_faded);
    RUN(with_reduced_motion_a_message_sparks_and_fades_over);
    RUN(whatsapps_pill_borrows_the_main_pill_for_5_s_and_gives_it_back);
    RUN(whatsapps_pill_is_as_wide_as_the_name_needs_and_12_more_with_the_dot);
    RUN(whatsapps_pill_waits_for_the_mouse_a_card_the_menu_and_a_held_button_and_lapses);
    RUN(the_mouse_keeps_whatsapps_pill_and_a_click_anywhere_on_it_opens_whatsapp);
    RUN(whatsapps_pill_takes_nothing_from_a_question_a_finish_a_call_a_note_or_a_meeting);
    RUN(the_same_person_does_not_keep_whatsapps_pill_and_another_has_5_s);
    RUN(full_screen_takes_whatsapps_pill_away_and_brings_none_back);

    RUN(what_is_blue_pulsates_every_2_8_s_on_the_logics_clock);
    RUN(it_wakes_15_times_a_second_while_something_blue_can_be_seen);
    RUN(it_is_not_woken_for_the_pulse_while_nothing_blue_can_be_seen);
    RUN(the_meetings_pill_takes_its_click_while_an_ended_timer_is_on_the_circle);
    RUN(a_timer_that_ended_while_the_pc_slept_rings_once_and_sparks_from_now);
    RUN(a_meeting_told_with_a_corrected_start_is_the_same_meeting);
    RUN(a_press_on_allow_or_deny_belongs_to_the_request_it_began_on);
    RUN(a_press_on_the_arrow_or_a_row_belongs_to_the_conversation_it_began_on);
    RUN(a_note_brought_into_the_pill_leaves_no_choice_behind);
    RUN(claudes_mark_stands_beside_a_note_once_claude_asks_or_has_finished);
    RUN(a_paused_song_stays_the_circle_beside_a_timer_or_a_meeting);
    RUN(with_nothing_else_on_a_second_thing_is_the_circle_beside_the_note);
    RUN(under_the_mouse_no_circle_comes_or_goes_beside_a_note_alone);
    RUN(with_claude_at_work_a_paused_song_stays_the_circle_beside_a_note);
    RUN(the_circle_goes_round_note_song_and_claude);
    RUN(in_the_round_whatever_else_happens_has_the_circle_at_once);
    RUN(another_meeting_in_a_clicked_ones_place_has_the_pill_for_its_8_seconds_only);
    RUN(claudes_mark_brings_claude_whatever_was_chosen_before);
    RUN(choosing_the_other_note_ends_the_round);


    RUN(with_one_monitor_the_menu_has_no_monitor_row);
    RUN(with_two_to_four_monitors_the_menu_has_a_row_of_their_numbers);
    RUN(the_rows_under_the_monitors_are_40_lower);
    RUN(the_number_it_is_on_does_nothing);
    RUN(a_choice_slides_into_the_line_asks_for_the_move_once_and_comes_out);
    RUN(it_comes_out_of_the_line_as_by_a_turn_of_the_wheel_down_on_it);
    RUN(with_reduced_motion_it_changes_monitor_without_a_slide);
    RUN(with_nothing_to_show_only_the_line_changes_monitor);
    RUN(on_the_way_nothing_opens_it_and_nothing_stops_it);
    RUN(the_pointer_left_on_the_old_monitor_opens_nothing);
    RUN(a_pointer_heard_on_the_way_is_not_on_the_island_after_the_move);
    RUN(a_pointer_above_the_top_edge_is_outside_in_every_look);
    RUN(a_monitor_that_comes_or_goes_while_the_menu_is_open_takes_its_row_along);
    RUN(a_call_sparks_and_opens_its_card_by_itself);
    RUN(a_call_stays_open_wherever_the_mouse_is_and_sparks_every_5_seconds);
    RUN(a_call_goes_over_everything_with_no_circle);
    RUN(no_menu_opens_over_a_call);
    RUN(after_a_call_nothing_that_was_open_is_open_again);
    RUN(a_held_button_of_the_mouse_holds_the_call_back_until_it_is_let_go);
    RUN(scroll_up_puts_this_call_into_the_line_and_the_mouse_or_a_scroll_down_brings_it_back);
    RUN(after_a_call_a_tucked_or_full_screen_island_is_the_line_again);
    RUN(a_click_of_the_hand_answers_the_call_that_rings);
    RUN(the_calls_buttons_arm_as_allow_and_deny_do_and_an_unarmed_press_does_nothing);
    RUN(after_a_click_the_card_goes_at_once_and_the_island_is_what_it_was);
    RUN(a_call_that_stops_takes_its_card_and_for_half_a_second_a_click_there_does_nothing);
    RUN(a_second_call_in_the_firsts_place_comes_out_and_arms_anew);
    RUN(a_paused_island_shows_nothing_of_a_call);
    RUN(claudes_8_seconds_do_not_run_out_unseen_under_a_call);
    RUN(a_call_holds_on_another_monitor_with_reduced_motion_and_at_every_size);
    RUN(a_ringing_call_wakes_the_island_only_for_its_sparks);
    RUN(accept_and_decline_arm_half_a_second_after_they_can_be_seen);
    RUN(a_note_cards_words_begin_while_it_grows);
    RUN(the_songs_cover_and_wave_wait_for_a_card_to_be_a_pill);
    RUN(a_right_click_from_the_line_opens_the_menu_also_while_it_rings_and_the_card_waits);
    RUN(an_accepted_voice_call_is_the_pill_with_its_time_for_as_long_as_it_runs);
    RUN(a_song_or_claude_is_the_circle_beside_a_running_call_and_a_click_swaps_them);
    RUN(claudes_question_is_the_circle_and_nothing_takes_the_pill_from_a_running_call);
    RUN(resting_on_a_running_calls_pill_or_a_click_opens_its_card);
    RUN(the_running_calls_two_buttons_take_the_hand_alone_armed_as_accept_is);
    RUN(a_click_on_the_logo_or_the_name_asks_for_whatsapps_window_and_the_call_stays);
    RUN(call_ended_stands_on_the_pill_for_2_seconds);
    RUN(in_full_screen_or_tucked_a_running_call_is_the_line_with_a_green_end);
    RUN(a_running_call_wakes_the_island_once_a_second_only_while_it_is_seen);
    RUN(a_click_meant_to_open_a_running_calls_card_is_not_one_on_its_name);
    RUN(a_running_calls_card_that_goes_by_itself_leaves_nothing_to_hit_for_half_a_second);
    RUN(with_nothing_on_or_only_the_line_the_wave_has_the_pill);
    RUN(the_mouse_on_the_wave_opens_nothing_and_a_click_ends_it);
    RUN(beside_what_is_in_the_pill_the_circle_is_the_wave);
    RUN(the_wave_in_the_pill_keeps_it_and_what_starts_meanwhile_waits);
    RUN(as_dictation_begins_a_card_and_the_menu_close_to_the_pill_and_a_calls_card_stays);
    RUN(the_wave_that_goes_leaves_the_pill_under_the_mouse_and_the_circle_waits_for_it);
    RUN(the_bars_are_the_voice_from_the_middle_outwards);
    RUN(writing_the_bars_sink_and_a_ripple_runs_outwards_once_a_second);
    RUN(with_animations_off_the_bars_follow_the_voice_and_the_ripple_stands_still);
    RUN(at_rest_after_a_dictation_nothing_wakes_the_island);
    RUN(the_menus_dictation_key_row_asks_for_a_key_until_one_is_chosen_or_the_menu_closes);

    RUN(the_assistants_ok_takes_the_owners_hand_once);
    RUN(the_assistant_never_covers_what_is_ringed);
    RUN(after_the_assistant_the_island_is_as_it_was);
    RUN(a_ringing_call_goes_before_the_assistant);
    RUN(clicks_pass_only_where_what_is_ringed_lies_under_the_pill);
    RUN(the_assistants_stop_takes_the_first_press);
    RUN(a_new_question_arms_the_ok_anew);
    RUN(a_double_click_on_the_pills_ok_does_not_stop);
    RUN(the_menus_assistant_key_row_chooses_its_own_key);
    RUN(the_api_keys_row_opens_their_page_and_the_menu_opens_on_its_rows_again);
    RUN(spotifys_row_has_the_buttons_of_its_state);
    RUN(opening_the_api_keys_page_asks_for_the_try_once);
    RUN(paste_comes_out_once_for_each_click);
    RUN(remove_needs_a_second_click_that_is_no_double_click);
    RUN(the_menus_new_row_and_quit_and_the_pages_buttons_are_hit_where_they_are_drawn);
    RUN(the_calendars_entry_has_connect_or_remove_in_every_state);
    RUN(check_for_updates_is_asked_once_and_the_menu_stays);
    RUN(the_update_rows_end_stands_until_the_menu_closes);
    RUN(the_update_row_and_quit_are_hit_where_they_are_drawn);

    RUN(ok_on_the_pill_clears_and_asks_for_no_window);
    RUN(ok_and_open_on_the_card);
    RUN(a_pinned_one_keeps_the_pill);

    RUN(a_click_on_the_empty_pill_opens_today);
    RUN(each_button_of_today_asks_for_its_thing_and_closes_it);
    RUN(todays_timer_has_the_four_minutes_as_a_second_step);
    RUN(a_click_on_the_towns_name_opens_its_page);
    RUN(enter_and_a_click_take_a_row_of_the_towns_page);
    RUN(esc_a_lost_front_and_a_call_close_the_towns_page_with_nothing_changed);
    RUN(the_times_pill_opens_under_a_resting_mouse_and_not_as_it_comes_under_one);
    RUN(todays_whatsapp_button_opens_it_and_nothing_waits);
    RUN(a_message_with_words_is_a_card_over_a_song_that_goes_by_itself_after_its_reading_time);
    RUN(another_message_changes_the_card_in_place_and_it_ends_15_s_after_it_came_out);
    RUN(no_card_comes_from_a_wave_or_the_assistant_and_a_question_goes_first);
    RUN(resting_on_whatsapps_circle_opens_the_card_and_leaving_closes_it);
    RUN(what_comes_while_today_is_open_waits_until_it_has_closed);
    RUN(a_meeting_of_today_is_in_the_pill_from_an_hour_before_and_on_the_card);
    RUN(with_nothing_on_the_pill_is_there_with_no_mouse);
    RUN(the_wheel_up_hides_the_pill_and_down_brings_it_back);
    RUN(a_paused_song_gives_way_to_the_time_and_is_the_circle_beside_it);
    RUN(what_waits_is_the_circle_beside_the_time);
    RUN(the_pill_of_the_time_wakes_for_nothing_of_the_logics);

    std::printf("%s: %d failure%s\n", failures ? "FAILED" : "OK", failures, failures == 1 ? "" : "s");
    return failures ? 1 : 0;
}
