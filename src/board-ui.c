#include "board-ui.h"

#include <ncurses.h>
#include <pthread.h>
#include <stdbool.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>

// Box and border drawing uses ncurses ACS_* line/corner characters
// http://tldp.org/HOWTO/NCURSES-Programming-HOWTO/

// The height of the input field in the user interface
#define INPUT_HEIGHT 3

// The timeout for input
#define INPUT_TIMEOUT_MS 10

#define PAIR_RED 1
#define PAIR_BLUE 2
#define PAIR_NEUTRAL 3
#define PAIR_ASSASSIN 4

// Windows for the three panes
static WINDOW* board_win = NULL;
static WINDOW* chat_win = NULL;
static WINDOW* input_win = NULL;
static int chat_row = 1;
static bool are_colors_ready = false;

// A lock to protect the entire UI
pthread_mutexattr_t ui_lock_attr;
pthread_mutex_t ui_lock;

// The callback function to run on new input
static input_callback_t input_callback;

// When true, the UI should continue running
bool ui_running = false;

/**
 * Helper function to initialize ncurses color pairs for the board.
 */
static void init_board_colors(void) {
  if (are_colors_ready || !has_colors()) {
    return;
  }
  start_color();
  use_default_colors();
  init_pair(PAIR_RED, COLOR_RED, -1);
  init_pair(PAIR_BLUE, COLOR_BLUE, -1);
  init_pair(PAIR_NEUTRAL, COLOR_WHITE, -1);
  init_pair(PAIR_ASSASSIN, COLOR_BLACK, COLOR_RED);
  are_colors_ready = true;
}

/**
 * Helper function to pick the color pair for a tile identity.
 *
 * \param identity The identity of the tile (RED, BLUE, NEUTRAL, or ASSASSIN)
 *
 * \return The ncurses color pair constant for that tile identity.
 */
static int pick_tile_color(TileIdentity identity) {
  if (identity == RED) {
    return PAIR_RED;
  } else if (identity == BLUE) {
    return PAIR_BLUE;
  } else if (identity == ASSASSIN) {
    return PAIR_ASSASSIN;
  } else {
    return PAIR_NEUTRAL;
  }
}

/**
 * Helper function to pick the single-character tag for a tile identity.
 *
 * \param identity The identity of the tile (RED, BLUE, NEUTRAL, or ASSASSIN)
 *
 * \return 'R', 'B', 'A', or 'N' corresponding to the tile identity.
 */
static char pick_tile_tag(TileIdentity identity) {
  if (identity == RED) {
    return 'R';
  } else if (identity == BLUE) {
    return 'B';
  } else if (identity == ASSASSIN) {
    return 'A';
  } else {
    return 'N';
  }
}

/**
 * Initializes ncurses, terminal settings, and board colors.
 *
 * \param callback Callback function invoked when new user input is submitted.
 */
void ui_init(input_callback_t callback) {
  initscr();
  cbreak();  // Trun off line buffering
  noecho();
  curs_set(1);
  timeout(INPUT_TIMEOUT_MS);
  keypad(stdscr, TRUE);
  init_board_colors();

  int rows, cols;
  getmaxyx(stdscr, rows, cols);  // Gives us the terminal size

  int left_width = cols / 2;
  int right_width = cols - left_width;
  int chat_height = rows - INPUT_HEIGHT;

  // left window
  board_win = newwin(rows, left_width, 0, 0);

  // upper right window
  chat_win = newwin(chat_height, right_width, 0, left_width);

  // bottom right window
  input_win = newwin(INPUT_HEIGHT, right_width, chat_height, left_width);

  // Refresh stdscr once first so it doesn't overwrite sub-windows later
  refresh();

  // Draw borders around each window
  box(board_win, 0, 0);
  box(chat_win, 0, 0);
  box(input_win, 0, 0);

  // Print text inside each window (coordinates are relative to the window)
  mvwaddstr(board_win, 0, 2, " Board ");
  mvwaddstr(chat_win, 0, 2, " Chat ");
  mvwaddstr(input_win, 0, 2, " Input ");
  mvwaddstr(input_win, 1, 1, "> ");

  // Refresh individual windows to display content
  wrefresh(board_win);
  wrefresh(chat_win);
  wrefresh(input_win);

  input_callback = callback;

  pthread_mutexattr_init(&ui_lock_attr);
  pthread_mutexattr_settype(&ui_lock_attr, PTHREAD_MUTEX_RECURSIVE);
  pthread_mutex_init(&ui_lock, &ui_lock_attr);

  ui_running = true;
}

