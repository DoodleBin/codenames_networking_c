#include <errno.h>
#include <ncurses.h>
#include <poll.h>
#include <signal.h>
#include <stdbool.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <time.h>
#include <unistd.h>

#include "board-ui.h"
#include "game.h"
#include "message.h"
#include "protocol.h"
#include "socket.h"

#define MAX_LINE 256
#define DEFAULT_ROOM_ID 0

// Acknowledgements:
// sig_atomic_t :
// //https://www.cs.wm.edu/~smherwig/courses/csci415-common/signals/sig_atomic/index.html sigint :
// // https://www.baeldung.com/linux/sigint-and-other-termination-signals - termination signals in
// linux

static volatile sig_atomic_t keep_running =
    1;                     // stops the (keep_running && !done) loop once user presses CTRL + C
static bool done = false;  // signal to exit the main loop when someone types quit
static int sock_fd = -1;   // starts in disconnected stats
static char player_name[64] = "player";
static int current_room = DEFAULT_ROOM_ID;

/**
 * Signal handler for SIGINT to stop the main loop - for when someone presses CTRL + C
 *
 * \param sig Unused signal number passed by the signal handler interface.
 */
static void handle_sigint(int sig) {
  (void)sig;  // necessary so that compiler doesnt throw unused error
  keep_running = 0;
}

/**
 * Handles a submitted line from the input pane.
 *
 * \param line text entered by the user.
 */
static void handle_user_input(const char* line) {
  if (strcmp(line, "/quit") == 0 || strcmp(line, "quit") == 0) {
    done = true;  // quit, stops the loop
    return;
  }

  if (sock_fd >= 0) {
    // send as "name\nline"
    char messageAndName[sizeof(player_name) + MAX_LINE + 2];
    snprintf(messageAndName, sizeof(messageAndName), "%s\n%s", player_name, line);
    if (send_message(sock_fd, messageAndName) != 0) {
      ui_display("system", "Could not send message");
    }
  } else {
    ui_display(player_name, line);
  }
}

int main(int argc, char* argv[]) {
  char* host = "127.0.0.1";
  unsigned int port = 0;

  // parses the command line arguments into variables
  if (argc >= 3) {
    host = argv[1];
    port = (unsigned int)atoi(argv[2]);
  }
  // gets the player name from arguments
  if (argc >= 4 && argv[3][0] != '\0') {
    snprintf(player_name, sizeof(player_name), "%s", argv[3]);
  }

  // runs the handle_sigint on CTRL+c press
  signal(SIGINT, handle_sigint);
  // starts up srand so we can choose random cards and such
  srand((unsigned int)time(NULL));

  // connects to the server port entered
  if (port > 0) {
    sock_fd = socket_connect(host, port);
    if (sock_fd < 0) {
      perror("socket_connect");
      return 1;
    }
  }

  // starts the ui ncurses
  ui_init(handle_user_input);

  // Temporary test board until the server sends game state
  WordBank bank;
  Game testGame;

  Game serverGame = {0};
  char boardWords[BOARD_WORDS][MAX_WORD_LENGTH + 1];

  if (sock_fd < 0) {
    if (!load_words("words/wordlist-eng.txt", &bank)) {
      ui_display("system", "Could not load the word list.");
    } else if (!game_init(&testGame, &bank)) {
      ui_display("system", "Too few words to start a game.");
    } else {
      game_reveal_tile(&testGame, 7);  // Temporarily reveal tile 7 for the UI test
      ui_draw_board(&testGame, false, "RED", "Waiting for a clue");
    }
  }

  // creates the empty buffer for when the user is typing
  char draft[MAX_LINE];
  size_t draftLen = 0;
  draft[0] = '\0';
  ui_set_input(draft);

  // sets up the poll array - client waits on both poll and network info
  struct pollfd fds[2];
  fds[0].fd = STDIN_FILENO;
  fds[0].events = POLLIN;
  fds[1].fd = sock_fd;
  fds[1].events = (sock_fd >= 0) ? POLLIN : 0;

  MessageReader reader = {0};

  while (keep_running && !done) {
    // polls every 50ms to look for messages
    int pollRes = poll(fds, (sock_fd >= 0) ? 2 : 1, 50);
    if (pollRes < 0) {
      if (errno == EINTR) {
        continue;
      }
      break;
    }

    // Handle typing from stdin
    if (fds[0].revents & POLLIN) {
      int ch = getch();
      while (ch != ERR) {
        // takes a character from the buffer and handles it
        if (ch == KEY_BACKSPACE || ch == KEY_DC || ch == 127 || ch == '\b') {
          if (draftLen > 0) {
            draftLen--;
            draft[draftLen] = '\0';
            ui_set_input(draft);
          }
        } else if (ch == '\n' || ch == '\r' || ch == KEY_ENTER) {
          draft[draftLen] = '\0';
          if (draftLen > 0) {
            handle_user_input(draft);
          }
          draftLen = 0;
          draft[0] = '\0';
          ui_set_input(draft);
        } else if (ch >= 32 && ch < 127 && draftLen < MAX_LINE - 1) {
          draft[draftLen] = (char)ch;
          draftLen++;
          draft[draftLen] = '\0';
          ui_set_input(draft);
        }
        ch = getch();
      }
    }

    // Handle incoming messages (socket events like POLLIN POLLHUP or POLLERR) from the server
    if (sock_fd >= 0 && (fds[1].revents & (POLLIN | POLLHUP | POLLERR))) {
      MessageStatus status = receive_message(sock_fd, &reader);

      if (status == MESSAGE_READY) {
        // Example header STATE 0 0 0 so we compare the first 6 character, whether is starts with
        // "STATE " so we parse it as game state instead of chat
        if (strncmp(reader.body, "STATE ", 6) == 0) {
          if (parse_game_state(reader.body, &serverGame, boardWords)) {
            const char* team = serverGame.active_team == RED ? "RED" : "BLUE";

            char clueText[128];

            // put together the clue
            if (serverGame.phase == WAITING_FOR_CLUE) {
              snprintf(clueText, sizeof(clueText), "Waiting for a clue");
            } else {
              snprintf(clueText, sizeof(clueText), "%s (%d guesses left)", serverGame.clue,
                       serverGame.guesses_left);
            }

            // Give the clue message to our ui
            ui_draw_board(&serverGame, false, team, clueText);
          } else {
            ui_display("system", "Invalid game state received.");
          }
        } else {
          // Chat handling
          char* separator =
              strchr(reader.body, '\n');  // new line that separates the name from message

          if (separator != NULL) {
            *separator = '\0';  // splits sender name and message text (separator + 1)
            ui_display(reader.body, separator + 1);
          } else {
            ui_display("server", reader.body);
          }
        }

        reader = (MessageReader){0};  // resets the reader
      } else if (status == MESSAGE_CLOSED || status == MESSAGE_ERROR) {
        ui_display("system", status == MESSAGE_CLOSED ? "Server closed connection."
                                                      : "Could not receive message.");
        close(sock_fd);
        sock_fd = -1;
        fds[1].fd = -1;
        fds[1].events = 0;
      }
    }
  }

  if (sock_fd >= 0) {
    close(sock_fd);
  }
  ui_exit();
  return 0;
}
