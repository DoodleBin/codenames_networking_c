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
  assert(path != NULL && path[0] != '\0');

  // Open the file in read mode
  FILE* file = fopen(path, "r");

  // Check if file opened successfully
  if (file == NULL) {
    perror("Error in load_words when fopen");
    return false;
  }

  // Read the file line by line into a buffer
  char buffer[256];
  while (fgets(buffer, sizeof(buffer), file) != NULL) {
    printf("%s", buffer);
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
bool pick_words(const WordBank* bank, const char* board[BOARD_WORDS]);