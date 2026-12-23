// The logic's behaviour, as tests. One line per failure, exit code 1 on any failure.
#include "logic.h"
#include "shape.h"
#include <algorithm>
#include <atomic>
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
    void tell(const std::vector<Session>& s, bool inFront = false) { logic.sessions(s, inFront, t); f = logic.step(t); }
    void press(float x, float y) { logic.press(x, y, t); f = logic.step(t); }
    void keys(bool ctrl, bool alt = false) { logic.keys(ctrl, alt, t); f = logic.step(t); }
    void wheel(int delta = 120) { logic.wheel(delta, t); f = logic.step(t); }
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

void nothing_on_is_the_strip() {
    Sim s;
    s.to(2);
    CHECK(s.f.look == Look::Strip);
    CHECK(s.f.front == Front::None);
    NEAR(s.f.w, 120, .01);
    NEAR(s.f.h, 4, .01);
    NEAR(s.f.top, 0, .01);
    NEAR(s.f.left, -60, .01);
    NEAR(s.f.rTop, 0, .01);
    NEAR(s.f.rBottom, 4, .01);
}

void pointer_in_the_top_zone_shows_open_spotify() {
    Sim s;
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
    NEAR(s.f.w, 125, .01);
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
    CHECK(s.f.look == Look::Strip);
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
    CHECK(order(s.logic) == "ecfbd");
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
    CHECK(s.f.look == Look::Strip && s.logic.shown().empty());  // only the spark, on the strip
    NEAR(s.f.spark, .5, .001);
    s.to(1);
    CHECK(s.f.look == Look::Slim && s.f.front == Front::Claude);
    s.to(100);
    CHECK(s.f.look == Look::Slim && s.f.front == Front::Claude);
}

void done_takes_the_pill_for_5_seconds_and_leaves_the_circle() {
    Sim s = busy();
    s.tell({session("a", Done, 5)});
    s.to(5.91);
    CHECK(s.f.front == Front::Claude);
    s.to(10.89);
    CHECK(s.f.front == Front::Claude);
    s.to(10.91);
    CHECK(s.f.front == Front::Music);
    s.to(1000);
    CHECK(s.f.front == Front::Music);
    NEAR(s.f.split, 1, .001);
    CHECK(s.logic.shown().size() == 1);
}

void done_with_claude_in_front_only_shows_the_circle() {
    Sim s = busy();
    s.tell({session("a", Done, 5)}, true);
    CHECK(s.f.spark >= .9f);
    CHECK(s.logic.shown()[0].state == Done);
    s.to(6);
    CHECK(s.f.front == Front::Music);
    NEAR(s.f.split, 1, .02);

    Sim quiet = busy(false);
    quiet.tell({session("a", Done, 5)}, true);
    quiet.to(7);
    CHECK(quiet.f.look == Look::Slim && quiet.f.front == Front::Claude);
    CHECK(quiet.f.spark >= .9f);
    NEAR(quiet.f.split, 0, .001);
}

