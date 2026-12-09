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
#include "socket.h"

#define MAX_LINE 256

static volatile sig_atomic_t keepRunning = 1;
static bool done = false;
static int sockFd = -1;
static char playerName[64] = "player";

static void handleSigint(int sig) {
  (void)sig;
  keepRunning = 0;
}

static void handleInput(const char* line) {
  if (strcmp(line, "/quit") == 0 || strcmp(line, "quit") == 0) {
    done = true;
    return;
  }

  if (sockFd >= 0) {
    // Chat payload: sender name, a newline separator, then the message.
    char payload[sizeof(playerName) + MAX_LINE];
    snprintf(payload, sizeof(payload), "%s\n%s", playerName, line);
    if (send_message(sockFd, payload) != 0) {
      ui_display("system", "Could not send message");
    }
  } else {
    ui_display(playerName, line);
  }
}

int main(int argc, char* argv[]) {
  char* host = "127.0.0.1";
  unsigned short port = 0;

  if (argc >= 3) {
    host = argv[1];
    port = (unsigned short)atoi(argv[2]);
  }
  if (argc >= 4 && argv[3][0] != '\0') {
    snprintf(playerName, sizeof(playerName), "%s", argv[3]);
  }

  signal(SIGINT, handleSigint);
  srand((unsigned int)time(NULL));

  if (port > 0) {
    sockFd = socket_connect(host, port);
    if (sockFd < 0) {
      perror("socket_connect");
      return 1;
    }
  }

  ui_init(handleInput);

  // Temporary test board until the server sends game state
  WordBank bank;
  Game testGame;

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

  char draft[MAX_LINE];
  size_t draftLen = 0;
  draft[0] = '\0';
  ui_set_input(draft);

  struct pollfd fds[2];
  fds[0].fd = STDIN_FILENO;
  fds[0].events = POLLIN;
  fds[1].fd = sockFd;
  fds[1].events = (sockFd >= 0) ? POLLIN : 0;

  MessageReader reader = {0};

  while (keepRunning && !done) {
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

    // Handle incoming messages from the server
    if (sockFd >= 0 && (fds[1].revents & (POLLIN | POLLHUP | POLLERR))) {
      MessageStatus status = receive_message(sockFd, &reader);

      if (status == MESSAGE_READY) {
        char* separator = strchr(reader.body, '\n');
        if (separator != NULL) {
          *separator = '\0';
          ui_display(reader.body, separator + 1);
        } else {
          ui_display("server", reader.body);
        }
        reader = (MessageReader){0};
      } else if (status == MESSAGE_CLOSED || status == MESSAGE_ERROR) {
        ui_display("system", status == MESSAGE_CLOSED ? "Server closed connection."
                                                      : "Could not receive message.");
        close(sockFd);
        sockFd = -1;
        fds[1].fd = -1;
        fds[1].events = 0;
      }
      // MESSAGE_PENDING: keep the reader and return to poll().
    }
  }

  if (sockFd >= 0) {
    close(sockFd);
  }
  ui_exit();
  return 0;
}
