#ifndef CODENAMES_ROOM_H
#define CODENAMES_ROOM_H

#include "game.h"

#define MAX_CLIENTS 32
#define MAX_POLL_FDS (MAX_CLIENTS + 1)  // clients plus listening socket
#define MAX_PER_ROOM 4
#define MAX_ROOMS 5
#define DEFAULT_ROOM_ID 0

/**
 * The type of a game room
 */
typedef struct {
  int roomID;
  int currentPlayers;
  int slots[MAX_PER_ROOM];  // store client slot ids; -1 for empty slot
  Game game;
  bool active;
} GameRoom;

extern int clientToRoomArray[MAX_POLL_FDS];
extern GameRoom lobbyList[MAX_ROOMS];

void init_roomAndLobbies();
GameRoom* findRoom(int roomID);
bool init_gameRoom(GameRoom* room, int roomID, const WordBank* bank);
int addNewGameRoom(const WordBank* bank);
bool moveClientToRoom(int slot, int targetRoomID);
void removeClientFromRoom(GameRoom* room, int clientSlot);

#endif