void needs_ignores_claude_in_front() {
    Sim s = busy();
    s.tell({session("a", Needs, 5)}, true);
    NEAR(s.f.spark, 0, .001);
    s.to(6);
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
    CHECK(g.f.look == Look::Strip);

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

void open_spotify() {
    Sim s;
    s.point(0, 5);
    s.wait(1);
    CHECK(one(s.click(0, 29), Action::OpenSpotify));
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
    CHECK(one(s.click(158, 52.8f), Action::OpenSession, "ask"));  // the arrow
    s.wait(5);
    CHECK(s.f.look == Look::Slim);  // and the island gets out of the way while the pointer stays
}

void an_opened_done_session_stays_away_until_it_works_again() {
    Sim s = busy();
    s.tell({session("a", Done, 5)});
    s.to(8);
    CHECK(one(s.arrow(), Action::OpenSession, "a"));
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
    CHECK(one(s.arrow(), Action::OpenSession, "a"));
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
        const double seconds = state == Needs ? 8 : 5;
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
        s.to(closed + seconds - .05);
        CHECK(s.f.front == Front::Claude);
        s.to(closed + seconds + .05);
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
    CHECK(order(s.logic) == "acfed");  // closed: the normal order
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
    CHECK(s.f.look == Look::Strip);

    Sim w = playing();
    w.pause();
    w.to(3600);
    CHECK(w.f.look == Look::Strip);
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
        for (int i = 0; i < others; ++i)
            CHECK(one(s.click(0, 11.3f + claudeRows(0) + 30 * i + 15), Action::OpenSession, i ? "c" : "b"));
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

    Sim o;  // "Open Spotify"
    o.point(0, 5);
    o.wait(1);
    o.point(0, 29);
    CHECK(o.f.lit == Control::Spotify);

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
    s.to(2);
    s.play();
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
    CHECK(s.f.w < 193);  // and while the pill leaves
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
    CHECK(s.logic.nextWake(0) == INFINITY);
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
    p.point(0, 5);
    p.wait(2);
    CHECK(p.logic.nextWake(p.t) == INFINITY);
    p.gone();
    NEAR(p.logic.nextWake(p.t), p.t + .3, 1e-9);
}

void the_large_claude_look_wakes_each_second_for_its_times() {
    Sim s;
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
void numbers(const Frame& f, float (&v)[22]) {
    const float all[] = {f.w, f.h, f.left, f.top, f.rTop, f.rBottom,  f.split, f.p, f.lm, f.ly,
                         f.largeMusic.opacity, f.largeClaude.opacity, f.slimMusic.opacity, f.slimClaude.opacity, f.slimNone.opacity, f.shared.opacity, f.circleCover,
                         f.amp, f.paused, f.stretch, f.largeMusic.blur, f.slimMusic.blur};
    std::copy(all, all + 22, v);
}
// the fastest each may change, per second (the large layer unblurs 7 DIP in 70 ms, and goes back 2.5 times as fast)
const float Speed[22] = {6000, 6000, 6000, 1000, 2000, 2000,  25, 25, 25, 25,  30, 30, 15, 15, 15, 15, 15,  5, 6, 4, 260, 80};

void random_events_for_10_minutes_under_200_seeds() {
    std::atomic<int> nan = 0, size = 0, asleep = 0, jumps = 0, teleports = 0, finished = 0, lit = 0, wronglyLit = 0;
    inParallel(200, [&](int index) {
        const unsigned seed = index + 1;
        Random r{seed * 2654435761ull + 1};
        Logic logic;
        Frame f = logic.step(0);
        std::vector<Session> list;
        double t = 0, event = 0;
        float x = 0, y = 0;
        float px = 0, py = 0;     // where the logic last heard of the pointer
        bool reduced = false, gone = false;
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

        const auto look = [&](const Frame& a) {
            float v[22];
            numbers(a, v);
            for (float n : v) nan += !std::isfinite(n);
            for (float n : a.bars) nan += !std::isfinite(n) || n < -.001f || n > 1.001f;
            size += !(a.w >= 0 && a.w <= 500 && a.h >= 0 && a.h <= 500 && std::abs(a.left) <= 500);
        };
        const auto apart = [](const Frame& a, const Frame& b, float seconds, float slack) {
            float u[22], v[22];
            numbers(a, u);
            numbers(b, v);
            for (int i = 0; i < 22; ++i)
                if (std::abs(u[i] - v[i]) > Speed[i] * seconds + slack) return true;
            for (int i = 0; i < 6; ++i)
                if (std::abs(a.bars[i] - b.bars[i]) > 7 * seconds + slack) return true;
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
                float u[22], v[22];
                numbers(f, u);
                numbers(then, v);
                for (int i = 0; i < 22; ++i) asleep += std::abs(u[i] - v[i]) > 1e-4f;
                for (int i = 0; i < 6 && !wave; ++i) asleep += std::abs(f.bars[i] - then.bars[i]) > 1e-4f;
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
            event = t + (r.below(40) == 0 ? r.between(5, 45) : r.between(.01f, .7f));
            const Frame before = logic.step(t);
            bool toggledReduced = false;
            switch (r.below(16)) {
                case 0: logic.music(static_cast<Music>(r.below(3)), r.below(3) != 0, t); break;
                case 1: logic.track(r.between(0, 300), r.between(0, 300), t); break;
                case 2: r.below(2) ? logic.newSong(t) : logic.line(t); break;
                case 3: case 4: {
                    std::vector<Session> next;
                    for (const char* id : {"a", "b", "c", "d", "e", "f", "g"}) {
                        if (r.below(3)) continue;
                        const auto old = std::find_if(list.begin(), list.end(), [&](const Session& s) { return s.id == id; });
                        Session s = old != list.end() && r.below(2) ? *old : session(id, static_cast<ClaudeState>(r.below(3)), t);
                        next.push_back(s);
                    }
                    logic.sessions(list = next, r.below(4) == 0, t);
                    break;
                }
                case 5: {
                    Metrics m;
                    m.title = r.between(0, 600);
                    m.widestLine = r.between(0, 600);
                    m.claudeSlim = r.between(230, 300);
                    m.claudeLarge = r.between(120, 420);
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
                    if (r.below(2)) x = r.between(-260, 260), y = r.between(0, 300);
                    else {
                        const float xs[] = {-100, -70, -40, 0, 40, 100, 160.8f, 158}, ys[] = {5, 29.65f, 52.8f, 120, 168.7f, 219.7f};
                        x = xs[r.below(8)], y = ys[r.below(6)];
                    }
                    logic.pointer(px = x, py = y, t);
                    gone = false;
                    break;
                case 12: logic.pointerGone(t), gone = true; break;
                case 13: logic.press(px = x, py = y, t), gone = false; break;
                case 14: case 15:
                    if (r.below(2)) logic.press(x, y, t), gone = false;
                    logic.release(px = r.below(8) ? x : x + 30, py = y, t);
                    logic.actions();
                    break;
            }
            f = logic.step(t);
            look(f);
            lights(f, t);
            if (!reduced && !toggledReduced) teleports += apart(before, f, 0, 1e-4f);  // an event alone moves nothing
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
    CHECK(lit > 10000);  // or the runs prove little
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
    CHECK(one(s.arrow(), Action::OpenSession, "a"));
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
    CHECK(s.f.look == Look::Strip);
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
    CHECK(none.f.look == Look::Strip);  // without a session the long paused song is the line, as ever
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

void claude_done_has_5_seconds_over_a_chosen_paused_song() {
    Sim s = chosen();
    s.tell({session("a", Done, s.t)});
    s.wait(1.5);
    CHECK(pillOf(s.f, Front::Claude));
    s.wait(5);
    CHECK(pillOf(s.f, Front::Music));
    CHECK(s.logic.shown()[0].state == Done);  // the green circle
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
    CHECK(s.f.look == Look::Strip);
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
    CHECK(s.f.look == Look::Strip);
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
    float u[22], v[22];
    numbers(a, u);
    numbers(b, v);
    for (Layer Frame::*l : {&Frame::largeClaude, &Frame::slimClaude, &Frame::slimNone, &Frame::shared})
        if ((a.*l).blur != (b.*l).blur) return false;
    return std::equal(u, u + 22, v) && std::equal(a.bars, a.bars + 6, b.bars) && a.look == b.look && a.front == b.front &&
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
    // "Open Spotify" only ever shows to a pointer in use, so the way to it starts on the line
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
        {"Open Spotify", 0, 5, 0, 29, nothing, nothing, [](const Frame&, const std::vector<Action>& a) { return asks(a, Action::OpenSpotify); }},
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
            const bool inFront = r.below(4) == 0;
            return [=](Sim& s) { s.logic.sessions(next, inFront, s.t); };
        }
        case 4: {
            Metrics m;
            m.widestLine = r.between(0, 320);
            m.claudeSlim = r.between(230, 300);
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
    s.point(-68, 29);  // still over where the pill was: that does not bring it out, and a turn there is nothing
    s.wait(.31);
    s.wheel(-120);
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
// on top the four sizes, 46 wide each, the last one ending with the switch below, 20 from the right edge; the demo choices
// below, three to a line of 28.
constexpr float RowSize = 47.3f, RowPause = 87.3f, RowStartup = 127.3f, RowQuit = 167.3f, DemoFirst = 201.3f;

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
        check(std::abs(s.f.w - 300) < .01f && std::abs(s.f.h - 192) < .01f && std::abs(s.f.left + 150) < .01f, place.name, __LINE__);
        check(s.f.largeMenu.opacity > .99f && s.f.largeMusic.opacity == 0 && s.f.largeClaude.opacity == 0, place.name, __LINE__);
        s.point(0, RowQuit);  // and the mouse can move about on it
        s.wait(1);
        check(s.f.front == Front::Menu, place.name, __LINE__);
    }
    Sim s;
    rightClick(s, 0, 2, true);
    s.wait(2);
    NEAR(s.f.h, 304, .01);  // with the demo choices
}

void the_menu_closes_when_the_mouse_has_left_and_by_a_second_right_click() {
    Sim s;
    openMenu(s);
    s.point(0, 150);  // on the menu
    s.wait(2);
    CHECK(s.f.front == Front::Menu);
    s.point(0, 320);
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
    Sim d;  // a done that came meanwhile has its 5 s once the mouse has left
    openMenu(d);
    d.tell({session("a", Done, d.t)});
    d.wait(8);
    d.point(0, 320);
    d.wait(1);
    CHECK(d.f.front == Front::Claude);
    d.wait(5);
    CHECK(d.f.front == Front::Music);
}

void a_size_and_the_switch_leave_the_menu_open_and_every_other_choice_closes_it() {
    struct Choice { const char* name; float x, y; Control is; bool stays; };
    const Choice choices[] = {
        {"80 %", -29, RowSize, Control::Size80, true}, {"90 %", 17, RowSize, Control::Size90, true},
        {"100 %", 63, RowSize, Control::Size100, true}, {"110 %", 109, RowSize, Control::Size110, true},
        {"Start with Windows", 0, RowStartup, Control::Startup, true}, {"Pause the island", 0, RowPause, Control::Pause, false},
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
    s.point(0, 300);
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

void run(void (*body)(), const char* name) {
    test = name;
    body();
}
#define RUN(t) run(t, #t)

}  // namespace

int main() {
    RUN(nothing_on_is_the_strip);
    RUN(pointer_in_the_top_zone_shows_open_spotify);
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
    RUN(needs_takes_the_pill_after_the_spark_for_8_seconds);
    RUN(needs_without_music_simply_stays);
    RUN(done_takes_the_pill_for_5_seconds_and_leaves_the_circle);
    RUN(done_with_claude_in_front_only_shows_the_circle);
    RUN(needs_ignores_claude_in_front);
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
    RUN(open_spotify);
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
    RUN(music_picked_with_the_circle_stays);
    RUN(the_choice_ends_with_claudes_circle_or_no_song_and_not_with_the_last_session);
    RUN(a_question_over_a_paused_song_keeps_the_island_until_it_is_answered);
    RUN(a_question_while_music_plays_has_8_seconds_over_a_chosen_song_too);
    RUN(the_songs_circle_takes_the_island_back_until_a_new_question);
    RUN(a_song_played_over_a_held_question_has_the_island_again);
    RUN(claude_done_has_5_seconds_over_a_chosen_paused_song);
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

    RUN(a_right_click_on_any_look_opens_the_menu);
    RUN(the_menu_closes_when_the_mouse_has_left_and_by_a_second_right_click);
    RUN(nothing_else_takes_the_island_while_the_menu_is_open);
    RUN(a_size_and_the_switch_leave_the_menu_open_and_every_other_choice_closes_it);
    RUN(a_change_of_size_never_closes_the_menu);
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

    std::printf("%s: %d failure%s\n", failures ? "FAILED" : "OK", failures, failures == 1 ? "" : "s");
    return failures ? 1 : 0;
}
