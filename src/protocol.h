#ifndef CODENAMES_PROTOCOL_H
#define CODENAMES_PROTOCOL_H

#include "game.h"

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
int format_game_state(const Game* game, char* payload, size_t capacity);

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
 *   phase:            WAITING_FOR_CLUE (0) or GUESSING (1).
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
bool parse_game_state(char* payload, Game* game, char words[BOARD_WORDS][MAX_WORD_LENGTH + 1]);

#endif
