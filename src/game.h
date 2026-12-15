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
typedef enum { RED = 0, BLUE = 1, NEUTRAL = 2, ASSASSIN = 3 } TileIdentity;

typedef enum { WAITING_FOR_CLUE, GUESSING, GAME_OVER } TurnPhase;
typedef enum { SPYMASTER, GUESSER } PlayerRole;

typedef enum {
  CLUE_SUCCESS,
  CLUE_WRONG_PHASE,
  CLUE_WRONG_PLAYER,
  CLUE_INVALID_WORD,
  CLUE_INVALID_COUNT,
  CLUE_MATCHES_TILE
} ClueResult;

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
  /*RED or BLUE*/
  TileIdentity active_team;
  /*Waiting for clue, guessing or game over*/
  TurnPhase phase;
  /*Store clue*/
  char clue[MAX_WORD_LENGTH + 1];
  /*How many guesses the active team has remaining during their current turn*/
  int guesses_left;

  /*How many guesses till red wins*/
  int red_remaining;
  /*How many guesses till blue wins*/
  int blue_remaining;

  /*RED or BLUE team wins*/
  TileIdentity winner;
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

/**
 * Give a clue in a game
 *
 * \param game Pointer to the current game
 * \param team RED or BLUE
 * \param role Spymaster or guesser
 * \param clue String constant for the word in the clue given
 * \param count Number in the clue given
 *
 * \return a ClueResult
 */
ClueResult game_give_clue(Game* game,
                          TileIdentity team,
                          PlayerRole role,
                          const char* clue,
                          int count);
/**
 * End the current turn and switch to the opposing team.
 *
 * \param game Pointer to the current game.
 */
static void game_end_turn(Game* game);

/**
 * Process a player's guess and update the game state.
 *
 * \param game Pointer to the current game.
 * \param team Team of the player making the guess.
 * \param role Role of the player making the guess.
 * \param tile_number Tile number chosen by the player (1-25).
 *
 * \return true if the guess was accepted; false otherwise.
 */
bool game_guess(Game* game, TileIdentity team, PlayerRole role, int tile_number);

#endif