# match-lobby

A lobby that pairs players into matches of a two-player game, with chat in each match. Players connect
a WebSocket to `/play?name=NAME`, wait on the topic `lobby`, and send `play`; two waiting players are
put in a match of their own, a room the server keeps, where `take 1` to `take 3` take stones from a heap
of 21 (whoever takes the last stone loses; a player who does not move for 30 seconds loses too) and
`say ...` talks to the other player. The conversations are the server's
(`websocket.ws_hold`), so a waiting player holds no worker: one instance with four workers plays 500
players at once.

## Run it

```sh
cd examples/match-lobby
../../bin/vo run src/main.vo                      # the lobby, on port 8093 of this machine
python3 sim.py --players 500 --port 8093          # 500 simulated players, 250 matches to the end
../../bin/vo test src/main.vo                     # the game and the lobby, with scripted conversations
../../bin/vo replay recordings/demo.jsonl         # a saved session of four players, offline
```

```text
players 500, refused 0, matches finished 250 of 250
```

## How it works

### The game

`game.vo` has no effects: `take(heap, turn, player, n)` says what a move does (the match goes on, or the
mover lost) or why it is refused, and its tests cover the rules.

### Holding the conversations

The route `GET /play` checks the name and hands the conversation to the server under the topic `lobby`,
with the name as its text: the handler returns at once.

<!-- code: src/lobby.vo fn join_lobby -->

`web.serve_app_held` gives every message of a player who is in no match to `on_message`, in a worker:
`play` pairs two waiting players and opens a room for their match with `websocket.open_room`, its state
a `Match` (the players, the heap, whose turn, the seconds since the last move) and a tick of a second.

<!-- code: src/lobby.vo fn on_message -->

From then on the players' messages, their leaving, the room's ticks and its end go to `on_room`
(`websocket.with_rooms(on_message, on_room)` in `main`), one at a time, with the match's state; what it
returns is the match's next state. A move publishes to the room (a room is a topic), a tick that finds
30 seconds without a move ends the match, a player who leaves ends it for the other; each ending closes
the room, and both players go back to `on_message`. When the server stops, the room's last call says so
and the match is saved in the table `interrupted_rooms`. `main` wraps the setup with
`http.with_teardown(open_lobby, close_lobby)`: that turns on the stop's calls, and each worker closes its
database after them.

<!-- code: src/matches.vo fn on_room -->

### Shared state

The waiting players are in SQLite (`data/lobby.db`, the module `store`), which every worker opens in its
setup and closes in its teardown; pairing runs in one transaction (`sqlite.atomically`), so two workers
handling two players at the same moment never pair one player twice. A match being played is only its
room's state: a move reads and writes no database. Conversation ids start again with each run of the
server, so `main` empties the waiting table before it serves.

### The tables

The tables are the migration set `src/migrations/lobby/`: `main` brings `data/lobby.db` up to date
with `sqlite.migrate` before it serves, and the tests call the same function on a database in memory, so
they run on the same tables. A database made by an older lobby, whose tables came from
`create table if not exists`, is taken over once (`sqlite.take_over`): its tables are file 1's, and later
files apply to it as to any other.

### Tested without a network

The tests call `on_message` with conversations from `websocket.scripted_held` and a database in memory,
and `on_room` with a room from `websocket.scripted_room`, a state and an event (a move, a tick, a player
leaving, the stop); they read what each player was sent (`held_sent`), what a match's room got
(`held_published`), the rooms the program opened (`room_opened`) and a room's members (`room_state`).

### Effects

The service declares `serve("8093")` and `file.read`/`file.write` under `data/` (`store.Storage`). A
recording holds every hold, message, operation and database call; `vo replay` runs the messages again
in their order with no network.
