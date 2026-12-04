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
bool pick_words(const WordBank* bank, const char* board[BOARD_WORDS]);