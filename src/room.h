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

void init_rooms_and_lobby();
GameRoom* find_room_by_id(int room_id);
bool init_game_room(GameRoom* room, int room_id, const WordBank* bank);
int add_new_game_room(const WordBank* bank);
bool move_client_to_room(int slot, int targetRoomID);
void remove_client_from_room(GameRoom* room, int clientSlot);
int find_client_room_slot(const GameRoom* room, int client_slot);
TileIdentity room_slot_team(int room_slot);
PlayerRole room_slot_role(int room_slot);
#endif
