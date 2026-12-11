#define _DARWIN_C_SOURCE
#define _POSIX_C_SOURCE 200809L

#include "bs_engine.h"
#include "bs_engine_internal.h"

#include <assert.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <sys/stat.h>
#include <unistd.h>

#ifndef BS_ENABLE_GUILE
#define BS_ENABLE_GUILE 1
#endif

#ifndef UPSTREAM_GAMES_DIR
#define UPSTREAM_GAMES_DIR "upstream/aisleriot/games"
#endif

static int g_tests_run = 0;
static int g_tests_failed = 0;
static char g_tmp_dir[512];

#define ASSERT_TRUE(cond) do { \
    if (!(cond)) { \
        fprintf(stderr, "FAIL [%s:%d]: %s\n", __FILE__, __LINE__, #cond); \
        g_tests_failed++; \
        return; \
    } \
} while (0)

#define ASSERT_EQ_INT(a, b) do { \
    long long _a = (long long)(a); \
    long long _b = (long long)(b); \
    if (_a != _b) { \
        fprintf(stderr, "FAIL [%s:%d]: %s (%lld) != %s (%lld)\n", \
                __FILE__, __LINE__, #a, _a, #b, _b); \
        g_tests_failed++; \
        return; \
    } \
} while (0)

#define ASSERT_EQ_STR(a, b) do { \
    const char *_a = (a); \
    const char *_b = (b); \
    if (!_a || !_b || strcmp(_a, _b) != 0) { \
        fprintf(stderr, "FAIL [%s:%d]: %s (\"%s\") != %s (\"%s\")\n", \
                __FILE__, __LINE__, #a, _a ? _a : "(null)", #b, _b ? _b : "(null)"); \
        g_tests_failed++; \
        return; \
    } \
} while (0)

static void write_fixture(const char *name, const char *content) {
    char path[768];
    snprintf(path, sizeof(path), "%s/%s.scm", g_tmp_dir, name);
    FILE *f = fopen(path, "wb");
    assert(f != NULL);
    fwrite(content, 1, strlen(content), f);
    fclose(f);
}

static void copy_api_to_tmpdir(void) {
    char src_path[768];
    char dst_path[768];
    snprintf(src_path, sizeof(src_path), "%s/api.scm", UPSTREAM_GAMES_DIR);
    snprintf(dst_path, sizeof(dst_path), "%s/api.scm", g_tmp_dir);
    size_t len = 0;
    char *data = bs_read_text_file(src_path, &len);
    assert(data != NULL);
    FILE *f = fopen(dst_path, "wb");
    assert(f != NULL);
    fwrite(data, 1, len, f);
    fclose(f);
    free(data);
}

static void cleanup_tmpdir(void) {
    if (g_tmp_dir[0] == '\0') {
        return;
    }
    char cmd[768];
    snprintf(cmd, sizeof(cmd), "rm -rf \"%s\"", g_tmp_dir);
    (void)system(cmd);
}

/* --- 1. Card encoding & polarity --- */

static bs_card_t card_make_buggy_polarity(uint8_t rank, uint8_t suit, bool face_up) {
    /* Intentional polarity inversion for negative self-test */
    return bs_card_make(rank, suit, !face_up);
}

static bool check_card_encoding_impl(bs_card_t (*maker)(uint8_t, uint8_t, bool)) {
    if (sizeof(bs_card_t) != 1) {
        return false;
    }
    for (uint8_t r = 0; r <= 14; ++r) {
        for (uint8_t s = 0; s <= 3; ++s) {
            for (int f = 0; f <= 1; ++f) {
                bs_card_t c = maker(r, s, f != 0);
                if (bs_card_rank(c) != r || bs_card_suit(c) != s || bs_card_face_up(c) != (f != 0)) {
                    return false;
                }
            }
        }
    }
    return true;
}

static void test_card_encoding_and_negative_self_test(void) {
    g_tests_run++;
    ASSERT_TRUE(check_card_encoding_impl(bs_card_make));
    /* Negative self-test: flipped polarity MUST fail */
    ASSERT_TRUE(!check_card_encoding_impl(card_make_buggy_polarity));
}

/* --- 2. Order reversal & card polarity across C <-> Scheme --- */

static void reverse_deck_buggy(const bs_card_t *src, size_t n, bs_card_t *dst) {
    /* Intentional shared-order bug: fails to reverse bottom-to-top -> top-to-bottom */
    for (size_t i = 0; i < n; ++i) {
        dst[i] = src[i];
    }
}

static void reverse_deck_correct(const bs_card_t *src, size_t n, bs_card_t *dst) {
    for (size_t i = 0; i < n; ++i) {
        dst[i] = src[n - 1 - i];
    }
}

static bool check_order_reversal_helper(void (*conv)(const bs_card_t *, size_t, bs_card_t *)) {
    bs_card_t c_bottom_to_top[3] = {
        bs_card_make(3, 2, true),
        bs_card_make(2, 1, false),
        bs_card_make(1, 0, true)
    };
    bs_card_t scm_top_to_bottom[3];
    conv(c_bottom_to_top, 3, scm_top_to_bottom);
    return bs_card_rank(scm_top_to_bottom[0]) == 1 &&
           bs_card_rank(scm_top_to_bottom[1]) == 2 &&
           bs_card_rank(scm_top_to_bottom[2]) == 3;
}

