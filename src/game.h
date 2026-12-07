#ifndef CODENAMES_GAME_H
#define CODENAMES_GAME_H

#include <stdbool.h>
#include <stddef.h>

#define BOARD_SIDE 5
#define BOARD_WORDS BOARD_SIDE* BOARD_SIDE
#define MAX_WORDS 400       // increase this if a longer word list added
#define MAX_WORD_LENGTH 63  // should be sufficient for most words used

/**
 * Tile's identity or answer key.
 */
typedef enum { RED, BLUE, NEUTRAL, ASSASSIN } TileIdentity;

/**
 * The type of a tile on the board game
 */
typedef struct {
  /*The word it holds*/
  const char* word;
  /*The identity or answer key it holds*/
  TileIdentity identity;
  /*Whether we have revealed the identity to players in a game*/
  bool revealed;
} Tile;

/**
 * The type of a game
 */
typedef struct {
  /*A flat array of BOARD_WORDS number of tiles*/
  Tile tiles[BOARD_WORDS];
} Game;

/**
 * The type of a word bank that a game uses.
 */
typedef struct {
  /*An array of words, +1 is for null terminator*/
  char words[MAX_WORDS][MAX_WORD_LENGTH + 1];
  /*How many are we storing*/
  size_t count;
} WordBank;

/**
 * Main function to initialize a game play
 *
 * \param game Pointer to the current game
 * \param bank Pointer to the current word bank being used
 *
 * \return true if successfully init the game; false otherwise.
 */
bool game_init(Game* game, const WordBank* bank);

/**
 * Helper function to read a txt file from path and store into a word bank.
 *
 * \param path The specified path to read from
 * \param bank Pointer to a word bank to store read words from the file
 *
 * \return true if successfully loaded words into bank; false otherwise.
 */
bool load_words(const char* path, WordBank* bank);

/**
 * Helper function to randomly select enough words for one game.
 *
 * \param bank Pointer to the word bank we're using for this game
 * \param board Pointer to an array of words to be picked
 *
 * \return true if successfully randomly picked words into board; false otherwise.
 */
bool pick_words(const WordBank* bank, const char* board[BOARD_WORDS]);

/**
 * Main function to initialize a game play
 *
 * \param game Pointer to the current game
 * \param bank Pointer to the current word bank being used
 *
 * \return true if successfully init the game; false otherwise.
 */
bool game_init(Game* game, const WordBank* bank);

/**
 * Reveal a tile in a game
 *
 * \param game Pointer to the current game
 * \param tile_number Represents the tile the player chose
 *
 * \return true if successfully revealed tile; false otherwise.
 */
bool game_reveal_tile(Game* game, int tile_number);

#endif