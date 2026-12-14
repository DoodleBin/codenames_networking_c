#include "room.h"

#include <stdio.h>

int clientToRoomArray[MAX_POLL_FDS];  // stores room id

int nextRoomID = DEFAULT_ROOM_ID;

GameRoom lobbyList[MAX_ROOMS];

/**
 * Initializes all the client rooms to -1
 */
void init_roomAndLobbies() {
  for (int i = 0; i < MAX_POLL_FDS; i++) {
    clientToRoomArray[i] = -1;
  }
  for (int i = 0; i < MAX_ROOMS; i++) {
    lobbyList[i].active = false;
    lobbyList[i].currentPlayers = 0;
    lobbyList[i].roomID = -1;

    for (int slot = 0; slot < MAX_PER_ROOM; slot++) {
      lobbyList[i].slots[slot] = -1;  // no one takes slot initially
    }
  }
}

/**
 * Find an active game room by its room ID.
 *
 * \param roomID The ID of the room we want to find.
 *
 * \return Pointer to the corresponding game room, or NULL if not found.
 */
GameRoom* findRoom(int roomID) {
  for (int i = 0; i < MAX_ROOMS; i++) {
    if (lobbyList[i].active && lobbyList[i].roomID == roomID) {
      return &lobbyList[i];
    }
  }

  return NULL;
}

/**
 * Initializes a new game room
 *
 * \param room the GameRoom room we want to initialize
 * \param roomID the ID of the new room we want to initialize
 * \param bank Pointer to the current word bank being used
 *
 * \return newRoomID if successfully added the game; -1 otherwise.
 */
bool init_gameRoom(GameRoom* room, int roomID, const WordBank* bank) {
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
  for (int slot = 0; slot < MAX_PER_ROOM; slot++) {
    room->slots[slot] = -1;  // no one takes slot initially
  }
  return true;
}

/**
 * Finds free slot in lobby list and adds new game - calls init_gameRoom
 *
 * \param bank Pointer to the current word bank being used
 *
 * \return newRoomID if successfully added the game; -1 otherwise.
 */
int addNewGameRoom(const WordBank* bank) {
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
 * Moves the client from their old room (if they were in one) to their target room
 *
 * \param slot         Index of the client in fds and clientToRoomArray.
 * \param targetRoomID ID of the room we want to move to (or just -1 if they only want to exit their
 * current room)
 *
 * \return true once the move to the new room is complete, false if the room
 *         doesn't exist, is not active, or has too many people in it.
 */
bool moveClientToRoom(int slot, int targetRoomID) {
  GameRoom* targetRoom = findRoom(targetRoomID);

  if (targetRoom == NULL) {
    printf("The room you're trying to move to doesn't exist or isn't active\n");
    return false;
  }

  if (clientToRoomArray[slot] == targetRoomID) {
    printf("Uhh moving to the same room count as success?\n");
    return true;
  }

  if (targetRoom->currentPlayers >= MAX_PER_ROOM) {
    printf("The room you're trying to move to is full\n");
    return false;
  }

  int oldRoomID = clientToRoomArray[slot];  // the room they're currently in
  if (oldRoomID != -1) {                    // if they were in a valid room
    GameRoom* oldRoom = findRoom(oldRoomID);
    removeClientFromRoom(oldRoom, slot);
  }

  targetRoom->currentPlayers++;
  for (int j = 0; j < MAX_PER_ROOM; j++) {
    if (targetRoom->slots[j] == -1) {
      // Take the empty slot
      targetRoom->slots[j] = slot;
      break;
    }
  }

  clientToRoomArray[slot] = targetRoomID;
  return true;
}

/**
 * Removes a client from a room and frees their slot.
 *
 * \param room The room the client is leaving, or NULL if unavailable.
 * \param clientSlot Index of the client in clientToRoomArray.
 */
void removeClientFromRoom(GameRoom* room, int clientSlot) {
  if (room != NULL) {
    for (int i = 0; i < MAX_PER_ROOM; i++) {
      if (room->slots[i] == clientSlot) {
        // Mark empty
        room->slots[i] = -1;
        if (room->currentPlayers > 0) {
          room->currentPlayers--;
        }
        break;
      }
    }
  }

  clientToRoomArray[clientSlot] = -1;
}
