#ifndef CODENAMES_ROOM_H
#define CODENAMES_ROOM_H

#include "game.h"

#define MAX_CLIENTS 32
#define MAX_POLL_FDS (MAX_CLIENTS + 1)  // clients plus listening socket
#define MIN_PER_ROOM 4                  // minimum players required for play
#define MAX_PER_ROOM 4                  // room capacity
#define MAX_ROOMS 5
#define DEFAULT_ROOM_ID 0

/**
 * The type of a game room
 */
typedef struct {
  int room_id;
  int current_players_count;
  int slots[MAX_PER_ROOM];  // store client slot ids; -1 for empty slot
  Game game;
  bool active;
} GameRoom;

extern int client_to_room_array[MAX_POLL_FDS];
extern GameRoom lobby[MAX_ROOMS];

/**
 * initialize all the client to room matches
 */
void init_rooms_and_lobby();

/**
 * Find a game room that's active right now using ID.
 *
 * \param room_id the room we're looking for
 *
 * \return the game room we found
 */
GameRoom* find_room_by_id(int room_id);

/**
 * Initialize a GameRoom and the board state.
 *
 * \param room    GameRoom we need to initialize.
 * \param room_id the room id we're going to assign this new room
 * \param bank    Word bank we used to generate the words for our board
 *
 * \return true if the room and game worked and false otherwise
 */
bool init_game_room(GameRoom* room, int room_id, const WordBank* bank);

/**
 * Adds a new game room to the lobby and calls init_game_room
 *
 * \param bank Word bank we used to generate the words for our board
 *
 * \return The id of the room that we added if it worked and -1 if we were unable to add it
 */
int add_new_game_room(const WordBank* bank);

/**
 * move the person from one room to their target room
 *
 * \param slot         Index of the client in fds
 * \param targetRoomID if of the room the client wants to move to
 *
 * \return true if the moved worked and false if the room is missing, inactive, or it was full
 */
bool move_client_to_room(int slot, int targetRoomID);

/**
 * Removed the client from the room and frees up that space for another client
 *
 * \param room       the if of the client's current room
 * \param clientSlot Index of the client in client_to_room_array
 */
void remove_client_from_room(GameRoom* room, int clientSlot);

/**
 * Find a client's index slot in a room
 *
 * \param room        Room we're searching
 * \param client_slot Index of the client in client_to_room_array.
 *
 * \return The room slot index that the client is in, or -1 if we didnt find one
 */
int find_client_room_slot(const GameRoom* room, int client_slot);

/**
 * figure out what the player's team is based on their slot in the room
 *
 * \param room_slot Seat index inside of the client's room
 *
 * \return red or blue, whichever team they're on.
 */
TileIdentity room_slot_team(int room_slot);

/**
 * figure out what the player's role is based on their slot in the room
 *
 * \param room_slot Seat index inside of the client's room
 *
 * \return spymaster or guesser, whichever they are assigned
 */
PlayerRole room_slot_role(int room_slot);
#endif
