#include <errno.h>
#include <fcntl.h>
#include <limits.h>
#include <poll.h>
#include <stdbool.h>
#include <stdio.h>
#include <sys/socket.h>
#include <time.h>
#include <unistd.h>
#include <stdlib.h>
#include <string.h>

#include "game.h"
#include "message.h"
#include "protocol.h"
#include "socket.h"

#define MAX_CLIENTS 32
#define MAX_POLL_FDS (MAX_CLIENTS + 1)  // clients plus listening socket
#define MAX_PER_ROOM 8
#define MAX_ROOMS 5
#define DEFAULT_ROOM_ID 0

static struct pollfd fds[MAX_POLL_FDS];
static MessageReader readers[MAX_POLL_FDS];
static nfds_t fds_length = 1;         // initially, only fds[0] is in use
int clientToRoomArray[MAX_POLL_FDS];  // stores room id

int nextRoomID = DEFAULT_ROOM_ID;

/**
 * The type of a game room
 */
typedef struct {
  int roomID;
  int currentPlayers;
  Game game;
  bool active;
} GameRoom;

GameRoom lobbyList[MAX_ROOMS];

/**
 * Initializes all the client rooms to -1
 */
static void init_roomAndLobbies() {
  for (int i = 0; i < MAX_POLL_FDS; i++) {
    clientToRoomArray[i] = -1;
  }
  for (int i = 0; i < MAX_ROOMS; i++) {
    lobbyList[i].active = false;
    lobbyList[i].currentPlayers = 0;
    lobbyList[i].roomID = -1;
  }
}

 /**
 * Find an active game room by its room ID.
 *
 * \param roomID The ID of the room we want to find.
 *
 * \return Pointer to the corresponding game room, or NULL if not found.
 */
static GameRoom* findRoom(int roomID) {
  for (int i = 0; i < MAX_ROOMS; i++) {
    if (lobbyList[i].active && lobbyList[i].roomID == roomID) {
      return &lobbyList[i];
    }
  }

  return NULL;
}

/**
 * initializes a new game room
 *
 * \param room the GameRoom room we want to initialize
 * \param roomID the ID of the new room we want to initialize
 * \param bank Pointer to the current word bank being used
 *
 * \return newRoomID if successfully added the game; -1 otherwise.
 */
static bool init_gameRoom(GameRoom* room, int roomID, const WordBank* bank) {
  if (room == NULL || bank == NULL) {
    return false;
  }
  bool init_error = !game_init(&room->game, bank);

  if (init_error) {
    room->active = false;
    return false;
  }

  room->roomID = roomID;
  room->currentPlayers = 0;
  room->active = true;
  return true;
}

/**
 * finds free slot in lobby list and adds new game - calls init_gameRoom
 *
 * \param bank Pointer to the current word bank being used
 *
 * \return newRoomID if successfully added the game; -1 otherwise.
 */
static int addNewGameRoom(const WordBank* bank) {
  bool foundSlot = false;

  for (int i = 0; i < MAX_ROOMS; i++) {
    if (lobbyList[i].roomID == -1) {
      nextRoomID++;
      init_gameRoom(&lobbyList[i], nextRoomID, bank);
      foundSlot = true;
      break;
    }
  }

  if (!foundSlot) {
    printf("All the room slots are full!\n");
    return -1;
  }

  return nextRoomID;
}

/**
 * This function moves the client from their old room (if they were in one) to their target room
 *
 * \param slot         Index of the client in fds and clientToRoomArray.
 * \param targetRoomID ID of the room we want to move to (or just -1 if they only want to exit their current room)
 *
 * \return true once the move to the new room is complete, false if the room
 *         doesn't exist, is not active, or has too many people in it.
 */
static bool moveClientToRoom(int slot, int targetRoomID) {

  GameRoom* targetRoom = findRoom(targetRoomID);

  if (targetRoom == NULL) {
  printf("The room you're trying to move to doesn't exist or isn't active\n");
  return false;
}

  if (targetRoom->currentPlayers >= MAX_PER_ROOM) {
    printf("The room you're trying to move to is full\n");
    return false;
  }

  int oldRoomID = clientToRoomArray[slot]; // the room theyre currently in
  if (oldRoomID != -1) { // if they were in a valid room
    GameRoom* oldRoom = findRoom(oldRoomID);
      if (oldRoom != NULL && oldRoom->currentPlayers > 0) {
        oldRoom->currentPlayers--;
      }
  }

  targetRoom->currentPlayers++;
  clientToRoomArray[slot] = targetRoomID;
  return true;
}

// Adapted from p2pchat lab
/**
 * Send message payload to every sockets with one exclusion.
 *
 * \param fds pointer to the array of listening sockets
 *        index 0 is the listening socket
 *        index 1, 2, 3,... are the connected peers
 * \param fds_length how many sockets to go through
 * \param payload a pointer to the message payload string
 * \param skip_fd file descriptor to skip (to avoid infinite callback)
 */