/**
 * Updates the input line with the current draft text and cursor position.
 *
 * \param draft Current text typed by the user, or NULL/empty for a blank line.
 */
void ui_set_input(const char* draft) {
  pthread_mutex_lock(&ui_lock);

  if (ui_running && input_win != NULL) {
    int maxRows, maxCols;
    getmaxyx(input_win, maxRows, maxCols);
    (void)maxRows;

    mvwhline(input_win, 1, 1, ' ', maxCols - 2);
    mvwaddstr(input_win, 1, 1, "> ");
    if (draft != NULL && draft[0] != '\0') {
      mvwprintw(input_win, 1, 3, "%.*s", maxCols - 5, draft);
    }
    wmove(input_win, 1, 3 + (draft ? (int)strlen(draft) : 0));
    wrefresh(input_win);
  }

  pthread_mutex_unlock(&ui_lock);
}

/**
 * Displays a chat or status message in the chat pane (or stdout if inactive).
 *
 * \param username Sender or label shown before the colon.
 * \param message  Message text to display.
 */
void ui_display(const char* username, const char* message) {
  pthread_mutex_lock(&ui_lock);

  if (ui_running && chat_win != NULL) {
    int maxRows, maxCols;
    getmaxyx(chat_win, maxRows, maxCols);

    if (chat_row >= maxRows - 1) {
      werase(chat_win);
      box(chat_win, 0, 0);
      mvwaddstr(chat_win, 0, 2, " Chat ");
      chat_row = 1;
    }

    mvwprintw(chat_win, chat_row, 1, "%.*s: %.*s", maxCols - 4, username,
              maxCols - (int)strlen(username) - 4, message);
    chat_row++;
    wrefresh(chat_win);
    wrefresh(input_win);
  } else {
    printf("%s: %s\n", username, message);
  }

  pthread_mutex_unlock(&ui_lock);
}

/**
 * Stops the UI, frees ncurses windows, and restores normal terminal mode.
 */
void ui_exit() {
  pthread_mutex_lock(&ui_lock);
  ui_running = false;

  // Clean up
  if (input_win) delwin(input_win);
  if (chat_win) delwin(chat_win);
  if (board_win) delwin(board_win);
  endwin();

  pthread_mutex_unlock(&ui_lock);
}

/**
 * Draws the Codenames board, turn/clue header, and 5x5 tile grid in board_win.
 *
 * \param game        Pointer to the current game state, or NULL if unavailable.
 * \param is_spymaster True if rendering the spymaster view, false for guesser view.
 * \param active_team  Name of the active team, or NULL if unset.
 * \param clue        Current clue string, or NULL if no clue is active.
 */
