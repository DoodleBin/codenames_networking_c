#include <errno.h>
#include <fcntl.h>
#include <limits.h>
#include <poll.h>
#include <stdbool.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <sys/socket.h>
#include <time.h>
#include <unistd.h>

#include "game.h"
#include "message.h"
#include "protocol.h"
#include "room.h"
#include "socket.h"

#define KEY_PREFIX "KEY:"
#define KEY_PREFIX_LENGTH (sizeof(KEY_PREFIX) - 1)
#define KEY_PAYLOAD_SIZE (KEY_PREFIX_LENGTH + BOARD_WORDS + 1)

// ---------- Server state ----------

static struct pollfd fds[MAX_POLL_FDS];
static MessageReader readers[MAX_POLL_FDS];
static nfds_t fds_length = 1;  // initially, only fds[0] is in use

// ---------- Sending messages ----------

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
                      int room_id) {
  // if the client isn't in any room they're not able to send messages to anyone
  if (room_id == -1) {
    return;
  }

  // Start from 1 because 0 is the server, not an actual peer
  for (nfds_t i = 1; i < fds_length; i++) {
    int curr_fd = fds[i].fd;

    // Skip disconnected peer or skip_fd (probably the one sending this message)
    if (curr_fd == -1 || curr_fd == skip_fd) continue;
    if (client_to_room_array[i] != room_id) continue;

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

/**
 * Broadcast the current game state to everyone in a room.
 *
 * Design choice: everyone see the same game state. Spymaster get sent a key map from the beginning
 * and see this same game state as guessers.
 *
 * \param room Pointer to the room whose game state has changed.
 */
static void broadcast_game_state(const GameRoom* room) {
  char payload[MAX_MESSAGE_LENGTH + 1];

  // Format the game state once for everyone
  if (format_game_state(&room->game, payload, sizeof(payload)) == -1) {
    perror("format_game_state failed");
    return;
  }

  // Broadcast to everyone in the room, including the sender
  broadcast(fds, fds_length, payload, -1, room->room_id);  // -1 to skip no one
}

// example message KEY:0310120021210201201201020
// see mapping in game.h enum
static int send_spymaster_key(int fd, const Game* game) {
  char payload[KEY_PAYLOAD_SIZE];

  memcpy(payload, KEY_PREFIX, KEY_PREFIX_LENGTH);

  for (int i = 0; i < BOARD_WORDS; i++) {
    // Convert integer identity to its corresponding character
    payload[KEY_PREFIX_LENGTH + i] =
        '0' + game->tiles[i].identity;  // because raw int 0 is null term
  }

  payload[KEY_PREFIX_LENGTH + BOARD_WORDS] = '\0';

  // for testing server side
  printf("Sending spymaster key to fd %d: %s\n", fd, payload);

  return send_message(fd, payload);
}

/**
 * Send the player team and role to a specific connected client.
 * This is a to simply send a text on the UI to announce "You are the Red Spymaster", etc.
 * The role assignment is predetermined by the player's room slot and done in the server side.
 *
 * \param fd   Connected client socket.
 * \param room The game room this client is in.
 * \param client_slot Index of the client in client_to_room_array.
 *
 * \return 0 if success; -1 otherwise.
 */
static int send_player_assignment(int fd, const GameRoom* room, int client_slot) {
  int room_slot = find_client_room_slot(room, client_slot);
  if (room_slot == -1) {
    return -1;
  }

  // Derive team and role for this player
  TileIdentity team = room_slot_team(room_slot);
  PlayerRole role = room_slot_role(room_slot);

  // Write the announcement
  char response[64];
  snprintf(response, sizeof(response), "You are the %s %s.", team == RED ? "Red" : "Blue",
           role == SPYMASTER ? "spymaster" : "guesser");

  // Send to the client of this player so they know who they are
  if (send_message(fd, response) == -1) return -1;

  // Only spymasters receive the secret key
  if (role == SPYMASTER) {
    return send_spymaster_key(fd, &room->game);
  }

  return 0;
}

// ---------- Game commands ----------

/**
 * Handle a clue command from a connected client.
 *
 * Expected command: clue <word> <count>
 *
 * \param client_slot Index of the client in fds.
 * \param arguments Everything after "clue ".
 */
static void handle_clue(int client_slot, const char* arguments) {
  int fd = fds[client_slot].fd;

  // Find the client's current room
  int room_id = client_to_room_array[client_slot];
  GameRoom* room = find_room_by_id(room_id);

  if (room == NULL) {
    send_message(fd, "You are not in a room.");
    return;
  }

  // Find the client's position in this room
  int room_slot = find_client_room_slot(room, client_slot);
  if (room_slot == -1) {
    send_message(fd, "Could not find player in room.");
    return;
  }

  // Derive team and role
  TileIdentity team = room_slot_team(room_slot);
  PlayerRole role = room_slot_role(room_slot);

  // Separate the clue word from the count
  const char* space = strchr(arguments, ' ');

  if (space == NULL) {
    send_message(fd, "Usage: clue <word> <count>");
    return;
  }

  size_t length = space - arguments;

  if (length == 0 || length > MAX_WORD_LENGTH) {
    send_message(fd, "Invalid clue word.");
    return;
  }

  // Copy the clue into a null-terminated string
  char clue[MAX_WORD_LENGTH + 1];
  memcpy(clue, arguments, length);
  clue[length] = '\0';

  // Parse the clue count
  const char* number = space + 1;
  char* end;

  errno = 0;
  long count = strtol(number, &end, 10);

  if (errno == ERANGE || end == number || *end != '\0' || count < 1 || count > BOARD_WORDS) {
    send_message(fd, "Invalid clue count.");
    return;
  }

  // Let the game engine validate and process the clue
  ClueResult result = game_give_clue(&room->game, team, role, clue, (int)count);

  // Send the appropriate message to whoever send this clue
  switch (result) {
    case CLUE_WRONG_PHASE:
      send_message(fd, "A clue has already been given this turn.");
      return;

    case CLUE_WRONG_PLAYER:
      send_message(fd, "Only the active team's spymaster can give a clue.");
      return;

    case CLUE_INVALID_WORD:
      send_message(fd, "Your clue must be a single valid word.");
      return;

    case CLUE_INVALID_COUNT:
      send_message(fd, "Invalid clue count.");
      return;

    case CLUE_MATCHES_TILE:
      send_message(fd, "Your clue cannot match an unrevealed word on the board.");
      return;

    case CLUE_SUCCESS:
      broadcast_game_state(room);
      return;
  }

  // Everyone in this room needs the updated clue
  broadcast_game_state(room);
}

/**
 * Handle a guess command from a connected client.
 *
 * Expected command: guess <tile_number>
 *
 * \param client_slot Index of the client in fds.
 * \param arguments Everything after "guess ".
 */
static void handle_guess(int client_slot, const char* arguments) {
  int fd = fds[client_slot].fd;

  // Find the client's current room
  int room_id = client_to_room_array[client_slot];
  GameRoom* room = find_room_by_id(room_id);

  if (room == NULL) {
    send_message(fd, "You are not in a room.");
    return;
  }

  // Find the client's position in this room
  int room_slot = find_client_room_slot(room, client_slot);
  if (room_slot == -1) {
    send_message(fd, "Could not find player in room.");
    return;
  }

  // Derive team and role
  TileIdentity team = room_slot_team(room_slot);
  PlayerRole role = room_slot_role(room_slot);

  // Parse the tile number
  char* end;

  errno = 0;
  long tile_number = strtol(arguments, &end, 10);

  if (errno == ERANGE || end == arguments || *end != '\0' || tile_number < 1 ||
      tile_number > BOARD_WORDS) {
    send_message(fd, "Usage: guess <tile_number>");
    return;
  }

  // Let the game engine validate and process the guess
  GuessResult result = game_guess(&room->game, team, role, (int)tile_number);

  // Send the appropriate message to whoever send this guess
  switch (result) {
    case GUESS_GAME_OVER:
      send_message(fd, "The game is already over.");
      return;

    case GUESS_WRONG_PHASE:
      send_message(fd, "Wait for your spymaster to give a clue.");
      return;

    case GUESS_WRONG_PLAYER:
      send_message(fd, "Only the active team's guesser can guess.");
      return;

    case GUESS_NONE_LEFT:
      send_message(fd, "You have no guesses remaining.");
      return;

    case GUESS_INVALID_TILE:
      send_message(fd, "Please choose a tile between 1 and 25.");
      return;

    case GUESS_ALREADY_REVEALED:
      send_message(fd, "That tile has already been revealed. Try another tile.");
      return;

    case GUESS_SUCCESS:
      break;
  }

  // Broadcast the updated board to everyone in the room
  broadcast_game_state(room);

  // Announce the winner if the game has ended
  if (room->game.phase == GAME_OVER) {
    const char* winner =
        room->game.winner == RED ? "Game over! Red team wins!" : "Game over! Blue team wins!";

    broadcast(fds, fds_length, winner, -1, room->room_id);
  }
}

// ---------- Server event loop ----------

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
          const char* message = readers[i].body;  // whole line of text from client (name + message)
          char* newline = strchr(message, '\n');  // finds first newline

          // Expected message format: username\nmessage
          if (newline == NULL) {
            send_message(fds[i].fd, "Invalid message format.");
            readers[i] = (MessageReader){0};
            continue;
          }

          // Skip over the username and newline
          const char* messageCommand =
              newline + 1;  // command the client typed, separate from their name

          printf("Client %lu: %s\n", (unsigned long)i, message);

          // Client wants to create a new room
          if (strcmp(messageCommand, "create") == 0) {
            int new_room_id = add_new_game_room(bank);

            if (new_room_id == -1) {
              send_message(fds[i].fd, "Could not create room.");
            } else if (!move_client_to_room(i, new_room_id)) {
              send_message(fds[i].fd, "Could not join new room.");

              // Release the unused room slot
              GameRoom* room = find_room_by_id(new_room_id);
              if (room != NULL && room->current_players_count == 0) {
                room->active = false;
                room->room_id = -1;
              }
            } else {
              GameRoom* room = find_room_by_id(new_room_id);

              char response[64];
              snprintf(response, sizeof(response), "Created and joined Room %d.", new_room_id);

              send_message(fds[i].fd, response);
              send_game_state(fds[i].fd, &room->game);
              send_player_assignment(fds[i].fd, room, i);
            }

            // Client wants to join an existing room
          } else if (strncmp(messageCommand, "join ", 5) == 0) {
            const char* number = messageCommand + 5;
            char* end;

            errno = 0;
            long targetRoomID = strtol(number, &end, 10);

            if (errno == ERANGE || end == number || *end != '\0' || targetRoomID < 0 ||
                targetRoomID > INT_MAX) {
              send_message(fds[i].fd, "Usage: join <room_id>");
            } else if (move_client_to_room(i, (int)targetRoomID)) {
              GameRoom* room = find_room_by_id((int)targetRoomID);

              char response[64];
              snprintf(response, sizeof(response), "Joined Room %d.", room->room_id);

              send_message(fds[i].fd, response);
              send_game_state(fds[i].fd, &room->game);
              send_player_assignment(fds[i].fd, room, i);

            } else {
              send_message(fds[i].fd, "Room does not exist or is full.");
            }

            // Client wants to see all the existing rooms
          } else if (strcmp(messageCommand, "rooms") == 0) {
            send_message(fds[i].fd, "Open rooms:");
            // loop through all active rooms and print them
            for (int r = 0; r < MAX_ROOMS; r++) {
              if (lobby[r].active) {
                char singleRoom[64];
                snprintf(singleRoom, sizeof(singleRoom), "  Room %d (%d/%d)", lobby[r].room_id,
                         lobby[r].current_players_count, MAX_PER_ROOM);
                send_message(fds[i].fd, singleRoom);
              }
            }

            // Client wants to give a clue
          } else if (strncmp(messageCommand, "clue ", 5) == 0) {
            handle_clue(i, messageCommand + 5);

            // Client wants to guess a tile
          } else if (strncmp(messageCommand, "guess ", 6) == 0) {
            handle_guess(i, messageCommand + 6);

            // Missing command arguments for clue or guess
          } else if (strcmp(messageCommand, "clue") == 0) {
            send_message(fds[i].fd, "Usage: clue <word> <count>");
          } else if (strcmp(messageCommand, "guess") == 0) {
            send_message(fds[i].fd, "Usage: guess <tile_number>");

            // Otherwise, treat the input as a normal chat message
          } else {
            int room_id = client_to_room_array[i];

            broadcast(fds, fds_length, message, -1, room_id);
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

      int room_id = client_to_room_array[i];
      if (room_id != -1) {
        remove_client_from_room(find_room_by_id(room_id), i);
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

      client_to_room_array[slot] = -1;

      // Initially place the client in the default room
      if (move_client_to_room(slot, DEFAULT_ROOM_ID)) {
        GameRoom* room = find_room_by_id(DEFAULT_ROOM_ID);

        if (send_game_state(fd, &room->game) == -1) {
          perror("send_game_state failed");
          remove_client_from_room(room, slot);
          close(fd);
          fds[slot].fd = -1;
          continue;
        }

        if (send_player_assignment(fd, room, slot) == -1) {
          perror("send_player_assignment failed");
          remove_client_from_room(room, slot);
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

  init_rooms_and_lobby();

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
  if (!init_game_room(&lobby[0], DEFAULT_ROOM_ID, &bank)) {
    fprintf(stderr, "Could not initialize default room.\n");
    close(server_socket_fd);
    return 1;
  }

  int result = poll_worker(server_socket_fd, &bank);

  for (nfds_t i = 0; i < fds_length; i++) {
    int room_id = client_to_room_array[i];

    // removes the client from the gameroom they're in and reopens that spot
    if (room_id != -1) {  // was the client actuall in that room?
      remove_client_from_room(find_room_by_id(room_id), i);
    }

    if (fds[i].fd != -1) close(fds[i].fd);
  }

  return result;
}