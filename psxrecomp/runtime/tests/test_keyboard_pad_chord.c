#include "psx_keybinds.h"
#include "host_keymap.h"

#include <stdint.h>
#include <stdio.h>
#include <string.h>
#ifdef _WIN32
#include <direct.h>
#else
#include <sys/stat.h>
#include <unistd.h>
#endif

static int failures;

static void expect_word(const char *label, uint16_t expected, uint16_t actual) {
    if (expected == actual) return;
    fprintf(stderr, "FAIL %s: expected=0x%04X actual=0x%04X\n",
            label, (unsigned)expected, (unsigned)actual);
    failures++;
}

static void expect_scancode(const char *label, SDL_Scancode expected,
                            SDL_Scancode actual) {
    if (expected == actual) return;
    fprintf(stderr, "FAIL %s: expected=%d actual=%d\n",
            label, (int)expected, (int)actual);
    failures++;
}

int main(int argc, char **argv) {
    uint8_t keys[SDL_NUM_SCANCODES];
    memset(keys, 0, sizeof(keys));

    /* With an argument, exercise the same keybinds.ini the runtime loads. */
    if (argc > 1) psx_keybinds_init(argv[1]);

    expect_scancode("start binding", SDL_SCANCODE_RETURN,
                    psx_keybinds_get_button(1, PSX_KB_START));
    expect_scancode("select binding", SDL_SCANCODE_RSHIFT,
                    psx_keybinds_get_button(1, PSX_KB_SELECT));

    expect_word("released", 0xFFFFu, psx_keybinds_pad_word(keys, 1));
    /* Each default key asserts exactly one pad bit, even with dual sticks. */
    static const SDL_Scancode defaults[16] = {
        SDL_SCANCODE_RSHIFT, SDL_SCANCODE_V, SDL_SCANCODE_T, SDL_SCANCODE_RETURN,
        SDL_SCANCODE_W, SDL_SCANCODE_RIGHT, SDL_SCANCODE_S, SDL_SCANCODE_LEFT,
        SDL_SCANCODE_UP, SDL_SCANCODE_DOWN, SDL_SCANCODE_A, SDL_SCANCODE_D,
        SDL_SCANCODE_Q, SDL_SCANCODE_E, SDL_SCANCODE_SPACE, SDL_SCANCODE_LSHIFT
    };
    for (int bit = 0; bit < 16; ++bit) {
        keys[defaults[bit]] = 1;
        for (int dual = 0; dual <= 1; ++dual)
            expect_word("single keyboard action", (uint16_t)~(1u << bit),
                        psx_keybinds_pad_word_ex(keys, 1, dual, 0));
        keys[defaults[bit]] = 0;
    }
    {
        PsxPlayerBinds temporary = {0};
        temporary.up = temporary.ls_up = SDL_SCANCODE_W;
        temporary.circle = SDL_SCANCODE_SPACE;
        expect_word("install temporary profile", 1,
                    (uint16_t)psx_keybinds_set_session_player(1, &temporary));
        keys[SDL_SCANCODE_W] = 1;
        expect_word("W moves without R1", 0xFFEFu,
                    psx_keybinds_pad_word(keys, 1));
        uint8_t axes[4] = {128,128,128,128};
        psx_keybinds_sticks(keys, 1, axes);
        expect_word("W analog forward", 0, axes[1]);
        expect_scancode("user R1 binding preserved", SDL_SCANCODE_D,
                        psx_keybinds_get_button(1, PSX_KB_R1));
        keys[SDL_SCANCODE_W] = 0; keys[SDL_SCANCODE_SPACE] = 1;
        expect_word("Space jumps with Circle", 0xDFFFu, psx_keybinds_pad_word(keys, 1));
        psx_keybinds_clear_session_players();
        keys[SDL_SCANCODE_SPACE] = 0; keys[SDL_SCANCODE_W] = 1;
        expect_word("clear restores W forward", 0xFFEFu, psx_keybinds_pad_word(keys, 1));
        keys[SDL_SCANCODE_W] = 0;
    }

    keys[SDL_SCANCODE_RSHIFT] = 1;
    expect_word("select held", 0xFFFEu, psx_keybinds_pad_word(keys, 1));

    keys[SDL_SCANCODE_RETURN] = 1;
    expect_word("select+start first poll", 0xFFF6u,
                psx_keybinds_pad_word(keys, 1));
    expect_word("select+start consecutive poll", 0xFFF6u,
                psx_keybinds_pad_word(keys, 1));

    keys[SDL_SCANCODE_RETURN] = 0;
    expect_word("start released, select remains", 0xFFFEu,
                psx_keybinds_pad_word(keys, 1));
    keys[SDL_SCANCODE_RETURN] = 1;
    expect_word("start re-pressed with select held", 0xFFF6u,
                psx_keybinds_pad_word(keys, 1));

    /* Captured Escape must be swallowed before folding; a primary/alternate
     * binding and a simultaneously held controller action are independent. */
    memset(keys, 0, sizeof(keys));
    /* Rebinding intentionally moves a key from its previous input. The INI
     * loader permits shared sources, so construct this fixture through it. */
    {
#ifdef _WIN32
        if (_mkdir("keyboard_pad_chord_fixture.v1") != 0) return 1;
#else
        if (mkdir("keyboard_pad_chord_fixture.v1", 0755) != 0) return 1;
#endif
        /* A real extensionless executable is a file, including on Windows.
         * Its first launch must write beside it, then load the same settings. */
        FILE *exe = fopen("keyboard_pad_chord_fixture.v1/fixture", "wb");
        if (!exe) return 1;
        fclose(exe);
        psx_keybinds_init("keyboard_pad_chord_fixture.v1/fixture");
        FILE *defaults = fopen("keyboard_pad_chord_fixture.v1/keybinds.ini", "rb");
        expect_word("extensionless executable creates adjacent INI", 1,
                    defaults != NULL);
        if (defaults) fclose(defaults);

        FILE *config = fopen("keyboard_pad_chord_fixture.v1/keybinds.ini", "wb");
        if (!config) return 1;
        fputs("[player1]\nup = W\nr1 = Q\ncross = Escape\ncircle = S, Escape\n"
              "[player2]\ncross = Escape\n", config);
        fclose(config);
        psx_keybinds_init("keyboard_pad_chord_fixture.v1/fixture");
        keys[SDL_SCANCODE_W] = 1;
        expect_word("extensionless executable loads W as Up", 0xFFEFu,
                    psx_keybinds_pad_word(keys, 1));
        keys[SDL_SCANCODE_W] = 0;

        const char *paths[] = {
            "keyboard_pad_chord_fixture.v1/fixture.exe",
            "keyboard_pad_chord_fixture.v1",
            "keyboard_pad_chord_fixture.v1/"
        };
        for (unsigned i = 0; i < sizeof(paths) / sizeof(paths[0]); ++i) {
            psx_keybinds_reset_player(1);
            psx_keybinds_init(paths[i]);
            expect_scancode(paths[i], SDL_SCANCODE_W,
                            psx_keybinds_get_button(1, PSX_KB_UP));
        }
        psx_keybinds_init("keyboard_pad_chord_fixture.v1/fixture");
        psx_keybinds_set_button(1, PSX_KB_UP, SDL_SCANCODE_V);
        psx_keybinds_save();
        psx_keybinds_reset_player(1);
        psx_keybinds_init("keyboard_pad_chord_fixture.v1/fixture");
        expect_scancode("extensionless executable saves and reloads", SDL_SCANCODE_V,
                        psx_keybinds_get_button(1, PSX_KB_UP));
        remove("keyboard_pad_chord_fixture.v1/fixture");
        remove("keyboard_pad_chord_fixture.v1/keybinds.ini");
#ifdef _WIN32
        _rmdir("keyboard_pad_chord_fixture.v1");
#else
        rmdir("keyboard_pad_chord_fixture.v1");
#endif
        expect_scancode("shared INI primary Escape", SDL_SCANCODE_ESCAPE,
                        psx_keybinds_get_button(1, PSX_KB_CROSS));
        expect_scancode("shared INI alternate Escape", SDL_SCANCODE_ESCAPE,
                        psx_keybinds_get_button_alt(1, PSX_KB_CIRCLE));
    }
    {
        FILE *config = fopen("keyboard_consumed_host_test.ini", "wb");
        if (!config) return 1;
        fputs("[KeyMap]\nTurbo = Escape\n", config);
        fclose(config);
        host_keymap_load("keyboard_consumed_host_test.ini");
        remove("keyboard_consumed_host_test.ini");
    }
    keys[SDL_SCANCODE_ESCAPE] = 1;
    expect_word("configured Turbo=Escape is normally live", 1,
                (uint16_t)host_keymap_down(HOST_KEYMAP_TURBO, keys, 0));
    psx_keybinds_suppress_control(1, SDL_SCANCODE_ESCAPE);
    expect_word("Escape primary and alternate consumed", 0xFFFFu,
                psx_keybinds_pad_word(keys, 1));
    expect_word("held Escape remains consumed", 0xFFFFu,
                psx_keybinds_pad_word(keys, 1));
    for (int poll = 0; poll < 3; ++poll) {
        uint8_t host_keys[SDL_NUM_SCANCODES];
        psx_keybinds_host_keys(keys, host_keys);
        expect_word("captured Escape does not activate polled Turbo", 0,
                    (uint16_t)host_keymap_down(HOST_KEYMAP_TURBO, host_keys, 0));
        expect_word("host filter preserves physical SDL state", 1, keys[SDL_SCANCODE_ESCAPE]);
        expect_word("simultaneous P2 Escape action stays live", 0xBFFFu,
                    psx_keybinds_pad_word(keys, 2));
    }
    expect_word("controller Cross preserved through source merge", 0xBFFFu,
                (uint16_t)(0xBFFFu & psx_keybinds_pad_word(keys, 1)));
    keys[SDL_SCANCODE_ESCAPE] = 0;
    expect_word("release clears source suppression", 0xFFFFu,
                psx_keybinds_pad_word(keys, 1));
    {
        uint8_t host_keys[SDL_NUM_SCANCODES];
        psx_keybinds_host_keys(keys, host_keys);
        expect_word("released Escape is not Turbo", 0,
                    (uint16_t)host_keymap_down(HOST_KEYMAP_TURBO, host_keys, 0));
    }
    keys[SDL_SCANCODE_ESCAPE] = 1;
    expect_word("fresh Escape press is native", 0x9FFFu,
                psx_keybinds_pad_word(keys, 1));
    {
        uint8_t host_keys[SDL_NUM_SCANCODES];
        psx_keybinds_host_keys(keys, host_keys);
        expect_word("fresh post-release native Escape activates Turbo", 1,
                    (uint16_t)host_keymap_down(HOST_KEYMAP_TURBO, host_keys, 0));
    }
    psx_keybinds_suppress_control(1, PSXKB_MOUSE_SC(SDL_BUTTON_LEFT));
    expect_word("mouse suppression is P1 only", 0,
                (uint16_t)psx_keybinds_control_suppressed(2, PSXKB_MOUSE_SC(SDL_BUTTON_LEFT)));
    psx_keybinds_release_control(1, PSXKB_MOUSE_SC(SDL_BUTTON_LEFT));

    /* Dual-stick button mode (psx_keybinds_pad_word_ex): keyboard L-stick and
     * R-stick bindings must map to the same digital PSX buttons as gamepads. */
    memset(keys, 0, sizeof(keys));
    psx_keybinds_reset_player(1);
    psx_keybinds_set_button(1, PSX_KB_UP, SDL_SCANCODE_I);
    psx_keybinds_set_button(1, PSX_KB_DOWN, SDL_SCANCODE_K);
    psx_keybinds_set_button(1, PSX_KB_LEFT, SDL_SCANCODE_J);
    psx_keybinds_set_button(1, PSX_KB_RIGHT, SDL_SCANCODE_L);
    psx_keybinds_set_button(1, PSX_KB_L1, SDL_SCANCODE_Q);
    psx_keybinds_set_button(1, PSX_KB_R1, SDL_SCANCODE_E);
    psx_keybinds_set_button(1, PSX_KB_L2, SDL_SCANCODE_1);
    psx_keybinds_set_button(1, PSX_KB_R2, SDL_SCANCODE_2);
    psx_keybinds_set_button(1, PSX_KB_LS_UP, SDL_SCANCODE_W);
    psx_keybinds_set_button(1, PSX_KB_LS_DOWN, SDL_SCANCODE_S);
    psx_keybinds_set_button(1, PSX_KB_LS_LEFT, SDL_SCANCODE_A);
    psx_keybinds_set_button(1, PSX_KB_LS_RIGHT, SDL_SCANCODE_D);
    psx_keybinds_set_button(1, PSX_KB_RS_UP, SDL_SCANCODE_UP);
    psx_keybinds_set_button(1, PSX_KB_RS_DOWN, SDL_SCANCODE_DOWN);
    psx_keybinds_set_button(1, PSX_KB_RS_LEFT, SDL_SCANCODE_LEFT);
    psx_keybinds_set_button(1, PSX_KB_RS_RIGHT, SDL_SCANCODE_RIGHT);
    psx_keybinds_set_button_alt(1, PSX_KB_RS_LEFT, SDL_SCANCODE_U);

    {
        const struct {
            const char *name;
            SDL_Scancode sc;
            uint16_t dual_word;
        } stick_cases[] = {
            { "dual ls_up -> Up",       SDL_SCANCODE_W,     (uint16_t)~(1u << 4)  },
            { "dual ls_down -> Down",   SDL_SCANCODE_S,     (uint16_t)~(1u << 6)  },
            { "dual ls_left -> L1",     SDL_SCANCODE_A,     (uint16_t)~(1u << 10) },
            { "dual ls_right -> R1",    SDL_SCANCODE_D,     (uint16_t)~(1u << 11) },
            { "dual rs_up -> L2",       SDL_SCANCODE_UP,    (uint16_t)~(1u << 8)  },
            { "dual rs_down -> R2",     SDL_SCANCODE_DOWN,  (uint16_t)~(1u << 9)  },
            { "dual rs_left -> Left",   SDL_SCANCODE_LEFT,  (uint16_t)~(1u << 7)  },
            { "dual rs_left alt -> Left", SDL_SCANCODE_U,   (uint16_t)~(1u << 7)  },
            { "dual rs_right -> Right", SDL_SCANCODE_RIGHT, (uint16_t)~(1u << 5)  },
        };
        for (unsigned i = 0; i < sizeof(stick_cases) / sizeof(stick_cases[0]); ++i) {
            keys[stick_cases[i].sc] = 1;
            expect_word("stick ignored without dual_analog", 0xFFFFu,
                        psx_keybinds_pad_word_ex(keys, 1, 0, 0));
            expect_word("stick ignored with duplicate_face alone", 0xFFFFu,
                        psx_keybinds_pad_word_ex(keys, 1, 0, 1));
            expect_word(stick_cases[i].name, stick_cases[i].dual_word,
                        psx_keybinds_pad_word_ex(keys, 1, 1, 0));
            expect_word(stick_cases[i].name, stick_cases[i].dual_word,
                        psx_keybinds_pad_word_ex(keys, 1, 1, 1));
            keys[stick_cases[i].sc] = 0;
        }
    }

    /* Simultaneous opposing R-stick vertical keys assert L2+R2 together. */
    keys[SDL_SCANCODE_UP] = 1;
    keys[SDL_SCANCODE_DOWN] = 1;
    expect_word("dual rs_up+rs_down -> L2+R2", (uint16_t)~((1u << 8) | (1u << 9)),
                psx_keybinds_pad_word_ex(keys, 1, 1, 0));
    keys[SDL_SCANCODE_UP] = 0;
    keys[SDL_SCANCODE_DOWN] = 0;

    /* Shoulders keep their own bits unless duplicate_face is active with dual_analog. */
    {
        const struct {
            const char *name;
            SDL_Scancode sc;
            uint16_t normal_word;
            uint16_t dup_word;
        } shoulder_cases[] = {
            { "l1", SDL_SCANCODE_Q, (uint16_t)~(1u << 10), (uint16_t)~(1u << 12) },
            { "r1", SDL_SCANCODE_E, (uint16_t)~(1u << 11), (uint16_t)~(1u << 14) },
            { "l2", SDL_SCANCODE_1, (uint16_t)~(1u << 8),  (uint16_t)~(1u << 13) },
            { "r2", SDL_SCANCODE_2, (uint16_t)~(1u << 9),  (uint16_t)~(1u << 15) },
        };
        for (unsigned i = 0; i < sizeof(shoulder_cases) / sizeof(shoulder_cases[0]); ++i) {
            keys[shoulder_cases[i].sc] = 1;
            expect_word(shoulder_cases[i].name, shoulder_cases[i].normal_word,
                        psx_keybinds_pad_word_ex(keys, 1, 0, 1));
            expect_word(shoulder_cases[i].name, shoulder_cases[i].normal_word,
                        psx_keybinds_pad_word_ex(keys, 1, 1, 0));
            expect_word(shoulder_cases[i].name, shoulder_cases[i].dup_word,
                        psx_keybinds_pad_word_ex(keys, 1, 1, 1));
            keys[shoulder_cases[i].sc] = 0;
        }
    }

    /* Source suppression also suppresses dual-stick bindings until release. */
    keys[SDL_SCANCODE_W] = 1;
    psx_keybinds_suppress_control(1, SDL_SCANCODE_W);
    expect_word("suppressed ls_up ignored in dual_analog", 0xFFFFu,
                psx_keybinds_pad_word_ex(keys, 1, 1, 0));
    keys[SDL_SCANCODE_W] = 0;
    expect_word("release clears dual_analog suppression", 0xFFFFu,
                psx_keybinds_pad_word_ex(keys, 1, 1, 0));
    keys[SDL_SCANCODE_W] = 1;
    expect_word("fresh ls_up works after release", (uint16_t)~(1u << 4),
                psx_keybinds_pad_word_ex(keys, 1, 1, 0));
    keys[SDL_SCANCODE_W] = 0;

    if (failures) {
        fprintf(stderr, "keyboard pad chord: %d failure(s)\n", failures);
        return 1;
    }
    fprintf(stderr, "keyboard pad chord: passed\n");
    return 0;
}
