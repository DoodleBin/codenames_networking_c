#include "board-ui.h"

#include <ncurses.h>
#include <pthread.h>
#include <stdbool.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>

// The height of the input field in the user interface
#define INPUT_HEIGHT 3

// The timeout for input
#define INPUT_TIMEOUT_MS 10

#define PAIR_RED 1
#define PAIR_BLUE 2
#define PAIR_NEUTRAL 3
#define PAIR_ASSASSIN 4

// Windows for the three panes
static WINDOW* boardWin = NULL;
static WINDOW* chatWin = NULL;
static WINDOW* inputWin = NULL;
static int chatRow = 1;
static bool colorsReady = false;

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
static void initBoardColors(void) {
  if (colorsReady || !has_colors()) {
    return;
  }
  start_color();
  use_default_colors();
  init_pair(PAIR_RED, COLOR_RED, -1);
  init_pair(PAIR_BLUE, COLOR_BLUE, -1);
  init_pair(PAIR_NEUTRAL, COLOR_WHITE, -1);
  init_pair(PAIR_ASSASSIN, COLOR_BLACK, COLOR_RED);
  colorsReady = true;
}

/**
 * Helper function to pick the color pair for a tile identity.
 *
 * \param identity The identity of the tile (RED, BLUE, NEUTRAL, or ASSASSIN)
 *
 * \return The ncurses color pair constant for that tile identity.
 */
