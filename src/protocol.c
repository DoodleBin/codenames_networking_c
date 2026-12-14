#include "protocol.h"

#include <errno.h>
#include <stdio.h>
#include <string.h>

/**
 * Format a game as a null-terminated STATE message.
 *
 * Format:
 *   STATE <active_team> <phase> <guesses_left>\n
 *   <clue>\n
 *   <tile_number> <revealed> <visible_identity> <word>\n
 *
 * Includes exactly BOARD_WORDS tile lines, numbered starting at 1.
 * An empty clue produces a blank line. Unrevealed tile identities
 * are represented as -1, giving every recipient the guesser's view.
 *
 * This function only formats text; it does not send anything.
 *
 * \param game     Initialized game to describe.
 * \param payload  Destination buffer.
 * \param capacity Total buffer size, including space for '\0'.
 *
 * \return Number of payload bytes, excluding '\0', on success.
 *         Returns -1 with errno set to EINVAL for invalid arguments
 *         or EMSGSIZE if the buffer is too small.
 *         On failure, payload may contain incomplete output.
 */
int format_game_state(const Game* game, char* payload, size_t capacity) {
  if (game == NULL || payload == NULL || capacity == 0) {
    errno = EINVAL;
    return -1;
  }

  // Write the header and clue. An empty clue still gets its own line
  int written = snprintf(payload, capacity, "STATE %d %d %d\n%s\n", (int)game->active_team,
                         (int)game->phase, game->guesses_left, game->clue);

  // snprintf returns the length it needed, excluding the terminator
  if (written < 0 || (size_t)written >= capacity) {
    errno = EMSGSIZE;
    return -1;
  }

  size_t used = (size_t)written;

  // Go through the board to format message
  for (int i = 0; i < BOARD_WORDS; i++) {
    const Tile* tile = &game->tiles[i];

    // A tile's word should not be NULL
    if (tile->word == NULL) {
      errno = EINVAL;
      return -1;
    }

    // Keep the answer key hidden until a tile has been revealed
    int visible_identity = tile->revealed ? (int)tile->identity : -1;

    // Append this tile using only the remaining buffer space
    written = snprintf(payload + used, capacity - used, "%d %d %d %s\n", i + 1,
                       tile->revealed ? 1 : 0, visible_identity, tile->word);

    if (written < 0 || (size_t)written >= capacity - used) {
      errno = EMSGSIZE;
      return -1;
    }

    // Increment written bytes
    used += (size_t)written;
  }

  // The game fields have fixed size limits, so this fits in an int
  return (int)used;
}

/**
 * Parse a STATE message from the server into a client-side game.
 *
 * Expected payload format:
 *
 *   STATE <active_team> <phase> <guesses_left>\n
 *   <clue>\n
 *   <tile_number> <revealed> <visible_identity> <word>\n
 *   ... exactly BOARD_WORDS tile lines ...
 *
 * Example beginning of a message:
 *
 *   STATE 0 0 0
 *
 *   1 0 -1 APPLE
 *   2 0 -1 MOON
 *
 * The blank line after the header represents an empty clue.
 * Every line, including the final tile line, must end with '\n'.
 *
 * Field values:
 *   active_team:      RED (0) or BLUE (1).
 *   phase:            WAITING_FOR_CLUE (0), GUESSING (1), or GAME_OVER (2).
 *   guesses_left:     Between 0 and BOARD_WORDS.
 *   clue:             May be empty; at most MAX_WORD_LENGTH bytes.
 *   tile_number:      1 through BOARD_WORDS, in ascending order.
 *   revealed:         0 for hidden, 1 for revealed.
 *   visible_identity: -1 for hidden tiles; otherwise RED (0),
 *                     BLUE (1), NEUTRAL (2), or ASSASSIN (3).
 *   word:             Nonempty; at most MAX_WORD_LENGTH bytes.
 *
 * Hidden identities are stored locally as NEUTRAL placeholders.
 * Their revealed flag remains false so the guesser UI hides them.
 *
 * \param payload Writable, null-terminated message body. Parsing
 *                replaces newline characters with '\0', even on failure.
 * \param game    Destination game. Updated only if parsing succeeds.
 * \param words   Caller-owned storage for tile words. Must remain alive
 *                while game uses it, because game->tiles[i].word points
 *                into this array. Updated only if parsing succeeds.
 *
 * \return true if the complete message is valid and stored;
 *         false otherwise, leaving game and words unchanged.
 */
bool parse_game_state(char* payload, Game* game, char words[BOARD_WORDS][MAX_WORD_LENGTH + 1]) {
  Game parsed = {0};
  char parsedWords[BOARD_WORDS][MAX_WORD_LENGTH + 1];  // +1 for null-term
  int team, phase, guesses;

  // Header line
  char* newline = strchr(payload, '\n');
  if (newline == NULL) return false;
  *newline = '\0';

  // Should be exactly STATE %d %d %d
  if (sscanf(payload, "STATE %d %d %d", &team, &phase, &guesses) != 3) {
    return false;
  }

  // Check for invalid payload
  if ((team != RED && team != BLUE) ||
      (phase != WAITING_FOR_CLUE && phase != GUESSING && phase != GAME_OVER) || guesses < 0 ||
      guesses > BOARD_WORDS) {
    return false;
  }

  // Safe to parse team, phase and guesses left
  parsed.active_team = (TileIdentity)team;
  parsed.phase = (TurnPhase)phase;
  parsed.guesses_left = guesses;

  // Clue line, which can be empty
  char* line = newline + 1;
  newline = strchr(line, '\n');
  if (newline == NULL) return false;
  *newline = '\0';

  if (strlen(line) > MAX_WORD_LENGTH) return false;
  strcpy(parsed.clue, line);

  // Tile lines, in board order
  line = newline + 1;

  // Go through the board to parse each tile's state
  for (int i = 0; i < BOARD_WORDS; i++) {
    newline = strchr(line, '\n');
    if (newline == NULL) return false;
    *newline = '\0';

    int number, revealed, identity, offset = 0;

    // Should be exactly %d %d %d %n
    if (sscanf(line, "%d %d %d %n", &number, &revealed, &identity, &offset) != 3 || offset == 0) {
      return false;
    }

    // Check tile's valid number
    if (number != i + 1 || (revealed != 0 && revealed != 1)) {
      return false;
    }

    // Check valid revealed and identity
    if ((revealed && (identity < RED || identity > ASSASSIN)) || (!revealed && identity != -1)) {
      return false;
    }

    // Parse the word of the tile
    const char* word = line + offset;
    size_t length = strlen(word);

    if (length == 0 || length > MAX_WORD_LENGTH) return false;

    strcpy(parsedWords[i], word);
    parsed.tiles[i].revealed = revealed != 0;
    parsed.tiles[i].identity = identity == -1 ? NEUTRAL : (TileIdentity)identity;

    // Go to next line
    line = newline + 1;
  }

  if (*line != '\0') return false;

  // Commit only after the entire message is valid
  *game = parsed;

  for (int i = 0; i < BOARD_WORDS; i++) {
    strcpy(words[i], parsedWords[i]);
    game->tiles[i].word = words[i];
  }

  return true;
}