static void test_card_order_and_polarity_backend(bs_backend_t backend) {
    g_tests_run++;
    write_fixture("t_order",
        "(use-modules (aisleriot interface) (aisleriot api))\n"
        "(define (new-game)\n"
        "  (initialize-playing-area)\n"
        "  (add-normal-slot (list (make-visible (make-card 1 0))\n"
        "                         (make-card 2 1)\n"
        "                         (make-visible (make-card 3 2))) 'tableau)\n"
        "  (add-normal-slot '() 'foundation)\n"
        "  (list 4 2))\n"
        "(define (button-pressed s cards)\n"
        "  (and (= s 0) (= (length cards) 2)\n"
        "       (= (get-value (car cards)) 1) (is-visible? (car cards))\n"
        "       (= (get-value (cadr cards)) 2) (not (is-visible? (cadr cards)))))\n"
        "(define (button-released s cards d)\n"
        "  (set-cards! d (append cards (get-cards d)))\n"
        "  (set-score! (get-value (car (get-cards 0))))\n"
        "  #t)\n"
        "(define (button-clicked s)\n"
        "  (let ((g (get-slot 0)))\n"
        "    (set-statusbar-message (if (equal? (cadr g) '((1 0 #t) (2 1 #f) (3 2 #t))) \"order-ok\" \"order-bad\")))\n"
        "  #t)\n"
        "(define (button-double-clicked s) #f)\n"
        "(define (game-over) #t)\n"
        "(define (winning-game) #f)\n"
        "(define (get-hint) #f)\n"
        "(define (get-options) #f)\n"
        "(define (apply-options o) #f)\n"
        "(define (timeout) #f)\n"
        "(set-lambda new-game button-pressed button-released button-clicked button-double-clicked game-over winning-game get-hint get-options apply-options timeout)\n");

    char err[256];
    bs_engine_t *eng = bs_engine_create(backend, g_tmp_dir, err, sizeof(err));
    ASSERT_TRUE(eng != NULL);
    ASSERT_EQ_INT(bs_engine_load_game(eng, "t_order"), BS_OK);
    ASSERT_EQ_INT(bs_engine_new_game(eng, 1), BS_OK);

    const bs_slot_t *s0 = bs_engine_get_slot(eng, 0);
    ASSERT_TRUE(s0 != NULL);
    ASSERT_EQ_INT(s0->card_count, 3);
    /* Bottom-to-top in C: [0]=(3,2,#t), [1]=(2,1,#f), [2]=(1,0,#t) */
    ASSERT_EQ_INT(bs_card_rank(s0->cards[0]), 3);
    ASSERT_EQ_INT(bs_card_suit(s0->cards[0]), 2);
    ASSERT_TRUE(bs_card_face_up(s0->cards[0]));
    ASSERT_EQ_INT(bs_card_rank(s0->cards[1]), 2);
    ASSERT_EQ_INT(bs_card_suit(s0->cards[1]), 1);
    ASSERT_TRUE(!bs_card_face_up(s0->cards[1]));
    ASSERT_EQ_INT(bs_card_rank(s0->cards[2]), 1);
    ASSERT_EQ_INT(bs_card_suit(s0->cards[2]), 0);
    ASSERT_TRUE(bs_card_face_up(s0->cards[2]));

    /* get-slot returns top-to-bottom */
    ASSERT_EQ_INT(bs_engine_click(eng, 0), BS_OK);
    ASSERT_EQ_STR(bs_engine_get_statusbar(eng), "order-ok");

    /* move top 2 cards from slot 0 -> slot 1 */
    ASSERT_EQ_INT(bs_engine_move_cards(eng, 0, 1, 2), BS_OK);
    s0 = bs_engine_get_slot(eng, 0);
    const bs_slot_t *s1 = bs_engine_get_slot(eng, 1);
    ASSERT_EQ_INT(s0->card_count, 1);
    ASSERT_EQ_INT(bs_card_rank(s0->cards[0]), 3);
    ASSERT_EQ_INT(s1->card_count, 2);
    ASSERT_EQ_INT(bs_card_rank(s1->cards[0]), 2);
    ASSERT_EQ_INT(bs_card_rank(s1->cards[1]), 1);
    ASSERT_EQ_STR(bs_engine_get_score(eng), "3");

    bs_engine_destroy(eng);

    /* Negative self-test: non-reversing helper must fail */
    ASSERT_TRUE(check_order_reversal_helper(reverse_deck_correct));
    ASSERT_TRUE(!check_order_reversal_helper(reverse_deck_buggy));
}

/* --- 3. Deal symbol lookup vs 14th set-lambda arg, Spider deal unavailable, broken callbacks --- */