static void broadcast(struct pollfd* fds,
                      nfds_t fds_length,
                      const char* payload,
                      int skip_fd,
                      int roomID) {
  // if the client isn't in any room they're not able to send messages to anyone
  if (roomID == -1) {
    return;
  }

  // Start from 1 because 0 is the server, not an actual peer
  for (nfds_t i = 1; i < fds_length; i++) {
    int curr_fd = fds[i].fd;

    // Skip disconnected peer or skip_fd (probably the one sending this message)
    if (curr_fd == -1 || curr_fd == skip_fd) continue;
    if (clientToRoomArray[i] != roomID) continue;

    // Try to send message
    if (send_message(curr_fd, payload) == -1) {
      shutdown(curr_fd, SHUT_RDWR);  // closing socket happen in poll worker
    }
  }
}

/**
 * Send the current game state to one connected client.
 *
 * Formats a guesser's view of the game, then sends it using the
 * existing length-prefixed message transport. The send can block.
 *
 * \param fd   Connected client socket.
 * \param game Initialized game to send.
 *
 * \return 0 if the complete message was sent; -1 if formatting or
 *         sending failed. errno is preserved from the failed helper.
 */
static int send_game_state(int fd, const Game* game) {
  char payload[MAX_MESSAGE_LENGTH + 1];

  // Build the payload before writing anything to the socket.
  if (format_game_state(game, payload, sizeof(payload)) == -1) {
    return -1;
  }

  // send_message adds the length header and writes the payload.
  return send_message(fd, payload);
}

// Adapted from p2pchat lab
static int poll_worker(int server_socket_fd, WordBank* bank) {
  // Add the server socket to the fds array
  fds[0].fd = server_socket_fd;
  fds[0].events = POLLIN;

  // Use poll to wait for something to happen with one of our fds
  while (true) {
    // Wait until something happens in one of our sockets
    int events = poll(fds, fds_length, -1);
    if (events == -1) {
      if (errno == EINTR) continue;
      perror("poll failed");
      return 1;
    }

    // First try to talk to any clients, which start at index 1
    for (nfds_t i = 1; i < fds_length; i++) {
      // If there was not an event on this fd, move on to the next one
      if (fds[i].revents == 0) continue;

      // Is the client socket ready to read?
      if (fds[i].revents & POLLIN) {
        MessageStatus status = receive_message(fds[i].fd, &readers[i]);

        // Handle different message states
        if (status == MESSAGE_READY) {

          const char* message = readers[i].body; // whole line of text from client (name + message)
          char* newline = strchr(message, '\n'); // finds first newline
          const char* messageCommand = newline + 1; // command the client typed, separate from their name

          printf("Client %lu: %s\n", (unsigned long)i, message);

          // Client wants to create a new room
          if (strcmp(messageCommand, "create") == 0) {
            int newRoomID = addNewGameRoom(bank);

            if (newRoomID == -1) {
              send_message(fds[i].fd, "Could not create room.");
            } else {
              moveClientToRoom(i, newRoomID);

              GameRoom* room = findRoom(newRoomID);

              char response[64];
              snprintf(response, sizeof(response), "Created and joined Room %d.", newRoomID);

              send_message(fds[i].fd, response);
              send_game_state(fds[i].fd, &room->game);
            }

            // Client wants to join an existing room
          } else if (strncmp(messageCommand, "join ", 5) == 0) {
            const char* number = messageCommand + 5;
            char* end;

            errno = 0;
            long targetRoomID = strtol(number, &end, 10);

            if (errno == ERANGE || end == number || *end != '\0' || targetRoomID < 0 ||
                targetRoomID > INT_MAX) {
              send_message(fds[i].fd, "Usage: join <roomID>");

            } else if (moveClientToRoom(i, (int)targetRoomID)) {
              GameRoom* room = findRoom((int)targetRoomID);

              char response[64];
              snprintf(response, sizeof(response), "Joined Room %d.", room->roomID);

              send_message(fds[i].fd, response);

              // Send this room's existing board
              send_game_state(fds[i].fd, &room->game);
            }

              // Client wants to see all the existing rooms
            } else if (strcmp(messageCommand, "rooms") == 0) {
              send_message(fds[i].fd, "Open rooms:");
              // loop through all active rooms and print them
              for (int r = 0; r < MAX_ROOMS; r++) {
                if (lobbyList[r].active) {
                  char singleRoom[64];
                  snprintf(singleRoom, sizeof(singleRoom), "  Room %d (%d/%d)",
                           lobbyList[r].roomID,
                           lobbyList[r].currentPlayers,
                           MAX_PER_ROOM);
                  send_message(fds[i].fd, singleRoom);
                }
              }

            // Otherwise, treat the input as a normal chat message
          } else {
            // Get this room id
            int roomID = clientToRoomArray[i];

            // Boradcast to everyone in the room
            broadcast(fds, fds_length, message, -1, roomID);
          }

          // Reset the reader for the next message
          readers[i] = (MessageReader){0};
          continue;
        } else if (status == MESSAGE_PENDING) {
          // Keep the partial message and check the next client
          if (!(fds[i].revents & (POLLHUP | POLLERR))) continue;
        } else if (status == MESSAGE_ERROR) {
          perror("receive_message failed");
        }
      }

      //
      int roomID = clientToRoomArray[i];
      if (roomID != -1) {
        for (int r = 0; r < MAX_ROOMS; r++) {
          if (lobbyList[r].roomID == roomID && lobbyList[r].currentPlayers > 0) {
            lobbyList[r].currentPlayers--;
            break;
          }
        }
        clientToRoomArray[i] = -1;
      }

      // The client disconnected, or its socket had an error
      close(fds[i].fd);
      fds[i].fd = -1;
      printf("Client %lu disconnected.\n", (unsigned long)i);
    }

    // Now check to see if we have a waiting new client. The server socket is always at
    // index zero.
    if (fds[0].revents & (POLLERR | POLLHUP | POLLNVAL)) {
      fprintf(stderr, "Listening socket failed.\n");
      return 1;
    }

    if (fds[0].revents & POLLIN) {
      // Accept a new connection and add it to fds
      int fd = server_socket_accept(server_socket_fd);
      if (fd == -1) {
        // Non-blocking sockets can generate errors when an operation would otherwise block
        if (errno == EWOULDBLOCK || errno == EAGAIN) {
          continue;
        } else {
          perror("accept failed");
          return 1;
        }
      }

      // Look for a slot left by a disconnected peer (== -1)
      nfds_t slot = 1;
      while (slot < fds_length && fds[slot].fd != -1) {
        slot++;
      }

      // Maxed out
      if (slot == MAX_POLL_FDS) {
        close(fd);  // don't accept this fd
        continue;
      }

      fds[slot].fd = fd;
      fds[slot].events = POLLIN;
      fds[slot].revents = 0;
      readers[slot] = (MessageReader){0};

      clientToRoomArray[slot] = -1;

      // Initially place the client in the default room
      if (moveClientToRoom(slot, DEFAULT_ROOM_ID)) {
        GameRoom* room = findRoom(DEFAULT_ROOM_ID);

        if (send_game_state(fd, &room->game) == -1) {
          perror("send_game_state failed");
          room->currentPlayers--;
          clientToRoomArray[slot] = -1;
          close(fd);
          fds[slot].fd = -1;
          continue;
        }
        send_message(fd, "Type: create, join <room number>, rooms");
      } else {
        // Allow the client to create or join another room
        send_message(fd, "Default room is full.");
      }

      // Only increase the length if we added a slot at the end
      if (slot == fds_length) {
        fds_length++;
      }

      printf("Client connected in slot %lu.\n", (unsigned long)slot);
    }
  }
}

