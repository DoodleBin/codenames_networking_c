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

// ---------- Player information ----------

/**
 * The connection slot identifies the client. The room slot determines their role.
 *
 * \param client_slot pointer to the array of fds
 * \param team what team the player is on
 * \param role the player's role
 *
 * \return the active room the player is in
 */
static GameRoom* get_player_context(int client_slot, TileIdentity* team, PlayerRole* role) {
  int fd = fds[client_slot].fd;
  int room_id = client_to_room_array[client_slot];
  GameRoom* room = room_id == -1 ? NULL : find_room_by_id(room_id);

  if (room == NULL) {
    send_message(fd, "You are not in a room.");
    return NULL;
  }

  // Find the client's position in this room
  int room_slot = find_client_room_slot(room, client_slot);
  if (room_slot == -1) {
    send_message(fd, "Could not find player in room.");
    return NULL;
  }

  *team = room_slot_team(room_slot);
  *role = room_slot_role(room_slot);
  return room;
}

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
 * \return 0 if the complete message was sent and -1 if formatting or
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
  broadcast(fds, fds_length, payload, -1, room->room_id);
}

/**
 * Formats and sends the spymaster key - example message: Key:0310120021210201201201020
 *
 * \param fd   Connected client socket.
 * \param game Initialized game to send.
 *
 * \return 0 if the send_message(fd, payload) worked and -1 if it didn't
 */
static int send_spymaster_key(int fd, const Game* game) {
  char payload[KEY_PAYLOAD_SIZE];

  memcpy(payload, KEY_PREFIX, KEY_PREFIX_LENGTH);

  for (int i = 0; i < BOARD_WORDS; i++) {
    // Convert integer identity to its corresponding character
    payload[KEY_PREFIX_LENGTH + i] = '0' + game->tiles[i].identity;
  }

  payload[KEY_PREFIX_LENGTH + BOARD_WORDS] = '\0';

  // for testing server side
  printf("Sending spymaster key to fd %d: %s\n", fd, payload);

  return send_message(fd, payload);
}

/**
 * Send the player's assigned team and role to their client.
 *
 * \param fd Connected client socket.
 * \param team Team assigned to the player.
 * \param role Role assigned to the player.
 *
 * \return 0 if success; -1 otherwise.
 */
static int send_player_assignment(int fd, TileIdentity team, PlayerRole role) {
  char response[64];
  snprintf(response, sizeof(response), "You are the %s %s.", team == RED ? "Red" : "Blue",
           role == SPYMASTER ? "spymaster" : "guesser");
  return send_message(fd, response);
}

static void prompt_turn_guesser(const GameRoom* room);
static void prompt_turn_spymaster(const GameRoom* room);

/**
 * tell the player that they are not able to start the game until more people join
 *
 * \param fd Connected client socket.
 */
static void send_waiting_for_players(int fd) {
  char response[96];
  snprintf(response, sizeof(response), "Waiting for at least %d players before play can continue.",
           MIN_PER_ROOM);
  send_message(fd, response);
}

/**
 * Resolve membership once so the board, assignment and key all refer to the same room
 *
 * \param slot connects the client to the fds array
 *
 * \return 0 if all required messages were sent and -1 if the client isn't in a room
 */
static int send_room_info(int slot) {
  TileIdentity team;
  PlayerRole role;
  GameRoom* room = get_player_context(slot, &team, &role);
  if (room == NULL) return -1;

  int fd = fds[slot].fd;
  // Reset the client's role and cached key before it draws the new room's board
  if (send_player_assignment(fd, team, role) == -1) return -1;
  if (send_game_state(fd, &room->game) == -1) return -1;

  // Only spymasters receive the private key.
  if (role == SPYMASTER) {
    if (send_spymaster_key(fd, &room->game) == -1) return -1;
  }

  if (room->game.phase != GAME_OVER && room->current_players_count < MIN_PER_ROOM) {
    send_waiting_for_players(fd);
  }
  return 0;
}