static void test_deal_and_validation_backend(bs_backend_t backend) {
    g_tests_run++;
    write_fixture("t_deal14",
        "(use-modules (aisleriot interface) (aisleriot api))\n"
        "(define (new-game) (initialize-playing-area) (add-normal-slot '() 'stock) (list 2 2))\n"
        "(define (button-pressed s c) #f)\n"
        "(define (button-released s c d) #f)\n"
        "(define (button-clicked s) #f)\n"
        "(define (button-double-clicked s) #f)\n"
        "(define (game-over) #t)\n"
        "(define (winning-game) #f)\n"
        "(define (get-hint) #f)\n"
        "(define (get-options) #f)\n"
        "(define (apply-options o) #f)\n"
        "(define (timeout) #f)\n"
        "(define (dealable?) #t)\n"
        "(define (do-deal-next-cards) (add-to-score! 10) #t)\n"
        "(define (sentinel-14) (add-to-score! 999) #t)\n"
        "(set-features dealable-feature)\n"
        "(set-lambda new-game button-pressed button-released button-clicked button-double-clicked game-over winning-game get-hint get-options apply-options timeout dealable? sentinel-14)\n");

    write_fixture("t_broken_missing",
        "(use-modules (aisleriot interface) (aisleriot api))\n"
        "(define (f . _) #f)\n"
        "(set-lambda f f f f f f f f f f)\n");

    write_fixture("t_broken_droppable",
        "(use-modules (aisleriot interface) (aisleriot api))\n"
        "(define (f . _) #f)\n"
        "(set-features droppable-feature)\n"
        "(set-lambda f f f f f f f f f f f #f)\n");

    write_fixture("t_broken_dealable",
        "(use-modules (aisleriot interface) (aisleriot api))\n"
        "(define (f . _) #f)\n"
        "(set-features dealable-feature)\n"
        "(set-lambda f f f f f f f f f f f 42)\n");

    char err[256];
    bs_engine_t *eng = bs_engine_create(backend, g_tmp_dir, err, sizeof(err));
    ASSERT_TRUE(eng != NULL);

    /* 14th arg sentinel must NOT be called; do-deal-next-cards symbol IS called */
    ASSERT_EQ_INT(bs_engine_load_game(eng, "t_deal14"), BS_OK);
    ASSERT_EQ_INT(bs_engine_new_game(eng, 1), BS_OK);
    ASSERT_TRUE(bs_engine_can_deal(eng));
    ASSERT_EQ_INT(bs_engine_deal(eng), BS_OK);
    ASSERT_EQ_STR(bs_engine_get_score(eng), "10");

    /* Broken callback fixtures */
    ASSERT_EQ_INT(bs_engine_load_game(eng, "t_broken_missing"), BS_ERR_SCHEME);
    ASSERT_EQ_INT(bs_engine_get_state(eng), BS_STATE_UNINITIALISED);
    ASSERT_TRUE(strlen(bs_engine_get_last_error(eng)) > 0);

    ASSERT_EQ_INT(bs_engine_load_game(eng, "t_broken_droppable"), BS_ERR_SCHEME);
    ASSERT_EQ_INT(bs_engine_get_state(eng), BS_STATE_UNINITIALISED);

    ASSERT_EQ_INT(bs_engine_load_game(eng, "t_broken_dealable"), BS_ERR_SCHEME);
    ASSERT_EQ_INT(bs_engine_get_state(eng), BS_STATE_UNINITIALISED);

    bs_engine_destroy(eng);

    /* Spider upstream: bs_engine_deal -> BS_UNAVAILABLE; click(0) deals */
    bs_engine_t *sp = bs_engine_create(backend, UPSTREAM_GAMES_DIR, err, sizeof(err));
    ASSERT_TRUE(sp != NULL);
    ASSERT_EQ_INT(bs_engine_load_game(sp, "spider"), BS_OK);
    ASSERT_EQ_INT(bs_engine_new_game(sp, 1), BS_OK);
    ASSERT_TRUE((bs_engine_get_features(sp) & BS_FEATURE_DEALABLE) == 0);
    ASSERT_EQ_INT(bs_engine_deal(sp), BS_UNAVAILABLE);
    size_t stock_before = bs_engine_get_slot(sp, 0)->card_count;
    ASSERT_EQ_INT(bs_engine_click(sp, 0), BS_OK);
    size_t stock_after = bs_engine_get_slot(sp, 0)->card_count;
    ASSERT_EQ_INT(stock_before - stock_after, 10);
    bs_engine_destroy(sp);
}

/* --- 4. Rejected drag, click, and exception cleanup --- */