static int pickTileColor(TileIdentity identity) {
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
static char pickTileTag(TileIdentity identity) {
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
  cbreak();   // Trun off line buffering
  noecho();
  curs_set(1);
  timeout(INPUT_TIMEOUT_MS);
  keypad(stdscr, TRUE);
  initBoardColors();

  int rows, cols;
  getmaxyx(stdscr, rows, cols);  // Gives us the terminal size

  int leftWidth = cols / 2;
  int rightWidth = cols - leftWidth;
  int chatHeight = rows - INPUT_HEIGHT;

  // left window
  boardWin = newwin(rows, leftWidth, 0, 0);

  // upper right window
  chatWin = newwin(chatHeight, rightWidth, 0, leftWidth);

  // bottom right window
  inputWin = newwin(INPUT_HEIGHT, rightWidth, chatHeight, leftWidth);

  // Refresh stdscr once first so it doesn't overwrite sub-windows later
  refresh();

  // Draw borders around each window
  box(boardWin, 0, 0);
  box(chatWin, 0, 0);
  box(inputWin, 0, 0);

  // Print text inside each window (coordinates are relative to the window)
  mvwaddstr(boardWin, 0, 2, " Board ");
  mvwaddstr(chatWin, 0, 2, " Chat ");
  mvwaddstr(inputWin, 0, 2, " Input ");
  mvwaddstr(inputWin, 1, 1, "> ");

  // Refresh individual windows to display content
  wrefresh(boardWin);
  wrefresh(chatWin);
  wrefresh(inputWin);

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

  if (ui_running && inputWin != NULL) {
    int maxRows, maxCols;
    getmaxyx(inputWin, maxRows, maxCols);
    (void)maxRows;

    mvwhline(inputWin, 1, 1, ' ', maxCols - 2);
    mvwaddstr(inputWin, 1, 1, "> ");
    if (draft != NULL && draft[0] != '\0') {
      mvwprintw(inputWin, 1, 3, "%.*s", maxCols - 5, draft);
    }
    wmove(inputWin, 1, 3 + (draft ? (int)strlen(draft) : 0));
    wrefresh(inputWin);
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

  if (ui_running && chatWin != NULL) {
    int maxRows, maxCols;
    getmaxyx(chatWin, maxRows, maxCols);

    if (chatRow >= maxRows - 1) {
      werase(chatWin);
      box(chatWin, 0, 0);
      mvwaddstr(chatWin, 0, 2, " Chat ");
      chatRow = 1;
    }

    mvwprintw(chatWin, chatRow, 1, "%.*s: %.*s", maxCols - 4, username,
              maxCols - (int)strlen(username) - 4, message);
    chatRow++;
    wrefresh(chatWin);
    wrefresh(inputWin);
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
  if (inputWin) delwin(inputWin);
  if (chatWin) delwin(chatWin);
  if (boardWin) delwin(boardWin);
  endwin();

  pthread_mutex_unlock(&ui_lock);
}

/**
 * Draws the Codenames board, turn/clue header, and 5x5 tile grid in boardWin.
 *
 * \param game        Pointer to the current game state, or NULL if unavailable.
 * \param isSpymaster True if rendering the spymaster view, false for guesser view.
 * \param activeTeam  Name of the active team, or NULL if unset.
 * \param clue        Current clue string, or NULL if no clue is active.
 */
void ui_draw_board(const Game* game, bool isSpymaster, const char* activeTeam, const char* clue) {
  pthread_mutex_lock(&ui_lock);

  if (ui_running && boardWin != NULL) {
    if (!colorsReady && has_colors()) {
      start_color();
      use_default_colors();
      init_pair(PAIR_RED, COLOR_RED, -1);
      init_pair(PAIR_BLUE, COLOR_BLUE, -1);
      init_pair(PAIR_NEUTRAL, COLOR_WHITE, -1);
      init_pair(PAIR_ASSASSIN, COLOR_BLACK, COLOR_RED);
      colorsReady = true;
    }

    int winRows, winCols;
    getmaxyx(boardWin, winRows, winCols);

    werase(boardWin);
    box(boardWin, 0, 0);
    if (isSpymaster) {
      mvwprintw(boardWin, 0, 2, " Board (Spymaster) ");
    } else {
      mvwprintw(boardWin, 0, 2, " Board (Guesser) ");
    }

    mvwprintw(boardWin, 1, 2, "Turn: %s", activeTeam ? activeTeam : "---");
    mvwprintw(boardWin, 2, 2, "Clue: %s", clue ? clue : "None");

    int gridTop = 4;
    int cellH = (winRows - gridTop - 1) / BOARD_SIDE;
    int cellW = (winCols - 4) / BOARD_SIDE;

    if (game == NULL) {
      mvwaddstr(boardWin, gridTop, 2, "Waiting for board...");
    } else if (cellH < 3 || cellW < 6) {
      mvwaddstr(boardWin, gridTop, 2, "Make window bigger to see board.");
    } else {
      for (int r = 0; r < BOARD_SIDE; r++) {
        for (int c = 0; c < BOARD_SIDE; c++) {
          int idx = r * BOARD_SIDE + c;
          Tile tile = game->tiles[idx];

          int top = gridTop + r * cellH;
          int left = 2 + c * cellW;
          int boxH = cellH - 1;
          int boxW = cellW - 1;
          int bottom = top + boxH - 1;
          int right = left + boxW - 1;

          bool showTag = tile.revealed || isSpymaster == true;
          int colorPair = PAIR_NEUTRAL;
          char tag = 'N';

          //sets our color and tag for the tile
          if (showTag) {
            colorPair = pickTileColor(tile.identity);
            tag = pickTileTag(tile.identity);
          }

          //turns on the color tag so that we can draw the tile the right way
          // wattron is part of ncurses, it handles things like bold and colors for a window
          if (showTag) {
            wattron(boardWin, COLOR_PAIR(colorPair));
          }
          // this just makes the text on the tile bolded if it's been revealed already in the game
          if (tile.revealed || (isSpymaster && tile.identity == ASSASSIN)) {
            wattron(boardWin, A_BOLD);
          }

          // Draw tile box - the ACS_HLINE things are macros ncurses provides that make it easier to draw lines!
          mvwhline(boardWin, top, left + 1, ACS_HLINE, boxW - 2);
          mvwhline(boardWin, bottom, left + 1, ACS_HLINE, boxW - 2);
          mvwvline(boardWin, top + 1, left, ACS_VLINE, boxH - 2);
          mvwvline(boardWin, top + 1, right, ACS_VLINE, boxH - 2);
          mvwaddch(boardWin, top, left, ACS_ULCORNER);
          mvwaddch(boardWin, top, right, ACS_URCORNER);
          mvwaddch(boardWin, bottom, left, ACS_LLCORNER);
          mvwaddch(boardWin, bottom, right, ACS_LRCORNER);

          // Card number and optional role tag
          mvwprintw(boardWin, top, left + 1, "%02d", idx + 1);
          if (showTag) {
            mvwprintw(boardWin, top, right - 3, "[%c]", tag);
          }

          
          int maxWordLen = boxW - 2;
          if (maxWordLen < 1) {
            maxWordLen = 1;
          }
          char wordBuf[MAX_WORD_LENGTH + 1];
          // this prints the word in the middle of the box
          snprintf(wordBuf, sizeof(wordBuf), "%.*s", maxWordLen, tile.word ? tile.word : "???");

          // calculations to get the word to appear in the center of each box
          int textRow = top + boxH / 2;
          int textCol = left + 1 + (maxWordLen - (int)strlen(wordBuf)) / 2;
          if (textCol < left + 1) {
            textCol = left + 1;
          }

          // resets all the styling we had to prevent the styling from this window to go onto other windows
          if (tile.revealed) {
            wattron(boardWin, A_UNDERLINE);
          }
          mvwaddstr(boardWin, textRow, textCol, wordBuf);
          if (tile.revealed) {
            wattroff(boardWin, A_UNDERLINE);
          }

          wattroff(boardWin, A_BOLD);
          wattroff(boardWin, COLOR_PAIR(colorPair));
        }
      }
    }

    wrefresh(boardWin);
    wrefresh(inputWin);
  }

  pthread_mutex_unlock(&ui_lock);
}

// // The ncurses forms code is loosely based on the first example at
// // http://tldp.org/HOWTO/NCURSES-Programming-HOWTO/forms.html
//
// // The fields array for the display form
// FIELD* display_fields[2];
//
// // The form that holds the display field
// FORM* display_form;
//
// // The fields array for the input form
// FIELD* input_fields[2];
//
// // The form that holds the input field
// FORM* input_form;
//
// // The handle for the UI thread
// pthread_t ui_thread;
//
// void lobby_ui() {
//
// }
//
// /**
//  * Run the main UI loop. This function will only return the UI is exiting.
//  */
// void ui_run() {
//   // Loop as long as the UI is running
//   while (ui_running) {
//     // Get a character
//     int ch = getch();
//
//     // If there was no character, try again
//     if (ch == -1) continue;
//
//     // There was some character. Lock the UI
//     pthread_mutex_lock(&ui_lock);
//
//     // Handle input
//     if (ch == KEY_BACKSPACE || ch == KEY_DC || ch == 127) {
//       // Delete the last character when the user presses backspace
//       form_driver(input_form, REQ_DEL_PREV);
//
//     } else if (ch == KEY_ENTER || ch == '\n') {
//       // When the user presses enter, report new input
//
//       // Shift to the "next" field (same field) to update the buffer
//       form_driver(input_form, REQ_NEXT_FIELD);
//
//       // Get a pointer to the start of the input buffer
//       char* buffer = field_buffer(input_fields[0], 0);
//
//       // Get a pointer to the end of the input buffer
//       char* buffer_end = buffer + strlen(buffer) - 1;
//
//       // Seek backward until we find a non-space character in the buffer
//       while (buffer_end[-1] == ' ' && buffer_end >= buffer) {
//         buffer_end--;
//       }
//
//       // Compute the length of the input buffer
//       int buffer_len = buffer_end - buffer;
//
//       // If there's a message, handle it
//       if (buffer_len > 0) {
//         // Copy the message string out so it can be null-terminated
//         char message[buffer_len + 1];
//         memcpy(message, buffer, buffer_len);
//         message[buffer_len] = '\0';
//
//         // Run the callback function provided to ui_init
//         input_callback(message);
//
//         // Clear the input field, but only if the UI didn't exit
//         if (ui_running) form_driver(input_form, REQ_CLR_FIELD);
//       }
//
//     } else {
//       // Report normal input characters to the input field
//       form_driver(input_form, ch);
//     }
//
//     // Unlock the UI
//     pthread_mutex_unlock(&ui_lock);
//   }
// }
//
// /**
//  * Add a new message to the user interface's display pane.
//  *
//  * \param username  The username that should appear before the message. The UI
//  *                  code will copy the string out of message, so it is safe to
//  *                  reuse the memory pointed to by message after this function.
//  *
//  * \param message   The string that should be added to the display pane. As with
//  *                  the username, the UI code will copy the string passed in.
//  */
// void ui_display(const char* username, const char* message) {
//   // Lock the UI
//   pthread_mutex_lock(&ui_lock);
//
//   // Don't do anything if the UI is not running
//   if (ui_running) {
//     // Add a newline
//     form_driver(display_form, REQ_NEW_LINE);
//
//     // Display the username
//     const char* c = username;
//     while (*c != '\0') {
//       form_driver(display_form, *c);
//       c++;
//     }
//     form_driver(display_form, ':');
//     form_driver(display_form, ' ');
//
//     // Copy the message over to the display field
//     c = message;
//     while (*c != '\0') {
//       form_driver(display_form, *c);
//       c++;
//     }
//   } else {
//     printf("%s: %s\n", username, message);
//   }
//
//   // Unlock the UI
//   pthread_mutex_unlock(&ui_lock);
// }
//
// /**
//  * Stop the user interface and clean up.
//  */
// void ui_exit() {
//   // Block access to the UI
//   pthread_mutex_lock(&ui_lock);
//
//   // The UI is not running
//   ui_running = false;
//
//   // Clean up
//   unpost_form(display_form);
//   unpost_form(input_form);
//   free_form(display_form);
//   free_form(input_form);
//   free_field(display_fields[0]);
//   free_field(input_fields[0]);
//   endwin();
//
//   // Unlock the UI
//   pthread_mutex_unlock(&ui_lock);
// }