void ui_draw_board(const Game* game, bool is_spymaster, const char* active_team, const char* clue) {
  pthread_mutex_lock(&ui_lock);

  if (ui_running && board_win != NULL) {
    init_board_colors();

    int win_rows, win_cols;
    getmaxyx(board_win, win_rows, win_cols);

    werase(board_win);
    box(board_win, 0, 0);
    if (is_spymaster) {
      mvwprintw(board_win, 0, 2, " Board (Spymaster) ");
    } else {
      mvwprintw(board_win, 0, 2, " Board (Guesser) ");
    }

    mvwprintw(board_win, 1, 2, "Turn: %s", active_team ? active_team : "---");
    mvwprintw(board_win, 2, 2, "Clue: %s", clue ? clue : "None");

    int grid_top = 4;
    int cell_height = (win_rows - grid_top - 1) / BOARD_SIDE;
    int cell_width = (win_cols - 4) / BOARD_SIDE;

    if (game == NULL) {
      mvwaddstr(board_win, grid_top, 2, "Waiting for board...");
    } else if (cell_height < 3 || cell_width < 6) {
      mvwaddstr(board_win, grid_top, 2, "Make window bigger to see board.");
    } else {
      for (int r = 0; r < BOARD_SIDE; r++) {
        for (int c = 0; c < BOARD_SIDE; c++) {
          int idx = r * BOARD_SIDE + c;
          Tile tile = game->tiles[idx];

          int top = grid_top + r * cell_height;
          int left = 2 + c * cell_width;
          int box_height = cell_height - 1;
          int box_width = cell_width - 1;
          int bottom = top + box_height - 1;
          int right = left + box_width - 1;

          bool show_tag = tile.revealed || is_spymaster == true;
          int color_pair = PAIR_NEUTRAL;
          char tag = 'N';

          // sets our color and tag for the tile
          if (show_tag) {
            color_pair = pick_tile_color(tile.identity);
            tag = pick_tile_tag(tile.identity);
          }

          // turns on the color tag so that we can draw the tile the right way
          //  wattron is part of ncurses, it handles things like bold and colors for a window
          if (show_tag) {
            wattron(board_win, COLOR_PAIR(color_pair));
          }
          // this just makes the text on the tile bolded if it's been revealed already in the game
          if (tile.revealed || (is_spymaster && tile.identity == ASSASSIN)) {
            wattron(board_win, A_BOLD);
          }

          // Draw tile box - the ACS_HLINE things are macros ncurses provides that make it easier to
          // draw lines!
          mvwhline(board_win, top, left + 1, ACS_HLINE, box_width - 2);
          mvwhline(board_win, bottom, left + 1, ACS_HLINE, box_width - 2);
          mvwvline(board_win, top + 1, left, ACS_VLINE, box_height - 2);
          mvwvline(board_win, top + 1, right, ACS_VLINE, box_height - 2);
          mvwaddch(board_win, top, left, ACS_ULCORNER);
          mvwaddch(board_win, top, right, ACS_URCORNER);
          mvwaddch(board_win, bottom, left, ACS_LLCORNER);
          mvwaddch(board_win, bottom, right, ACS_LRCORNER);

          // Card number and optional role tag
          mvwprintw(board_win, top, left + 1, "%02d", idx + 1);
          if (show_tag) {
            mvwprintw(board_win, top, right - 3, "[%c]", tag);
          }

          int max_word_len = box_width - 2;
          if (max_word_len < 1) {
            max_word_len = 1;
          }
          char word_buffer[MAX_WORD_LENGTH + 1];
          // this prints the word in the middle of the box
          snprintf(word_buffer, sizeof(word_buffer), "%.*s", max_word_len,
                   tile.word ? tile.word : "???");

          // calculations to get the word to appear in the center of each box
          int text_row = top + box_height / 2;
          int text_col = left + 1 + (max_word_len - (int)strlen(word_buffer)) / 2;
          if (text_col < left + 1) {
            text_col = left + 1;
          }

          // resets all the styling we had to prevent the styling from this window to go onto other
          // windows
          if (tile.revealed) {
            wattron(board_win, A_UNDERLINE);
          }
          mvwaddstr(board_win, text_row, text_col, word_buffer);
          if (tile.revealed) {
            wattroff(board_win, A_UNDERLINE);
          }

          wattroff(board_win, A_BOLD);
          wattroff(board_win, COLOR_PAIR(color_pair));
        }
      }
    }

    wrefresh(board_win);
    wrefresh(input_win);
  }

  pthread_mutex_unlock(&ui_lock);
}