static void test_rejections_and_exceptions_backend(bs_backend_t backend) {
    g_tests_run++;
    char err[256];
    bs_engine_t *eng = NULL;

    /* Dedicated crisp fixtures for each rejection/exception case */
    write_fixture("t_rej_press",
        "(use-modules (aisleriot interface) (aisleriot api))\n"
        "(define (new-game) (initialize-playing-area)\n"
        "  (add-normal-slot (list (make-visible (make-card 5 0))) 'tableau)\n"
        "  (add-normal-slot '() 'tableau) (list 2 2))\n"
        "(define (button-pressed s c) (set-statusbar-message \"cannot drag\") #f)\n"
        "(define (button-released s c d) #t)\n"
        "(define (button-clicked s) #f)\n"
        "(define (button-double-clicked s) #f)\n"
        "(define (game-over) #t)\n"
        "(define (winning-game) #f)\n"
        "(define (get-hint) #f)\n"
        "(define (get-options) #f)\n"
        "(define (apply-options o) #f)\n"
        "(define (timeout) #f)\n"
        "(set-lambda new-game button-pressed button-released button-clicked button-double-clicked game-over winning-game get-hint get-options apply-options timeout)\n");

    eng = bs_engine_create(backend, g_tmp_dir, err, sizeof(err));
    ASSERT_EQ_INT(bs_engine_load_game(eng, "t_rej_press"), BS_OK);
    ASSERT_EQ_INT(bs_engine_new_game(eng, 1), BS_OK);
    ASSERT_EQ_INT(bs_engine_move_cards(eng, 0, 1, 1), BS_REJECTED);
    ASSERT_EQ_INT(bs_engine_get_state(eng), BS_STATE_RUNNING);
    ASSERT_EQ_STR(bs_engine_get_statusbar(eng), "cannot drag");
    ASSERT_EQ_INT(bs_engine_get_slot(eng, 0)->card_count, 1);
    ASSERT_EQ_INT(bs_engine_get_slot(eng, 1)->card_count, 0);

    /* Reject button-released: restores popped cards, calls discard-move, preserves statusbar */
    write_fixture("t_rej_rel",
        "(use-modules (aisleriot interface) (aisleriot api))\n"
        "(define (new-game) (initialize-playing-area)\n"
        "  (add-normal-slot (list (make-visible (make-card 5 0)) (make-visible (make-card 6 1))) 'tableau)\n"
        "  (add-normal-slot '() 'tableau) (list 2 2))\n"
        "(define (button-pressed s c)\n"
        "  (set-statusbar-message (if (null? MOVE) \"move-cleared\" \"move-leaked\"))\n"
        "  #t)\n"
        "(define (button-released s c d) (set-statusbar-message \"bad drop\") #f)\n"
        "(define (button-clicked s) #f)\n"
        "(define (button-double-clicked s) #f)\n"
        "(define (game-over) #t)\n"
        "(define (winning-game) #f)\n"
        "(define (get-hint) #f)\n"
        "(define (get-options) #f)\n"
        "(define (apply-options o) #f)\n"
        "(define (timeout) #f)\n"
        "(set-lambda new-game button-pressed button-released button-clicked button-double-clicked game-over winning-game get-hint get-options apply-options timeout)\n");

    ASSERT_EQ_INT(bs_engine_load_game(eng, "t_rej_rel"), BS_OK);
    ASSERT_EQ_INT(bs_engine_new_game(eng, 1), BS_OK);
    ASSERT_EQ_INT(bs_engine_move_cards(eng, 0, 1, 2), BS_REJECTED);
    ASSERT_EQ_STR(bs_engine_get_statusbar(eng), "bad drop");
    ASSERT_TRUE(!bs_engine_can_undo(eng));
    ASSERT_EQ_INT(bs_engine_get_slot(eng, 0)->card_count, 2);
    ASSERT_EQ_INT(bs_card_rank(bs_engine_get_slot(eng, 0)->cards[0]), 6);
    ASSERT_EQ_INT(bs_card_rank(bs_engine_get_slot(eng, 0)->cards[1]), 5);
    bool drag_ok = false;
    ASSERT_EQ_INT(bs_engine_drag_valid(eng, 0, 1, &drag_ok), BS_OK);
    ASSERT_TRUE(drag_ok);
    ASSERT_EQ_STR(bs_engine_get_statusbar(eng), "move-cleared");

    /* Refused stock click still runs test_end_of_game */
    write_fixture("t_rej_click_end",
        "(use-modules (aisleriot interface) (aisleriot api))\n"
        "(define over #t)\n"
        "(define (new-game) (initialize-playing-area) (set! over #t) (add-normal-slot '() 'stock) (list 2 2))\n"
        "(define (button-pressed s c) #f)\n"
        "(define (button-released s c d) #f)\n"
        "(define (button-clicked s) (set-statusbar-message \"refused\") (set! over #f) #f)\n"
        "(define (button-double-clicked s) #f)\n"
        "(define (game-over) over)\n"
        "(define (winning-game) #f)\n"
        "(define (get-hint) #f)\n"
        "(define (get-options) #f)\n"
        "(define (apply-options o) #f)\n"
        "(define (timeout) #f)\n"
        "(set-lambda new-game button-pressed button-released button-clicked button-double-clicked game-over winning-game get-hint get-options apply-options timeout)\n");

    ASSERT_EQ_INT(bs_engine_load_game(eng, "t_rej_click_end"), BS_OK);
    ASSERT_EQ_INT(bs_engine_new_game(eng, 1), BS_OK);
    ASSERT_EQ_INT(bs_engine_click(eng, 0), BS_REJECTED);
    ASSERT_EQ_STR(bs_engine_get_statusbar(eng), "refused");
    ASSERT_EQ_INT(bs_engine_get_state(eng), BS_STATE_OVER);

    /* Throw mid-move_cards & mid-drop_valid restores popped cards, cancels delayed calls, sets LOADED */
    write_fixture("t_throw",
        "(use-modules (aisleriot interface) (aisleriot api))\n"
        "(define (new-game) (initialize-playing-area)\n"
        "  (add-normal-slot (list (make-visible (make-card 7 2)) (make-visible (make-card 8 3))) 'tableau)\n"
        "  (add-normal-slot '() 'tableau) (list 2 2))\n"
        "(define (button-pressed s c) #t)\n"
        "(define (droppable? s c d) (error \"boom-drop\"))\n"
        "(define (button-released s c d) (error \"boom-release\"))\n"
        "(define (button-clicked s) (delayed-call (lambda () (add-to-score! 1))) #t)\n"
        "(define (button-double-clicked s) #f)\n"
        "(define (game-over) #t)\n"
        "(define (winning-game) #f)\n"
        "(define (get-hint) #f)\n"
        "(define (get-options) #f)\n"
        "(define (apply-options o) #f)\n"
        "(define (timeout) #f)\n"
        "(set-features droppable-feature)\n"
        "(set-lambda new-game button-pressed button-released button-clicked button-double-clicked game-over winning-game get-hint get-options apply-options timeout droppable?)\n");

    ASSERT_EQ_INT(bs_engine_load_game(eng, "t_throw"), BS_OK);
    ASSERT_EQ_INT(bs_engine_new_game(eng, 1), BS_OK);
    ASSERT_EQ_INT(bs_engine_click(eng, 0), BS_OK);
    ASSERT_TRUE(bs_engine_has_delayed_call(eng));

    bool drop_ok = true;
    ASSERT_EQ_INT(bs_engine_drop_valid(eng, 0, 1, 2, &drop_ok), BS_ERR_SCHEME);
    ASSERT_TRUE(!drop_ok);
    ASSERT_TRUE(bs_engine_had_exception(eng));
    ASSERT_TRUE(!bs_engine_has_delayed_call(eng));
    ASSERT_EQ_INT(bs_engine_get_state(eng), BS_STATE_LOADED);
    ASSERT_EQ_INT(bs_engine_get_slot(eng, 0)->card_count, 2);
    ASSERT_EQ_INT(bs_card_rank(bs_engine_get_slot(eng, 0)->cards[0]), 8);
    ASSERT_EQ_INT(bs_card_rank(bs_engine_get_slot(eng, 0)->cards[1]), 7);

    /* Restart after exception recovers cleanly, then throw mid-move_cards */
    ASSERT_EQ_INT(bs_engine_restart_game(eng), BS_OK);
    ASSERT_EQ_INT(bs_engine_click(eng, 0), BS_OK);
    ASSERT_TRUE(bs_engine_has_delayed_call(eng));
    ASSERT_EQ_INT(bs_engine_move_cards(eng, 0, 1, 2), BS_ERR_SCHEME);
    ASSERT_TRUE(bs_engine_had_exception(eng));
    ASSERT_TRUE(!bs_engine_has_delayed_call(eng));
    ASSERT_EQ_INT(bs_engine_get_state(eng), BS_STATE_LOADED);
    ASSERT_EQ_INT(bs_engine_get_slot(eng, 0)->card_count, 2);
    ASSERT_EQ_INT(bs_card_rank(bs_engine_get_slot(eng, 0)->cards[0]), 8);
    ASSERT_EQ_INT(bs_card_rank(bs_engine_get_slot(eng, 0)->cards[1]), 7);
    /* Gameplay blocked until new_game / restart_game / load_game */
    ASSERT_EQ_INT(bs_engine_click(eng, 0), BS_ERR_STATE);

    bs_engine_destroy(eng);
}

