#pragma once
#include <unistd.h>

#define MAX_MESSAGE_LENGTH 2048

/**
 * Type of a message reader
 */
typedef struct {
  /*Message length sent by the client*/
  size_t length;
  /*Number of header bytes received so far*/
  size_t header_read;
  /*Number of message bytes received so far*/
  size_t body_read;
  /*The message*/
  char body[MAX_MESSAGE_LENGTH + 1];
} MessageReader;

/**
 * The different states of a message
 */
typedef enum {
  /*Wait for the socket to become readable again*/
  MESSAGE_PENDING,
  /*reader->body contains one complete message*/
  MESSAGE_READY,
  /*Client closed the connection between messages*/
  MESSAGE_CLOSED,
  /*Errored*/
  MESSAGE_ERROR
} MessageStatus;

/**
 * Read the next length-prefixed message from a socket without blocking.
 *
 * Initialize one MessageReader to {0} per connection. If only part of the header or body is
 * available, the reader saves those bytes for the next call. Will use in server's poll loop.
 *
 * \param reader Pointer to a message reader that holds this connection's receive progress
 * \param fd File descriptor for the incoming message's socket
 *
 * \return MESSAGE_READY A complete, null-terminated message is in reader->body.
 *         Use or copy it, then reset the reader to {0} before the next message.
 * \return MESSAGE_PENDING More bytes are needed. Pass the same reader on the
 *         next call when poll() reports the socket is readable again.
 * \return MESSAGE_CLOSED The peer closed the connection between messages.
 * \return MESSAGE_ERROR A socket error occurred, the message exceeded
 *         MAX_MESSAGE_LENGTH, or the peer disconnected mid-message.
 */
MessageStatus receive_message(int fd, MessageReader* reader);

/**
 * Send a across a socket with a header that includes the message length.
 *
 * Either the client or the server can call this function.
 * For example, send_message(fd, "guess 7") sends a length of 7 followed by those 7 bytes.
 * The length is a size_t and excludes the terminating '\0'.
 * Both peers must use the same size_t width and byte order.
 *
 * \param fd Connected socket to write to. The send can block.
 * \param message Null-terminated string containing at most MAX_MESSAGE_LENGTH
 *                bytes before the terminator. An empty string is valid.
 *
 * \return 0 if the complete header and body were written to the socket.; -1 if the message was NULL
 * (EINVAL), exceeded the size limit (EMSGSIZE), or a socket write failed.
 */
int send_message(int fd, const char* message);
