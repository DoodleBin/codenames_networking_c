# Codenames Networking Game

A terminal-based multiplayer version of Codenames in C. Players will join a room, chat, and play on red and blue teams. When the host starts the game, each team will get one spymaster and at least one guesser. Everyone will see the same 5×5 board of words. The spymasters will also see a secret map showing which tiles are red, blue, neutral, or the assassin. On each turn, the active team’s spymaster will give a one-word clue and a number, and their teammates will use the clue to guess tiles.

## Concepts

**Concurrency (Event-based concurrency):** The server will use `poll()` to monitor player connections. While one player is typing a clue, the server can still receive chat messages or detect that someone has left. Each client can also use poll() to monitor keyboard input and incoming server messages.

**Persistence (Networks and distributed systems):** Players will run clients on separate machines and communicate with a room server over TCP. The server will receive clues, guesses, and chat messages, update the game, and send each player the information their role allows them to see.

**Virtualization (Managing limited player slots):** Each room will have a fixed number of player slots. Before a match starts, the server will assign open slots in the order players request to join. If the room is full, it will tell the next player that they can try again later. When someone leaves the lobby, the server will release their slot so another player can join.

## Developer Guide

1. Clone the repo

```sh
git clone git@github.com:DoodleBin/codenames_networking_c.git
```

2. Understanding the repo's structure

Update as you make changes.

```txt
.
├── Makefile                # Builds the client and server from the repo root
├── README.md               # You're here :)
├── src/                    # C source files and headers
│   ├── client.c            # Starts the player’s client and handles input and server updates (calling socket_connect() here)
│   ├── board-ui.c          # Draws the board, chat, and input panes with ncurses
│   ├── board-ui.h          # Declares the terminal UI functions used by the client
│   ├── server.c            # Server entry point for handling connections, rooms, and game (calling server_socket_open(), listen() and server_socket_accept() here)
│   ├── socket.h            # Helpers for opening sockets, connecting, and accepting clients (credit to Professor Curtsinger)
│   ├── message.c           # Sends and receives messages over connected sockets
│   ├── message.h           # Declares shared messaging functions
│   ├── game.c              # Game rules and logic
│   ├── game.h              # Declares shared game functions
│   ├── protocol.c          # Formats and parses game-state messages
│   ├── protocol.h          # Declares game-state message functions
│   ├── room.c              # Manages room creation and player membership
│   ├── room.h              # Declares room types, limits, and functions
│   └── [add file]          # to your heart's desire
└── words/                  # Word lists for board generation
    └── wordlisteng.txt     # 400 English words used to generate each room’s 5×5 board
```