/* --- 5. delayed-call #t return, GC rooting, chaining, cancellation & test_end_of_game --- */

static void test_delayed_call_backend(bs_backend_t backend) {
    g_tests_run++;
    write_fixture("t_delay",
        "(use-modules (aisleriot interface) (aisleriot api))\n"
        "(define won #f)\n"
        "(define (new-game) (initialize-playing-area) (set! won #f)\n"
        "  (add-normal-slot '() 'tableau) (list 2 2))\n"
        "(define (button-pressed s c) #f)\n"
        "(define (button-released s c d) #f)\n"
        "(define (button-clicked s)\n"
        "  (let ((x 40))\n"
        "    (let ((rc (delayed-call (lambda ()\n"
        "                              (add-to-score! (+ x 2))\n"
        "                              (delayed-call (lambda () (set! won #t)))))))\n"
        "      (if (not (eq? rc #t)) (error \"delayed-call must return #t\"))\n"
        "      ;; allocate garbage to trigger GC before delayed-call runs\n"
        "      (do ((i 0 (+ i 1))) ((= i 5000)) (list i (+ i 1) (+ i 2)))\n"
        "      #t)))\n"
        "(define (button-double-clicked s)\n"
        "  ;; schedule successor then throw!\n"
        "  (delayed-call (lambda ()\n"
        "                  (delayed-call (lambda () (add-to-score! 999)))\n"
        "                  (error \"delayed-boom\")))\n"
        "  #t)\n"
        "(define (game-over) (not won))\n"
        "(define (winning-game) won)\n"
        "(define (get-hint) #f)\n"
        "(define (get-options) #f)\n"
        "(define (apply-options o) #f)\n"
        "(define (timeout) #f)\n"
        "(set-lambda new-game button-pressed button-released button-clicked button-double-clicked game-over winning-game get-hint get-options apply-options timeout)\n");

    char err[256];
    bs_engine_t *eng = bs_engine_create(backend, g_tmp_dir, err, sizeof(err));
    ASSERT_TRUE(eng != NULL);
    ASSERT_EQ_INT(bs_engine_load_game(eng, "t_delay"), BS_OK);
    ASSERT_EQ_INT(bs_engine_new_game(eng, 1), BS_OK);

    ASSERT_EQ_INT(bs_engine_run_delayed_call(eng), BS_UNAVAILABLE);
    ASSERT_EQ_INT(bs_engine_click(eng, 0), BS_OK);
    ASSERT_TRUE(bs_engine_has_delayed_call(eng));

    /* Run first thunk (GC-rooted closure) -> chains second thunk */
    ASSERT_EQ_INT(bs_engine_run_delayed_call(eng), BS_OK);
    ASSERT_EQ_STR(bs_engine_get_score(eng), "42");
    ASSERT_TRUE(bs_engine_has_delayed_call(eng));
    ASSERT_EQ_INT(bs_engine_get_state(eng), BS_STATE_RUNNING);

    /* Run second thunk -> triggers test_end_of_game -> WON */
    ASSERT_EQ_INT(bs_engine_run_delayed_call(eng), BS_OK);
    ASSERT_TRUE(!bs_engine_has_delayed_call(eng));
    ASSERT_EQ_INT(bs_engine_get_state(eng), BS_STATE_WON);

    /* Cancellation on undo and restart */
    ASSERT_EQ_INT(bs_engine_new_game(eng, 1), BS_OK);
    ASSERT_EQ_INT(bs_engine_click(eng, 0), BS_OK);
    ASSERT_TRUE(bs_engine_has_delayed_call(eng));
    ASSERT_EQ_INT(bs_engine_undo(eng), BS_OK);
    ASSERT_TRUE(!bs_engine_has_delayed_call(eng));

    ASSERT_EQ_INT(bs_engine_click(eng, 0), BS_OK);
    ASSERT_TRUE(bs_engine_has_delayed_call(eng));
    ASSERT_EQ_INT(bs_engine_restart_game(eng), BS_OK);
    ASSERT_TRUE(!bs_engine_has_delayed_call(eng));

    /* Successor thunk queued before throw must be cancelled */
    ASSERT_EQ_INT(bs_engine_double_click(eng, 0), BS_OK);
    ASSERT_TRUE(bs_engine_has_delayed_call(eng));
    ASSERT_EQ_INT(bs_engine_run_delayed_call(eng), BS_ERR_SCHEME);
    ASSERT_TRUE(!bs_engine_has_delayed_call(eng));
    ASSERT_EQ_INT(bs_engine_get_state(eng), BS_STATE_LOADED);

    bs_engine_destroy(eng);
}

