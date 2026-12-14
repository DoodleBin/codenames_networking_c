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

static volatile sig_atomic_t keepRunning =
    1;                     // stops the (keepRunning && !done) loop once user presses CTRL + C
static bool done = false;  // signal to exit the main loop when someone types quit
static int sockFd = -1;    // starts in disconnected stats
static char playerName[64] = "player";
static int currentRoom = DEFAULT_ROOM_ID;

/**
 * Signal handler for SIGINT to stop the main loop - for when someone presses CTRL + C
 *
 * \param sig Unused signal number passed by the signal handler interface.
 */
static void handleSigint(int sig) {
  (void)sig;  // necessary so that compiler doesnt throw unused error
  keepRunning = 0;
}

/**
 * Handles a submitted line from the input pane.
 *
 * \param line text entered by the user.
 */
static void handleInput(const char* line) {
  if (strcmp(line, "/quit") == 0 || strcmp(line, "quit") == 0) {
    done = true;  // quit, stops the loop
    return;
  }

  if (sockFd >= 0) {
    // send as "name\nline"
    char messageAndName[sizeof(playerName) + MAX_LINE + 2];
    snprintf(messageAndName, sizeof(messageAndName), "%s\n%s", playerName, line);
    if (send_message(sockFd, messageAndName) != 0) {
      ui_display("system", "Could not send message");
    }
  } else {
    ui_display(playerName, line);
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
    snprintf(playerName, sizeof(playerName), "%s", argv[3]);
  }

  // runs the handleSigint on CTRL+c press
  signal(SIGINT, handleSigint);
  // starts up srand so we can choose random cards and such
  srand((unsigned int)time(NULL));

  // connects to the server port entered
  if (port > 0) {
    sockFd = socket_connect(host, port);
    if (sockFd < 0) {
      perror("socket_connect");
      return 1;
    }
  }

  // starts the ui ncurses
  ui_init(handleInput);

  // Temporary test board until the server sends game state
  WordBank bank;
  Game testGame;

  Game serverGame = {0};
  char boardWords[BOARD_WORDS][MAX_WORD_LENGTH + 1];

  if (sockFd < 0) {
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
  fds[1].fd = sockFd;
  fds[1].events = (sockFd >= 0) ? POLLIN : 0;

  MessageReader reader = {0};

  while (keepRunning && !done) {
    // polls every 50ms to look for messages
    int pollRes = poll(fds, (sockFd >= 0) ? 2 : 1, 50);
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
            handleInput(draft);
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
    if (sockFd >= 0 && (fds[1].revents & (POLLIN | POLLHUP | POLLERR))) {
      MessageStatus status = receive_message(sockFd, &reader);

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
        close(sockFd);
        sockFd = -1;
        fds[1].fd = -1;
        fds[1].events = 0;
      }
    }
  }

  if (sockFd >= 0) {
    close(sockFd);
  }
  ui_exit();
  return 0;
}
