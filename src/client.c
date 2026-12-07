#include "board-ui.h"
#include "game.h"
#include "message.h"
#include "socket.h"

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
    if (send_message(sockFd, line) != 0) {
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
  const char* words[BOARD_WORDS];
  Game testGame;

  if (load_words("words/wordlist-eng.txt", &bank) && pick_words(&bank, words)) {
    for (int i = 0; i < BOARD_WORDS; i++) {
      testGame.tiles[i].word = words[i];
      testGame.tiles[i].revealed = (i % 7 == 0);
      if (i == 24) {
        testGame.tiles[i].identity = ASSASSIN;
      } else if (i % 3 == 0) {
        testGame.tiles[i].identity = RED;
      } else if (i % 3 == 1) {
        testGame.tiles[i].identity = BLUE;
      } else {
        testGame.tiles[i].identity = NEUTRAL;
      }
    }
    ui_draw_board(&testGame, false, "RED", "WAVE (2)");
  } else {
    ui_display("system", "Failed to load words/wordlist-eng.txt");
  }

  if (sockFd >= 0) {
    ui_display("system", "Connected to server. Type /quit to exit.");
  } else {
    ui_display("system", "Running offline UI test. Type /quit to exit.");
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
      char* msg = receive_message(sockFd);
      if (msg == NULL) {
        ui_display("system", "Server closed connection.");
        close(sockFd);
        sockFd = -1;
        fds[1].fd = -1;
        fds[1].events = 0;
      } else {
        ui_display("server", msg);
        free(msg);
      }
    }
  }

  if (sockFd >= 0) {
    close(sockFd);
  }
  ui_exit();
  return 0;
}