// ---------- Room commands ----------

/**
 * Both create and join finish by sending the new room's information
 *
 * \param slot connects the client to the fds array
 * \param room_id what room the player is in
 * \param action the "joined" prefix that's tacked on to the end of the print
 *
 */
static void confirm_room_entry(int slot, int room_id, const char* action) {
  char response[64];
  snprintf(response, sizeof(response), "%s Room %d.", action, room_id);

  // send_room_info also send game state and player assignment
  if (send_message(fds[slot].fd, response) == -1 || send_room_info(slot) == -1) {
    shutdown(fds[slot].fd, SHUT_RDWR);
    return;
  }

  GameRoom* room = find_room_by_id(room_id);
  if (room != NULL && room->current_players_count >= MIN_PER_ROOM &&
      room->game.phase != GAME_OVER) {
    broadcast(fds, fds_length, "Enough players have joined. Play can continue.", -1, room_id);
    prompt_turn_spymaster(room);
    prompt_turn_guesser(room);
  }
}

/**
 * Call when user wants to create a game room
 *
 * \param slot connects the client to the fds array
 * \param bank the randomized bank of words we're pulling from
 */
static void handle_create(int slot, WordBank* bank) {
  int new_room_id = add_new_game_room(bank);

  if (new_room_id == -1) {
    send_message(fds[slot].fd, "Could not create room.");
    return;
  }

  if (!move_client_to_room(slot, new_room_id)) {
    // Release the unused room slot
    GameRoom* room = find_room_by_id(new_room_id);
    if (room != NULL && room->current_players_count == 0) {
      room->active = false;
      room->room_id = -1;
    }
    send_message(fds[slot].fd, "Could not join new room.");
    return;
  }

  confirm_room_entry(slot, new_room_id, "Created and joined");
}

/**
 * Call when user wants to join a game room
 *
 * \param slot connects the client to the fds array
 * \param number room id of the room we're joining
 */
static void handle_join(int slot, const char* number) {
  char* end;
  errno = 0;
  long room_id = strtol(number, &end, 10);
  if (errno == ERANGE || end == number || *end != '\0' || room_id < 0 || room_id > INT_MAX) {
    send_message(fds[slot].fd, "Usage: join <room_id>");
    return;
  }

  if (!move_client_to_room(slot, (int)room_id)) {
    send_message(fds[slot].fd, "Room does not exist or is full.");
    return;
  }

  confirm_room_entry(slot, (int)room_id, "Joined");
}

/**
 * Call when user wants to see all rooms
 *
 * \param slot connects the client to the fds array
 */
static void handle_rooms(int slot) {
  send_message(fds[slot].fd, "Open rooms:");
  // loop through all active rooms and print them
  for (int r = 0; r < MAX_ROOMS; r++) {
    if (lobby[r].active) {
      const char* phase;
      if (lobby[r].game.phase == GAME_OVER) {
        phase = "Game over";
      } else if (lobby[r].current_players_count < MIN_PER_ROOM) {
        phase = "Waiting for players";
      } else if (lobby[r].game.phase == GUESSING) {
        phase = "Guessing";
      } else {
        phase = "Waiting for clue";
      }

      char single_room[96];
      snprintf(single_room, sizeof(single_room), "  Room %d (%d/%d) | %s", lobby[r].room_id,
               lobby[r].current_players_count, MAX_PER_ROOM, phase);
      send_message(fds[slot].fd, single_room);
    }
  }
}

// ---------- Sending clue / guess info --------

/**
 * Tells the guessers it's their turn to guess (and how)
 *
 * \param client_slot Index of the spymaster client
 * \param arguments all the text that comes after "guess ".
 */
