CC := clang
CFLAGS := -g -Wall -Werror -Wno-unused-function -Wno-unused-variable

CLIENT_SRCS := src/client.c src/board-ui.c src/message.c src/game.c src/protocol.c
SERVER_SRCS := src/server.c src/room.c src/message.c src/game.c src/protocol.c
SHARED_HEADERS := src/message.h src/socket.h src/game.h src/protocol.h

all: client server

client: $(CLIENT_SRCS) src/board-ui.h $(SHARED_HEADERS)
	$(CC) $(CFLAGS) -o $@ $(CLIENT_SRCS) -lncurses

server: $(SERVER_SRCS) src/room.h $(SHARED_HEADERS)
	$(CC) $(CFLAGS) -o $@ $(SERVER_SRCS)

clean:
	$(RM) -r client server client.dSYM server.dSYM codenames.zip

zip:
	@echo "Generating codenames.zip"
	@$(RM) codenames.zip
	@zip -q -r codenames.zip . -x '.git/*' '.vscode/*' '.clang-format' '.gitignore' 'client' 'server' 'board-ui' 'codenames.zip' '*.dSYM/*' 'presentation/*'
	@echo "Done. Please upload codenames.zip to Gradescope."

format:
	clang-format -i --style=file $(wildcard src/*.c src/*.h)

.PHONY: all clean zip format
