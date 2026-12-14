#include "room.h"

#include <stdio.h>

int client_to_room_array[MAX_POLL_FDS];  // stores room id

int next_room_id = DEFAULT_ROOM_ID;

GameRoom lobby[MAX_ROOMS];

/**
 * Initializes all the client rooms to -1
 */
void init_rooms_and_lobby() {
  for (int i = 0; i < MAX_POLL_FDS; i++) {
    client_to_room_array[i] = -1;
  }
  for (int i = 0; i < MAX_ROOMS; i++) {
    lobby[i].active = false;
    lobby[i].current_players_count = 0;
    lobby[i].room_id = -1;

    for (int slot = 0; slot < MAX_PER_ROOM; slot++) {
      lobby[i].slots[slot] = -1;  // no one takes slot initially
    }
  }
}

/**
 * Find an active game room by its room ID.
 *
 * \param room_id The ID of the room we want to find.
 *
 * \return Pointer to the corresponding game room, or NULL if not found.
 */
GameRoom* find_room_by_id(int room_id) {
  for (int i = 0; i < MAX_ROOMS; i++) {
    if (lobby[i].active && lobby[i].room_id == room_id) {
      return &lobby[i];
    }
  }

  return NULL;
}

/**
 * Initializes a new game room
 *
 * \param room the GameRoom room we want to initialize
 * \param room_id the ID of the new room we want to initialize
 * \param bank Pointer to the current word bank being used
 *
 * \return newRoomID if successfully added the game; -1 otherwise.
 */
bool init_game_room(GameRoom* room, int room_id, const WordBank* bank) {
  if (room == NULL || bank == NULL) {
    return false;
  }
  bool init_error = !game_init(&room->game, bank);

  if (init_error) {
    room->active = false;
    return false;
  }

  room->room_id = room_id;
  room->current_players_count = 0;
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
int add_new_game_room(const WordBank* bank) {
  bool foundSlot = false;

  for (int i = 0; i < MAX_ROOMS; i++) {
    if (lobby[i].room_id == -1) {
      next_room_id++;
      init_game_room(&lobby[i], next_room_id, bank);
      foundSlot = true;
      break;
    }
  }

  if (!foundSlot) {
    printf("All the room slots are full!\n");
    return -1;
  }

  return next_room_id;
}

/**
 * Moves the client from their old room (if they were in one) to their target room
 *
 * \param slot         Index of the client in fds and client_to_room_array.
 * \param targetRoomID ID of the room we want to move to (or just -1 if they only want to exit their
 * current room)
 *
 * \return true once the move to the new room is complete, false if the room
 *         doesn't exist, is not active, or has too many people in it.
 */
bool move_client_to_room(int slot, int targetRoomID) {
  GameRoom* targetRoom = find_room_by_id(targetRoomID);

  if (targetRoom == NULL) {
    printf("The room you're trying to move to doesn't exist or isn't active\n");
    return false;
  }

  if (client_to_room_array[slot] == targetRoomID) {
    printf("Uhh moving to the same room count as success?\n");
    return true;
  }

  if (targetRoom->current_players_count >= MAX_PER_ROOM) {
    printf("The room you're trying to move to is full\n");
    return false;
  }

  int oldRoomID = client_to_room_array[slot];  // the room they're currently in
  if (oldRoomID != -1) {                       // if they were in a valid room
    GameRoom* oldRoom = find_room_by_id(oldRoomID);
    remove_client_from_room(oldRoom, slot);
  }

  targetRoom->current_players_count++;
  for (int j = 0; j < MAX_PER_ROOM; j++) {
    if (targetRoom->slots[j] == -1) {
      // Take the empty slot
      targetRoom->slots[j] = slot;
      break;
    }
  }

  client_to_room_array[slot] = targetRoomID;
  return true;
}

/**
 * Removes a client from a room and frees their slot.
 *
 * \param room The room the client is leaving, or NULL if unavailable.
 * \param client_slot Index of the client in client_to_room_array.
 */
void remove_client_from_room(GameRoom* room, int client_slot) {
  if (room != NULL) {
    for (int i = 0; i < MAX_PER_ROOM; i++) {
      if (room->slots[i] == client_slot) {
        // Mark empty
        room->slots[i] = -1;
        if (room->current_players_count > 0) {
          room->current_players_count--;
        }
        break;
      }
    }
  }

  client_to_room_array[client_slot] = -1;
}

/**
 * Returns the client's room slot (0–3), or -1 if not found.
 *
 * \param room The room the client is at, or NULL if unavailable.
 * \param client_slot  Index of the client in client_to_room_array.
 *
 * \return The client's room slot (0–3), or -1 if not found.
 */
int find_client_room_slot(const GameRoom* room, int client_slot) {
  if (client_slot < 0) return -1;

  if (room == NULL) return -1;

  for (int i = 0; i < MAX_PER_ROOM; i++) {
    if (room->slots[i] == client_slot) {
      return i;
    }
  }

  // Still can't find it
  return -1;
}

// ------------------- Notice ------------------
// THIS IS SPECIFIC TO A 4-PEOPLE GAME SO IF WE CHANGE THAT THIS HAS TO SCALE ACCORDINGLY
// Assignment will always be like this:
//
// Room slot	 Team	     Role
// 0	         Red	     Spymaster
// 1	         Red	     Guesser
// 2	         Blue	     Spymaster
// 3	         Blue	     Guesser
//
/**
 * Derives the team from a valid room slot: 0 and 1 are RED, 2 and 3 are BLUE.
 *
 * \param room_slot 0, 1, 2, 3 index into slots of a game room
 * \return RED or BLUE
 */
TileIdentity room_slot_team(int room_slot) {
  return room_slot < 2 ? RED : BLUE;
}

/**
 * Derives the role from a valid room slot: 0 and 2 are SPYMASTERs, 1 and 3  are GUESSERs.
 *
 * \param room_slot 0, 1, 2, 3 index into slots of a game room
 * \return SPYMASTER or GUESSER
 */
PlayerRole room_slot_role(int room_slot) {
  return room_slot % 2 == 0 ? SPYMASTER : GUESSER;
}
//
// ---------------- End of notice ----------------
