#include "message.h"

#include <errno.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <sys/socket.h>
#include <unistd.h>

/**
 * Write exactly length bytes from data to a connected socket.
 *
 * Helper function used by send_message() for both the header and the body.
 * Handles partial writes and retries if a signal interrupts send().
 * On a blocking socket, this call can wait for space in the send buffer.
 *
 * \param fd Connected socket to write to
 * \param data Buffer containing at least length bytes
 * \param length Number of bytes to write
 *
 * \return 0 if all bytes were written to the socket; -1 if failed, some bytes might be written.
 */
static int send_all(int fd, const char* data, size_t length) {
  // Loop until the entire message has been written
  size_t bytes_written = 0;
  while (bytes_written < length) {
    // Try to write the entire remaining message, using MSG_NOSIGNAL here as well
    // Passing MSG_NOSIGNAL asks the OS not to send SIGPIPE when the socket is closed.
    // If we receive that signal and don't have a handler set, the program will exit immediately.
    ssize_t rc = send(fd, data + bytes_written, length - bytes_written, MSG_NOSIGNAL);
    if (rc < 0 && errno == EINTR) continue;

    // Did the write fail? If so, return an error
    if (rc <= 0) return -1;

    // If there was no error, write returned the number of bytes written
    bytes_written += rc;
  }
  return 0;
}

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
int send_message(int fd, const char* message) {
  // If the message is NULL, set errno to EINVAL and return an error
  if (message == NULL) {
    errno = EINVAL;
    return -1;
  }

  // Send the length of the message in a size_t
  size_t len = strlen(message);
  if (len > MAX_MESSAGE_LENGTH) {
    errno = EMSGSIZE;
    return -1;
  }

  if (send_all(fd, (const char*)&len, sizeof(len)) < 0)
    return -1;  // writing failed, so return an error

  // Now we can send the message
  return send_all(fd, message, len);
}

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
MessageStatus receive_message(int fd, MessageReader* reader) {
  for (;;) {
    char* destination;
    size_t remaining;
    size_t* bytes_read;

    if (reader->header_read < sizeof(reader->length)) {
      // Fill in the length one byte at a time if TCP splits the header
      destination = (char*)&reader->length + reader->header_read;
      remaining = sizeof(reader->length) - reader->header_read;
      bytes_read = &reader->header_read;
    } else {
      // Only use the length after the entire header has arrived
      if (reader->length > MAX_MESSAGE_LENGTH) {
        errno = EMSGSIZE;
        return MESSAGE_ERROR;
      }

      if (reader->body_read == reader->length) {
        reader->body[reader->length] = '\0';
        return MESSAGE_READY;
      }

      destination = reader->body + reader->body_read;
      remaining = reader->length - reader->body_read;
      bytes_read = &reader->body_read;
    }

    ssize_t rc = recv(fd, destination, remaining, MSG_DONTWAIT);

    if (rc > 0) {
      *bytes_read += (size_t)rc;
      continue;
    }

    if (rc == 0) {
      if (reader->header_read == 0) return MESSAGE_CLOSED;

      // The client disconnected in the middle of a message
      errno = EPROTO;
      return MESSAGE_ERROR;
    }

    if (errno == EINTR) continue;
    if (errno == EAGAIN || errno == EWOULDBLOCK) return MESSAGE_PENDING;
    return MESSAGE_ERROR;
  }
}