int main(void) {
  // Open a server socket
  unsigned short port = 0;
  int server_socket_fd = server_socket_open(&port);
  if (server_socket_fd == -1) {
    perror("Server socket was not opened");
    return 1;
  }

  // Start listening for connections
  if (listen(server_socket_fd, MAX_CLIENTS) == -1) {
    perror("listen failed");
    close(server_socket_fd);
    return 1;
  }

  printf("Server listening on port %u\n", port);

  // Get the file descriptor flags for the server socket so we can update them
  int flags = fcntl(server_socket_fd, F_GETFL);
  if (flags == -1) {
    perror("Failed to get flags for server socket fd");
    return 1;
  }

  // Update the server socket file descriptor so it runs in non-blocking mode (required for poll)
  if (fcntl(server_socket_fd, F_SETFL, flags | O_NONBLOCK)) {
    perror("Failed to set non-blocking mode on the server socket");
    return 1;
  }

  init_roomAndLobbies();

  // Set random seed based off the current time
  srand((unsigned int)time(NULL));

  // Load the word bank once for all rooms
  WordBank bank;

  // Load words
  if (!load_words("words/wordlist-eng.txt", &bank)) {
    fprintf(stderr, "Could not load words.\n");
    return 1;
  }

  // Initialize the default room and its own game
  if (!init_gameRoom(&lobbyList[0], DEFAULT_ROOM_ID, &bank)) {
    fprintf(stderr, "Could not initialize default room.\n");
    close(server_socket_fd);
    return 1;
  }

  int result = poll_worker(server_socket_fd, &bank);

  for (nfds_t i = 0; i < fds_length; i++) {
    int roomID = clientToRoomArray[i];

    // removes the client from the gameroom they're in and reopens that spot
    if (roomID != -1) {  // was the client actuall in that room?
      for (int r = 0; r < MAX_ROOMS; r++) {
        if (lobbyList[r].roomID == roomID) {
          lobbyList[r].currentPlayers--;
          break;
        }
      }
      clientToRoomArray[i] = -1;
    }

    if (fds[i].fd != -1) close(fds[i].fd);
  }

  return result;
}