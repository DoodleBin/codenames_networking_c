#if !defined(UI_H)
#define UI_H
#include <stdbool.h>

#include "game.h"

/**
 * The type of a callback function run by the user interface every time there is
 * a new message provided in the input pane. The parameter points to memory that
 * will be reused after the callback returns, so if you need to retain the
 * string after the callback you must copy it.
 */
typedef void (*input_callback_t)(const char*);

/**
 * Initializes ncurses, terminal settings, and board colors.
 *
 * \param callback Callback function invoked when new user input is submitted.
 */
void ui_init(input_callback_t callback);

/**
 * Updates the input line with the current draft text and cursor position.
 *
 * \param draft Current text typed by the user, or NULL/empty for a blank line.
 */
void ui_set_input(const char* draft);

/**
 * Displays a chat or status message in the chat pane (or stdout if inactive).
 *
 * \param username Sender or label shown before the colon.
 * \param message  Message text to display.
 */
void ui_display(const char* username, const char* message);

/**
 * Stops the UI, frees ncurses windows, and restores normal terminal mode.
 */
void ui_exit(void);

/**
 * Draws the Codenames board, turn/clue header, and 5x5 tile grid in board_win.
 *
 * \param game        Pointer to the current game state, or NULL if unavailable.
 * \param isSpymaster True if rendering the spymaster view, false for guesser view.
 * \param active_team  Name of the active team, or NULL if unset.
 * \param clue        Current clue string, or NULL if no clue is active.
 */
void ui_draw_board(const Game* game, bool isSpymaster, const char* active_team, const char* clue);

#endif