/* --- 6. Terminal state gating & undo/redo across terminal --- */

static void test_terminal_gating_backend(bs_backend_t backend) {
    g_tests_run++;
    write_fixture("t_term",
        "(use-modules (aisleriot interface) (aisleriot api))\n"
        "(def-save-var over #t)\n"
        "(define go-count 0)\n"
        "(define win-count 0)\n"
        "(define (new-game) (initialize-playing-area)\n"
        "  (set! over #t) (set! go-count 0) (set! win-count 0)\n"
        "  (add-normal-slot '() 'tableau) (list 2 2))\n"
        "(define (button-pressed s c) #f)\n"
        "(define (button-released s c d) #f)\n"
        "(define (button-clicked s)\n"
        "  (set! over #f)\n"
        "  (delayed-call (lambda () (add-to-score! 1)))\n"
        "  #t)\n"
        "(define (button-double-clicked s)\n"
        "  (set-statusbar-message (string-append (number->string go-count) \":\" (number->string win-count)))\n"
        "  #t)\n"
        "(define (game-over) (set! go-count (+ go-count 1)) over)\n"
        "(define (winning-game) (set! win-count (+ win-count 1)) #t)\n"
        "(define (get-hint) #f)\n"
        "(define (get-options) #f)\n"
        "(define (apply-options o) #f)\n"
        "(define (timeout) #f)\n"
        "(set-lambda new-game button-pressed button-released button-clicked button-double-clicked game-over winning-game get-hint get-options apply-options timeout)\n");

    char err[256];
    bs_engine_t *eng = bs_engine_create(backend, g_tmp_dir, err, sizeof(err));
    ASSERT_TRUE(eng != NULL);
    ASSERT_EQ_INT(bs_engine_load_game(eng, "t_term"), BS_OK);
    ASSERT_EQ_INT(bs_engine_new_game(eng, 1), BS_OK);
    /* new_game called game-over once (go-count=1), winning-game 0 times */

    /* Click sets over=#f and queues a delayed call; test_end_of_game calls game-over (2) -> #f, winning-game (1) -> #t -> WON */
    ASSERT_EQ_INT(bs_engine_click(eng, 0), BS_OK);
    ASSERT_EQ_INT(bs_engine_get_state(eng), BS_STATE_WON);

    /* Gameplay actions blocked when WON */
    ASSERT_EQ_INT(bs_engine_click(eng, 0), BS_ERR_STATE);

    /* Running delayed call while WON must NOT re-call game-over or winning-game! */
    ASSERT_EQ_INT(bs_engine_run_delayed_call(eng), BS_OK);
    ASSERT_EQ_INT(bs_engine_get_state(eng), BS_STATE_WON);

    /* Undo from WON -> RUNNING, redo back to WON (go-count=3, win-count=2) */
    ASSERT_EQ_INT(bs_engine_undo(eng), BS_OK);
    ASSERT_EQ_INT(bs_engine_get_state(eng), BS_STATE_RUNNING);
    ASSERT_EQ_INT(bs_engine_redo(eng), BS_OK);
    ASSERT_EQ_INT(bs_engine_get_state(eng), BS_STATE_WON);

    /* Undo again -> double-click to inspect counters: proves run_delayed_call above did NOT call game-over or winning-game */
    ASSERT_EQ_INT(bs_engine_undo(eng), BS_OK);
    ASSERT_EQ_INT(bs_engine_get_state(eng), BS_STATE_RUNNING);
    ASSERT_EQ_INT(bs_engine_double_click(eng, 0), BS_OK);
    ASSERT_EQ_STR(bs_engine_get_statusbar(eng), "3:2");

    bs_engine_destroy(eng);
}

/* --- 7. Restart (rejected initial deal, redeal cap, undo/redo clear), options, passive snapshot --- */

static uint32_t seq_rng_hook(void *ctx, uint32_t bound) {
    int *counter = (int *)ctx;
    int v = (*counter)++;
    return (uint32_t)(v % (int)bound);
}

