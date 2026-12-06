# match-lobby

A lobby that pairs players into matches of a two-player game, with chat in each match. Players connect
a WebSocket to `/play?name=NAME`, wait on the topic `lobby`, and send `play`; two waiting players are
moved to a match of their own, where `take 1` to `take 3` take stones from a heap of 21 (whoever takes
the last stone loses) and `say ...` talks to the other player. The conversations are the server's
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

`web.serve_app_held` gives every message of every conversation to one function, `on_message`, in a
worker, one message of a conversation at a time. It answers with `send_to` (to one player),
`publish_held` (to a match's topic) and moves players with `join_topic` and `leave_topic`; a player who
leaves is its last call, `Incoming.ended`, and ends the match for the other. When the server stops, each
player's end says `Ending.stopping`: the player no longer waits, and a match being played is moved to the
table `interrupted` instead of being lost, so the next run starts with no one waiting and no match open.
`main` wraps the setup with `http.with_teardown(open_lobby, close_lobby)`: that turns on these end calls
at the stop, and each worker closes its database after them.

<!-- code: src/lobby.vo fn on_message -->

### Shared state

The waiting players and the open matches are in SQLite (`data/lobby.db`, the module `store`), which
every worker opens in its setup and closes in its teardown. Pairing, a move and a departure each run in one transaction (`sqlite.atomically`), so two
workers handling two players at the same moment never pair one player twice. Conversation ids start
again with each run of the server, so `main` empties the tables before it serves.

### Tested without a network

The tests call `on_message` with conversations from `websocket.scripted_held` and a database in memory,
and read what each player was sent (`held_sent`), what a match's topic got (`held_published`) and where
a player is now (`held_state`).

### Effects

The service declares `serve("8093")` and `file.read`/`file.write` under `data/` (`store.Storage`). A
recording holds every hold, message, operation and database call; `vo replay` runs the messages again
in their order with no network.
