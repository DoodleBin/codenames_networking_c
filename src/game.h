#ifndef CODENAMES_GAME_H
#define CODENAMES_GAME_H

#include <stdbool.h>
#include <stddef.h>

#define BOARD_SIDE 5
#define BOARD_WORDS BOARD_SIDE* BOARD_SIDE
#define MAX_WORDS 400       // increase this if a longer word list added
#define MAX_WORD_LENGTH 63  // should be sufficient for most words used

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

#endif