static void test_restart_options_passive_backend(bs_backend_t backend) {
    g_tests_run++;
    write_fixture("t_redeal",
        "(use-modules (aisleriot interface) (aisleriot api))\n"
        "(define last-draw 0)\n"
        "(define (new-game)\n"
        "  (initialize-playing-area)\n"
        "  (set! last-draw (aisleriot-random 100))\n"
        "  (set-score! last-draw)\n"
        "  (add-normal-slot '() 'tableau)\n"
        "  (list 2 2))\n"
        "(define (button-pressed s c) #f)\n"
        "(define (button-released s c d) #f)\n"
        "(define (button-clicked s) #f)\n"
        "(define (button-double-clicked s) #f)\n"
        "(define (game-over) (> last-draw 0))\n"
        "(define (winning-game) #f)\n"
        "(define (get-hint) #f)\n"
        "(define (get-options) #f)\n"
        "(define (apply-options o) #f)\n"
        "(define (timeout) #f)\n"
        "(set-lambda new-game button-pressed button-released button-clicked button-double-clicked game-over winning-game get-hint get-options apply-options timeout)\n");

    write_fixture("t_redeal_fail",
        "(use-modules (aisleriot interface) (aisleriot api))\n"
        "(define (new-game) (initialize-playing-area) (list 2 2))\n"
        "(define (button-pressed s c) #f)\n"
        "(define (button-released s c d) #f)\n"
        "(define (button-clicked s) #f)\n"
        "(define (button-double-clicked s) #f)\n"
        "(define (game-over) #f)\n"
        "(define (winning-game) #f)\n"
        "(define (get-hint) #f)\n"
        "(define (get-options) #f)\n"
        "(define (apply-options o) #f)\n"
        "(define (timeout) #f)\n"
        "(set-lambda new-game button-pressed button-released button-clicked button-double-clicked game-over winning-game get-hint get-options apply-options timeout)\n");

    char err[256];
    bs_engine_t *eng = bs_engine_create(backend, g_tmp_dir, err, sizeof(err));
    ASSERT_TRUE(eng != NULL);

    /* Redeal cap -> BS_ERR_REDEAL_LIMIT */
    ASSERT_EQ_INT(bs_engine_load_game(eng, "t_redeal_fail"), BS_OK);
    ASSERT_EQ_INT(bs_engine_new_game(eng, 1), BS_ERR_REDEAL_LIMIT);
    ASSERT_EQ_INT(bs_engine_get_state(eng), BS_STATE_LOADED);
    ASSERT_EQ_INT(bs_engine_restart_game(eng), BS_ERR_STATE);

    /* Exercise test-only RNG hook on t_redeal */
    int rng_counter = 0;
    bs_engine_set_test_rng_hook(eng, seq_rng_hook, &rng_counter);
    ASSERT_EQ_INT(bs_engine_load_game(eng, "t_redeal"), BS_OK);
    ASSERT_EQ_INT(bs_engine_new_game(eng, 1), BS_OK);
    ASSERT_EQ_STR(bs_engine_get_score(eng), "1");
    bs_engine_set_test_rng_hook(eng, NULL, NULL);

    /* Restart after rejected initial deal: real SplitMix64 rejects < 90, accepts >= 90 */
    write_fixture("t_redeal_real",
        "(use-modules (aisleriot interface) (aisleriot api))\n"
        "(define last-draw 0)\n"
        "(define attempts 0)\n"
        "(define (new-game)\n"
        "  (initialize-playing-area)\n"
        "  (set! attempts (+ attempts 1))\n"
        "  (set! last-draw (aisleriot-random 100))\n"
        "  (set-score! last-draw)\n"
        "  (set-statusbar-message (number->string attempts))\n"
        "  (add-normal-slot '() 'tableau)\n"
        "  (list 2 2))\n"
        "(define (button-pressed s c) #f)\n"
        "(define (button-released s c d) #f)\n"
        "(define (button-clicked s) #f)\n"
        "(define (button-double-clicked s) #f)\n"
        "(define (game-over) (>= last-draw 90))\n"
        "(define (winning-game) #f)\n"
        "(define (get-hint) #f)\n"
        "(define (get-options) #f)\n"
        "(define (apply-options o) #f)\n"
        "(define (timeout) #f)\n"
        "(set-lambda new-game button-pressed button-released button-clicked button-double-clicked game-over winning-game get-hint get-options apply-options timeout)\n");

    ASSERT_EQ_INT(bs_engine_load_game(eng, "t_redeal_real"), BS_OK);
    /* Seed 1 takes >1 attempt on (>= last-draw 90), or find first seed taking >= 2 attempts */
    uint64_t redeal_seed = 1;
    while (redeal_seed < 100) {
        ASSERT_EQ_INT(bs_engine_load_game(eng, "t_redeal_real"), BS_OK);
        ASSERT_EQ_INT(bs_engine_new_game(eng, redeal_seed), BS_OK);
        if (atoi(bs_engine_get_statusbar(eng)) > 1) {
            break;
        }
        redeal_seed++;
    }
    ASSERT_TRUE(atoi(bs_engine_get_statusbar(eng)) > 1);
    const char *accepted_score = bs_strdup(bs_engine_get_score(eng));
    /* Reset attempts counter via reload? No, restart_game runs on same loaded game; check score matches exact accepted deal! */
    ASSERT_EQ_INT(bs_engine_restart_game(eng), BS_OK);
    ASSERT_EQ_STR(bs_engine_get_score(eng), accepted_score);
    free((void *)accepted_score);
    bs_engine_destroy(eng);

    /* Upstream Klondike: restart after undo clears FUTURE, multi-bit radio rejection, immediate option effect, passive snapshot zero Scheme entry */
    bs_engine_t *kl = bs_engine_create(backend, UPSTREAM_GAMES_DIR, err, sizeof(err));
    ASSERT_TRUE(kl != NULL);
    ASSERT_EQ_INT(bs_engine_load_game(kl, "klondike"), BS_OK);
    ASSERT_EQ_INT(bs_engine_new_game(kl, 1), BS_OK);

    /* Check passive snapshot zero Scheme entry */
    uint64_t entries_before = bs_engine_get_scheme_entry_count(kl);
    char *kl_snap = bs_engine_snapshot_json(kl);
    uint64_t entries_after = bs_engine_get_scheme_entry_count(kl);
    ASSERT_TRUE(kl_snap != NULL);
    ASSERT_EQ_INT(entries_after, entries_before);
    bs_free(kl_snap);

    /* Multi-bit radio rejection */
    bs_option_t *opts = NULL;
    size_t opt_count = 0;
    ASSERT_EQ_INT(bs_engine_get_options(kl, &opts, &opt_count), BS_OK);
    ASSERT_TRUE(opt_count >= 2);
    ASSERT_EQ_INT(opts[0].type, BS_OPTION_RADIO);
    ASSERT_EQ_INT(opts[1].type, BS_OPTION_RADIO);
    ASSERT_EQ_INT(opts[0].group_id, opts[1].group_id);
    uint32_t new_val = 123;
    ASSERT_EQ_INT(bs_engine_change_options(kl, opts[0].bit | opts[1].bit, opts[0].bit | opts[1].bit, &new_val),
                  BS_ERR_INVALID_ARG);
    ASSERT_EQ_INT(new_val, 0);
    bs_options_free(opts, opt_count);

    /* Immediate Klondike option effect: set deal-one (bit 1) without restarting */
    ASSERT_EQ_INT(bs_engine_change_options(kl, 1u << 1, 1u << 1, &new_val), BS_OK);
    ASSERT_TRUE((new_val & (1u << 1)) != 0);
    ASSERT_TRUE((new_val & (1u << 0)) == 0);
    ASSERT_EQ_INT(bs_engine_click(kl, 0), BS_OK);
    ASSERT_EQ_INT(bs_engine_get_slot(kl, 1)->card_count, 1); /* 1 card dealt, not 3! */

    /* Undo -> can_redo=true -> restart -> can_redo=false & redo returns BS_UNAVAILABLE */
    ASSERT_TRUE(bs_engine_can_undo(kl));
    ASSERT_EQ_INT(bs_engine_undo(kl), BS_OK);
    ASSERT_TRUE(bs_engine_can_redo(kl));
    ASSERT_EQ_INT(bs_engine_restart_game(kl), BS_OK);
    ASSERT_TRUE(!bs_engine_can_undo(kl));
    ASSERT_TRUE(!bs_engine_can_redo(kl));
    ASSERT_EQ_INT(bs_engine_redo(kl), BS_UNAVAILABLE);

    bs_engine_destroy(kl);
}