static void prompt_turn_guesser(const GameRoom* room) {
  if (room == NULL || room->current_players_count < MIN_PER_ROOM || room->game.phase != GUESSING) {
    return;
  }

  for (int i = 0; i < MAX_PER_ROOM; i++) {
    int client_slot = room->slots[i];
    if (client_slot >= 0 && client_slot < (int)fds_length) {
      int client_fd = fds[client_slot].fd;

      if (client_fd != -1) {
        if (room_slot_role(i) == GUESSER && room_slot_team(i) == room->game.active_team) {
          send_message(client_fd, "To guess a block type: guess <block number>");
        }
      }
    }
  }
}

/**
 * Tells the spymaster it's their turn to type a clue
 *
 * \param client_slot Index of the spymaster client
 * \param arguments all the text that comes after "guess ".
 */
static void prompt_turn_spymaster(const GameRoom* room) {
  if (room == NULL || room->current_players_count < MIN_PER_ROOM ||
      room->game.phase != WAITING_FOR_CLUE) {
    return;
  }

  for (int i = 0; i < MAX_PER_ROOM; i++) {
    int client_slot = room->slots[i];

    if (client_slot >= 0 && client_slot < (int)fds_length) {
      int client_fd = fds[client_slot].fd;

      if (client_fd != -1) {
        if (room_slot_role(i) == SPYMASTER && room_slot_team(i) == room->game.active_team) {
          send_message(client_fd, "To give your clue, type: clue <word> <number>");
        }
      }
    }
  }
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

  // Get player's team, role and room
  TileIdentity team;
  PlayerRole role;
  GameRoom* room = get_player_context(client_slot, &team, &role);
  if (room == NULL) return;

  if (room->game.phase != GAME_OVER && room->current_players_count < MIN_PER_ROOM) {
    send_waiting_for_players(fd);
    return;
  }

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
      break;
  }

  // Everyone in this room needs the updated clue
  broadcast_game_state(room);
  prompt_turn_guesser(room);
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

  // Get player's team, role and room
  TileIdentity team;
  PlayerRole role;
  GameRoom* room = get_player_context(client_slot, &team, &role);
  if (room == NULL) return;

  if (room->game.phase != GAME_OVER && room->current_players_count < MIN_PER_ROOM) {
    send_waiting_for_players(fd);
    return;
  }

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
  prompt_turn_spymaster(room);

  // Announce the winner if the game has ended
  if (room->game.phase == GAME_OVER) {
    const char* winner =
        room->game.winner == RED ? "Game over! Red team wins!" : "Game over! Blue team wins!";

    broadcast(fds, fds_length, winner, -1, room->room_id);
  }
}

// ---------- Connection management ----------

/**
 * Release the room membership before making the connection slot reusable
 *
 * \param slot Index of the client in fds
 */
static void disconnect_client(int slot) {
  if (fds[slot].fd == -1) return;

  int room_id = client_to_room_array[slot];
  if (room_id != -1) {
    GameRoom* room = find_room_by_id(room_id);
    if (room != NULL) remove_client_from_room(room, slot);
  }

  close(fds[slot].fd);
  fds[slot] = (struct pollfd){.fd = -1};
  readers[slot] = (MessageReader){0};
  client_to_room_array[slot] = -1;
  printf("Client %d disconnected.\n", slot);
}

/**
 * Release the room membership before making the connection slot reusable
 *
 * \param server_socket_fd server socket file descriptor
 *
 * \return -1 only when the listener itself encounters a fatal error
 */
