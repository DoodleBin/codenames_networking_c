#include "game.h"

#include <assert.h>
#include <ctype.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>

/**
 * Helper function to read a txt file from path and store into a word bank.
 *
 * \param path The specified path to read from
 * \param bank Pointer to a word bank to store read words from the file
 *
 * \return true if successfully loaded words into bank; false otherwise.
 */
bool load_words(const char* path, WordBank* bank) {
  // Haven't load any word yet
  bank->count = 0;

  // Path should not be NULL or empty
  if (path == NULL || path[0] == '\0') return false;

  // Open the file in read mode
  FILE* file = fopen(path, "r");

  // Check if file opened successfully
  if (file == NULL) {
    perror("Error in load_words when fopen");
    return false;
  }

  // Read the file line by line into a buffer until EOF or out of space
  char buffer[256];
  while (bank->count < MAX_WORDS && fgets(buffer, sizeof(buffer), file) != NULL) {
    // Trim trailing whitespace and newline
    // isspace checks for space, newline, tab, etc.

    char* word = buffer;

    // Skip through pre-trailing whitespace
    while (isspace((unsigned char)*word)) {
      word++;
    }

    // Replace any trailing whitespace with null terminator
    // The word is properly null-terminated
    size_t length = strlen(word);
    while (length > 0 && isspace((unsigned char)word[length - 1])) {
      word[--length] = '\0';
    }

    // Skip an empty word
    if (length == 0) continue;

    // Skip word that runs too long
    if (length > MAX_WORD_LENGTH) continue;

    // Assume the input word list is valid and we don't handle duplicates

    strcpy(bank->words[bank->count], word);
    bank->count++;
  }

  // Close the file
  fclose(file);
  return true;
}

/**
 * Helper function to randomly select enough words for one game.
 *
 * \param bank Pointer to the word bank we're using for this game
 * \param board Pointer to an array of words to be picked
 *
 * \return true if successfully randomly picked words into board; false otherwise.
 */
bool pick_words(const WordBank* bank, const char* board[BOARD_WORDS]) {
  // bank->count should have enough of words to fill a board that needs BOARD_WORDS words
  if (bank->count < BOARD_WORDS) return false;

  // https://community.spiceworks.com/t/select-random-words-from-the-list/827747
  // Strategy to pick randomly without replacement:
  //   - shuffle a copy of the index/pointer array using Fisher-Yates algo
  //      1. Start at index i = n - 1 down to 1.
  //      2. Pick a random integer j such that 0 <= j <= i (inclusive).
  //      3. Swap the elements at index i and index j.
  //      4. Decrement i and repeat until i reaches 1
  //   - take the first BOARD_WORDS element

  size_t indices[MAX_WORDS];
  for (size_t i = 0; i < bank->count; i++) {
    indices[i] = i;
  }

  for (size_t i = 0; i < BOARD_WORDS; i++) {
    // Positions before i have already been picked
    size_t j = i + (size_t)rand() % (bank->count - i);
    size_t chosen = indices[j];

    // Swap
    indices[j] = indices[i];
    indices[i] = chosen;

    board[i] = bank->words[chosen];
  }

  return true;
}

/**
 * Main function to initialize a game play
 *
 * \param game Pointer to the current game
 * \param bank Pointer to the current word bank being used
 *
 * \return true if successfully init the game; false otherwise.
 */
bool game_init(Game* game, const WordBank* bank) {
  // Call pick_words
  const char* words[BOARD_WORDS];
  if (!pick_words(bank, words)) return false;

  TileIdentity identities[BOARD_WORDS] = {
      RED,     RED,     RED,     RED,     RED,     RED,     RED,     RED,  RED,
      BLUE,    BLUE,    BLUE,    BLUE,    BLUE,    BLUE,    BLUE,    BLUE, NEUTRAL,
      NEUTRAL, NEUTRAL, NEUTRAL, NEUTRAL, NEUTRAL, NEUTRAL, ASSASSIN};
  // Assign random identities
  // 9 red, 8 blue, 7 neutral, and 1 assassin
  for (size_t i = 0; i < BOARD_WORDS; i++) {
    // Pick one of the remaining identities and move it into position i
    size_t j = i + (size_t)rand() % (BOARD_WORDS - i);
    TileIdentity chosen = identities[j];
    identities[j] = identities[i];
    identities[i] = chosen;

    game->tiles[i].word = words[i];
    game->tiles[i].identity = chosen;

    // All tile's revealed should be false
    game->tiles[i].revealed = false;
  }

  // Red starts first
  game->active_team = RED;
  game->phase = WAITING_FOR_CLUE;

  // No clue has been given yet
  game->clue[0] = '\0';
  game->guesses_left = 0;

  // Initial number of words for each team
  game->red_remaining = 9;  // because red starts first
  game->blue_remaining = 8;

  // No winner yet
  game->winner = NEUTRAL;

  return true;
}

