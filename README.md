# Codenames Networking Game

A terminal-based multiplayer version of Codenames in C. Players will join a room, chat, and play on red and blue teams. When the host starts the game, each team will get one spymaster and at least one guesser. Everyone will see the same 5×5 board of words. The spymasters will also see a secret map showing which tiles are red, blue, neutral, or the assassin. On each turn, the active team’s spymaster will give a one-word clue and a number, and their teammates will use the clue to guess tiles.

[Slide link](https://docs.google.com/presentation/d/1FLSQ9MF0-s1FRiVtt6hvvEBJcaWwJkBcqT1S9QYtH4o/edit?usp=sharing)

## Concepts

**Concurrency (Event-based concurrency):** The server will use `poll()` to monitor player connections. While one player is typing a clue, the server can still receive chat messages or detect that someone has left. Each client can also use poll() to monitor keyboard input and incoming server messages.

**Persistence (Networks and distributed systems):** Players will run clients on separate machines and communicate with a room server over TCP. The server will receive clues, guesses, and chat messages, update the game, and send each player the information their role allows them to see.

**Virtualization (Managing limited player slots):** Each room will have a fixed number of player slots. Before a match starts, the server will assign open slots in the order players request to join. If the room is full, it will tell the next player that they can try again later. When someone leaves the lobby, the server will release their slot so another player can join.

## Getting Started

Clone the repo.

```sh
git clone git@github.com:DoodleBin/codenames_networking_c.git
cd codenames_networking_c
```

Run from the project root on Linux with Make, Clang, and the ncurses development headers/library installed. The default compiler is `clang`; another compatible C
compiler can be selected with `make CC=gcc`.

```sh
make
```

This builds `./client` and `./server` from the included `src/*.c` and `src/*.h`
files. The included `words/wordlist-eng.txt` supplies the board words; no data download is needed. `make clean` removes binaries and the submission archive.
`make format` optionally formats sources with clang-format, and `make zip` creates a source/data submission archive (requires zip).

## Run and play

1. From the project root, start the server:

   ```sh
   ./server
   ```

   It prints `Server listening on port <port>`. The operating system chooses
   the port each time; leave this terminal running.
2. In a separate terminal for each player, run:

   ```sh
   ./client 127.0.0.1 <port> Khanh
   ```

   Replace `<port>` with the printed number (without angle brackets), and use a different name for each player. For separate computers, replace `127.0.0.1` with the server's reachable hostname or IP address.

3. Use a large terminal (for example, 120 columns × 30 rows). Type commands in 
   the input pane and press Enter. Newly connected clients must join a room;
   room 0 exists at startup. Join order assigns the four roles listed above.
   Play starts automatically when all four slots are filled; there is no host or start command.

| Input | Effect |
| --- | --- |
| `rooms` | List rooms, player counts, and game phases. |
| `create` | Create a fresh board in a new room and join it. |
| `join 0` | Join room 0, or replace 0 with another listed room ID. |
| `clue ocean 1` | Active spymaster gives a single-word clue and a count from 1–25. The clue cannot match an unrevealed board word, ignoring case. |
| `guess 7` | Active guesser reveals tile 7; tile numbers run 1–25 in row order. |
| Any other text | Send chat to the current room, including yourself. |
| `/quit` or `quit` | Disconnect and exit the client. Ctrl+C also exits. |

Red moves first and has nine tiles; Blue has eight. There are seven neutral tiles and one assassin. A clue grants exactly its stated number of guesses. A correct guess permits another guess if any remain. A neutral or opposing team tile ends the turn; exhausting the guess count also switches teams. Revealing the assassin loses immediately. Revealing all of a team's tiles wins
for that team. There is no pass or restart command: use a new room for another game. If someone leaves, play pauses until a replacement fills the vacant slot.
Rooms remain allocated even when empty, so restart the server when all five room slots have been used. All game state is held in memory and lost on restart.
Stop the server with Ctrl+C after clients exit.

Running `./client` without a host and port only shows an offline sample board; use the full command above to play over the network.

## Example game play

This walkthrough uses one server and four client terminals on the same machine. The messages below appear in the client chat pane; board updates appear in the board pane rather than as a scrolling text transcript. Ports, board words, and hidden colors are randomized.

1. Run `./server`. Suppose it prints:

   ```text
   Server listening on port 45678
   ```

2. Run `./client 127.0.0.1 45678 Khanh`. On connection, expect:

   ```text
   Type: create, join <room number>, rooms
   ```

   Enter `rooms`, then `join 0`. With no other players connected, expect:

   ```text
   Open rooms:
     Room 0 (0/4) | Waiting for players
   Joined Room 0.
   You are the Red spymaster.
   Waiting for at least 4 players before play can continue.
   ```

   Khanh sees the board with its secret colors.
3. Launch the following clients in three more terminals, and enter `join 0`
   in each, in this order:

   ```sh
   ./client 127.0.0.1 45678 Alexa
   ./client 127.0.0.1 45678 Charlie
   ./client 127.0.0.1 45678 Meow
   ```

   Alexa receives `You are the Red guesser.`, Charlie receives
   `You are the Blue spymaster.`, and Meow receives `You are the Blue guesser.`
   All four see `Enough players have joined. Play can continue.` Khanh also sees:

   ```text
   To give your clue, type: clue <word> <number>
   ```

4. Khanh enters `Hello team!`. Every client in room 0 sees a chat message from
   Khanh containing `Hello team!`. Alexa enters `clue` and receives:

   ```text
   Usage: clue <word> <count>
   ```

5. Khanh enters `clue ocean 1` (choose another clue if OCEAN is an unrevealed
   board word). The board shows the clue with one guess remaining, and Alexa sees:

   ```text
   To guess a block type: guess <block number>
   ```

   For a controlled demonstration, Khanh can identify a Red tile from her key.
   If tile 7 is Red, Alexa enters `guess 7`; otherwise substitute a Red tile's
   number. Everyone sees that tile revealed as Red. Because the single guess
   is used, the active team changes to Blue and Charlie receives:

   ```text
   To give your clue, type: clue <word> <number>
   ```

   Charlie and Meow can now repeat the clue/guess sequence for Blue. In normal
   play, spymasters communicate through clues rather than disclosing tile numbers.
6. Enter `/quit` in each client and press Ctrl+C in the server terminal.

## Included files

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

If the server reports `Could not load words.`, run it from the project root so its relative word-list path resolves. If a client cannot connect, check the
server address and the port printed by the current server process. If the board does not fit, enlarge the terminal before starting the client.