static int accept_client(int server_socket_fd) {
  int fd = server_socket_accept(server_socket_fd);
  if (fd == -1) {
    // Non-blocking sockets can generate errors when an operation would otherwise block
    if (errno == EAGAIN || errno == EWOULDBLOCK || errno == EINTR || errno == ECONNABORTED)
      return 0;
    perror("accept failed");
    return -1;
  }

  // Look for a slot left by a disconnected peer (== -1)
  nfds_t slot = 1;
  while (slot < fds_length && fds[slot].fd != -1) {
    slot++;
  }

  // Maxed out
  if (slot == MAX_POLL_FDS) {
    close(fd);
    return 0;
  }

  fds[slot].fd = fd;
  fds[slot].events = POLLIN;
  fds[slot].revents = 0;
  readers[slot] = (MessageReader){0};

  client_to_room_array[slot] = -1;

  // Initially place the client in the lobby
  if (send_message(fd, "Type: create, join <room number>, rooms") == -1) {
    disconnect_client(slot);
    return 0;
  }

  handle_rooms(slot);

  // Only increase the length if we added a slot at the end
  if (slot == fds_length) fds_length++;

  printf("Client connected in slot %lu.\n", (unsigned long)slot);
  return 0;
}

// ---------- Message handling -----------

/**
 * Send the message to the appropriate game and person
 *
 * \param slot    Index of the connected client in fds
 * \param message message with the sender and command
 * \param bank    Word bank of all possible words for a game
 */
static void handle_message(int slot, const char* message, WordBank* bank) {
  const char* newline = strchr(message, '\n');  // finds first newline

  // Expected message format: username\nmessage
  if (newline == NULL) {
    send_message(fds[slot].fd, "Invalid message format.");
    return;
  }

  // Skip over the username and newline
  const char* message_command = newline + 1;  // command the client typed, separate from their name

  printf("Client %lu: %s\n", (unsigned long)slot, message);

  // Client wants to create a new room
  if (strcmp(message_command, "create") == 0) {
    handle_create(slot, bank);

    // Client wants to join an existing room
  } else if (strncmp(message_command, "join ", 5) == 0) {
    handle_join(slot, message_command + 5);

    // Client wants to see all the existing rooms
  } else if (strcmp(message_command, "rooms") == 0) {
    handle_rooms(slot);

    // Client wants to give a clue
  } else if (strncmp(message_command, "clue ", 5) == 0) {
    handle_clue(slot, message_command + 5);

    // Client wants to guess a tile
  } else if (strncmp(message_command, "guess ", 6) == 0) {
    handle_guess(slot, message_command + 6);

    // Missing command arguments for clue or guess
  } else if (strcmp(message_command, "clue") == 0) {
    send_message(fds[slot].fd, "Usage: clue <word> <count>");
  } else if (strcmp(message_command, "guess") == 0) {
    send_message(fds[slot].fd, "Usage: guess <tile_number>");

    // Otherwise, treat the input as a normal chat message
  } else {
    broadcast(fds, fds_length, message, -1, client_to_room_array[slot]);
  }
}

// ---------- Server event loop ----------

/**
 * Runs the event loop poll - accepts clients and handles incoming messages
 *
 * Adapted from p2pchat lab
 *
 * \param server_socket_fd  list of our file descriptors
 * \param bank    Word bank of all possible words for a game
 *
 * \return 0 when we exit normally and 1 if it fails
 */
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

        // Handle message
        if (status == MESSAGE_READY) {
          handle_message(i, readers[i].body, bank);

          // Reset the reader for the next message
          readers[i] = (MessageReader){0};
          continue;

          // Keep the partial message and check the next client
        } else if (status == MESSAGE_PENDING) {
          if (!(fds[i].revents & (POLLHUP | POLLERR))) continue;

          // Handle error
        } else if (status == MESSAGE_ERROR) {
          perror("receive_message failed");
        }
      }

      disconnect_client(i);
    }

    // Now check to see if we have a waiting new client. The server socket is always at
    // index zero.
    if (fds[0].revents & (POLLERR | POLLHUP | POLLNVAL)) {
      fprintf(stderr, "Listening socket failed.\n");
      return 1;
    }

    if ((fds[0].revents & POLLIN) && accept_client(server_socket_fd) == -1) return 1;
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

  for (nfds_t i = 1; i < fds_length; i++) {
    disconnect_client(i);
  }
  close(server_socket_fd);
  return result;
}