/**
 * Reveal a tile in a game
 *
 * \param game Pointer to the current game
 * \param tile_number Represents the tile the player chose
 *
 * \return a GuessResult
 */
static GuessResult game_reveal_tile(Game* game, int tile_number) {
  if (tile_number < 1 || tile_number > BOARD_WORDS) return GUESS_INVALID_TILE;

  Tile* tile = &game->tiles[tile_number - 1];
  if (tile->revealed) return GUESS_ALREADY_REVEALED;

  tile->revealed = true;
  return GUESS_SUCCESS;
}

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
                          int count) {
  // Make sure a clue is given during valid time
  if (game->phase != WAITING_FOR_CLUE) return CLUE_WRONG_PHASE;
  if (team != game->active_team || role != SPYMASTER) return CLUE_WRONG_PLAYER;
  if (clue == NULL) return CLUE_INVALID_WORD;
  if (count < 1 || count > BOARD_WORDS) return CLUE_INVALID_COUNT;

  size_t length = strlen(clue);
  if (length == 0 || length > MAX_WORD_LENGTH) return CLUE_INVALID_WORD;

  // A clue must be one word
  for (size_t i = 0; i < length; i++) {
    if (isspace((unsigned char)clue[i])) return CLUE_INVALID_WORD;
  }

  // A clue cannot match any unrevealed word on the board
  for (int i = 0; i < BOARD_WORDS; i++) {
    const Tile* tile = &game->tiles[i];

    // strcasecmp ignores capitalization
    if (!tile->revealed && strcasecmp(clue, tile->word) == 0) {
      return CLUE_MATCHES_TILE;
    }
  }

  // All checks passed, so we can update the turn
  memcpy(game->clue, clue, length + 1);
  game->guesses_left = count;
  game->phase = GUESSING;
  return CLUE_SUCCESS;
}

/**
 * End the current turn and switch to the opposing team.
 *
 * \param game Pointer to the current game.
 */
static void game_end_turn(Game* game) {
  // Switch the active team
  game->active_team = game->active_team == RED ? BLUE : RED;

  // Reset the current clue and guess allowance
  game->clue[0] = '\0';
  game->guesses_left = 0;

  // Wait for the next spymaster to give a clue
  game->phase = WAITING_FOR_CLUE;
}

/**
 * Process a player's guess and update the game state.
 *
 * \param game Pointer to the current game.
 * \param team Team of the player making the guess.
 * \param role Role of the player making the guess.
 * \param tile_number Tile number chosen by the player (1-25).
 *
 * \return a GuessResult
 */
GuessResult game_guess(Game* game, TileIdentity team, PlayerRole role, int tile_number) {
  // Make sure the player is allowed to guess
  if (game->phase == GAME_OVER) return GUESS_GAME_OVER;
  if (game->phase != GUESSING) return GUESS_WRONG_PHASE;
  if (team != game->active_team || role != GUESSER) return GUESS_WRONG_PLAYER;
  if (game->guesses_left <= 0) return GUESS_NONE_LEFT;

  // Validate and reveal the chosen tile
  GuessResult result = game_reveal_tile(game, tile_number);
  if (result != GUESS_SUCCESS) return result;

  Tile* tile = &game->tiles[tile_number - 1];
  game->guesses_left--;

  // Revealing the assassin immediately loses the game
  if (tile->identity == ASSASSIN) {
    game->winner = team == RED ? BLUE : RED;
    game->phase = GAME_OVER;
    return GUESS_SUCCESS;
  }

  // Update the number of remaining words for either team
  if (tile->identity == RED) {
    game->red_remaining--;
  } else if (tile->identity == BLUE) {
    game->blue_remaining--;
  }

  // Check if either team has won
  if (game->red_remaining == 0 || game->blue_remaining == 0) {
    game->winner = game->red_remaining == 0 ? RED : BLUE;
    game->phase = GAME_OVER;
    return GUESS_SUCCESS;
  }

  // End the turn if the guess was incorrect or no guesses remain
  if (tile->identity != team || game->guesses_left == 0) {
    game_end_turn(game);
  }

  return GUESS_SUCCESS;
}