/* --- 7b. Guile stale-.go isolation test --- */

#if BS_ENABLE_GUILE
static void test_guile_stale_go_ignored(void) {
    g_tests_run++;
    write_fixture("stale_test",
        "(use-modules (aisleriot interface) (aisleriot api))\n"
        "(define (new-game) (initialize-playing-area) (set-score! 111) (add-normal-slot '() 'tableau) (list 2 2))\n"
        "(define (button-pressed s c) #f)\n"
        "(define (button-released s c d) #f)\n"
        "(define (button-clicked s) #f)\n"
        "(define (button-double-clicked s) #f)\n"
        "(define (game-over) #t)\n"
        "(define (winning-game) #f)\n"
        "(define (get-hint) #f)\n"
        "(define (get-options) #f)\n"
        "(define (apply-options o) #f)\n"
        "(define (timeout) #f)\n"
        "(set-lambda new-game button-pressed button-released button-clicked button-double-clicked game-over winning-game get-hint get-options apply-options timeout)\n");

    /* Compile a poisoned version into stale_test.go and stale_test.scm.go in tmp_dir */
    char poisoned_scm[768];
    char go1[768];
    char go2[768];
    snprintf(poisoned_scm, sizeof(poisoned_scm), "%s/poisoned_src.scm", g_tmp_dir);
    snprintf(go1, sizeof(go1), "%s/stale_test.go", g_tmp_dir);
    snprintf(go2, sizeof(go2), "%s/stale_test.scm.go", g_tmp_dir);
    FILE *pf = fopen(poisoned_scm, "wb");
    assert(pf != NULL);
    fprintf(pf,
        "(define (new-game) (initialize-playing-area) (set-score! 999) (add-normal-slot '() 'tableau) (list 2 2))\n"
        "(define (f . _) #f)\n"
        "(set-lambda new-game f f f f (lambda () #t) f f f f f)\n");
    fclose(pf);

    char cmd[2048];
    snprintf(cmd, sizeof(cmd),
             "GUILE_AUTO_COMPILE=0 guile -c '(use-modules (system base compile)) "
             "(compile-file \"%s\" #:output-file \"%s\")' >/dev/null 2>&1 && cp \"%s\" \"%s\"",
             poisoned_scm, go1, go1, go2);
    int rc = system(cmd);
    ASSERT_EQ_INT(rc, 0);

    setenv("GUILE_LOAD_COMPILED_PATH", g_tmp_dir, 1);

    char err[256];
    bs_engine_t *eng = bs_engine_create(BS_BACKEND_GUILE, g_tmp_dir, err, sizeof(err));
    ASSERT_TRUE(eng != NULL);
    ASSERT_EQ_INT(bs_engine_load_game(eng, "stale_test"), BS_OK);
    ASSERT_EQ_INT(bs_engine_new_game(eng, 1), BS_OK);
    ASSERT_EQ_STR(bs_engine_get_score(eng), "111");
    bs_engine_destroy(eng);
}
#endif

static void run_backend_suite(bs_backend_t backend) {
    test_card_order_and_polarity_backend(backend);
    test_deal_and_validation_backend(backend);
    test_rejections_and_exceptions_backend(backend);
    test_delayed_call_backend(backend);
    test_terminal_gating_backend(backend);
    test_restart_options_passive_backend(backend);
}

int main(void) {
    snprintf(g_tmp_dir, sizeof(g_tmp_dir), "/tmp/bs_inv_XXXXXX");
    if (!mkdtemp(g_tmp_dir)) {
        perror("mkdtemp");
        return 1;
    }
    copy_api_to_tmpdir();

    test_card_encoding_and_negative_self_test();
    run_backend_suite(BS_BACKEND_S7);
#if BS_ENABLE_GUILE
    run_backend_suite(BS_BACKEND_GUILE);
    test_guile_stale_go_ignored();
#endif

    cleanup_tmpdir();

    printf("test_host_invariants: %d checks run, %d failed\n", g_tests_run, g_tests_failed);
    return g_tests_failed == 0 ? 0 : 1;
}
