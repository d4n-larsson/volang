# arena

A tank game for two to eight players in the browser. The server runs the whole game, 30 ticks a
second, in a room it keeps; the page sends which keys are down and draws what the server says. A hit
pushes a tank the way the shot flew; the third one puts it down for two seconds, and a point goes to
whoever fired that.

## Run it

```sh
cd examples/arena
../../bin/vo run src/main.vo                      # the game, on port 8094 of this machine
python3 sim.py --players 3                        # three simulated players to play against
../../bin/vo test src/main.vo                     # the rules, the messages and the room, without a server
../../bin/vo replay recordings/demo.jsonl         # half a second of a saved game, offline
```

Open <http://localhost:8094> and join with a name; a second browser window is a second player. Move with
WASD or the arrow keys, aim with the mouse, and fire with a click or space. To let others on the network
play, set `address` in `src/main.vo` to `"0.0.0.0:8094"` and run `../../bin/vo effects --update src/main.vo`:
the change shows in `vo.effects`. `sim.py --seconds 5` ends by itself and prints how many frames a second
each player was sent.

## How it works

### The game

`game.vo` has no effects. A `World` holds the players and the shots, `steer` notes what a player holds
down, and `step` makes the next tick: the shots fly, then each player walks and fires. Nothing in it reads
a clock or a random number, so the same presses always give the same game. Its tests play short scenes,
and a property presses random buttons for a while and checks that nobody leaves the arena or enters a
wall.

<!-- code: src/game.vo fn step -->

### The room

The page connects to `/play?name=NAME`; the handler checks the name and hands the conversation to the
server (`websocket.ws_hold`). Its first message, `join`, opens the room `arena` or joins it. From then on
every event of the game goes to `on_room`, one at a time, with the world: a press, a tick, a player who
joins or leaves. What it returns is the next world.

<!-- code: src/arena.vo fn on_room -->

The room's tick is the game's clock. A tick that comes late says how many were skipped, and the game makes
up for them, five steps at most. When the last player leaves, `set_tick(room, 0)` stops the clock, so an
empty arena costs nothing. The world crosses between the server and a worker at every event and may take
64 KiB, which is plenty for eight players and their shots; a game with thousands of moving things would
need another design.

### The messages

What changes at every tick is binary: 11 bytes for a player and 7 for a shot, so a frame with eight
players and twenty shots is 233 bytes. What changes seldom (the walls, the names) is JSON.

<!-- code: src/wire.vo fn frame -->

A player's message is three bytes, the buttons and the aim, and any other length is ignored. A page can't
say where its player is or whom it hit, only what is pressed.

### The page

`page.html` is embedded in the program (`embed`), so `vo build` gives one file with the game and its page.
It draws on a canvas at the screen's own rate. Frames come 30 times a second and not quite evenly, so the
page draws the arena as it was two ticks ago, between the two frames around that moment. The price is that
a press shows after 70 to 100 ms plus the way to the server and back. The server sends where a tank is and
aims; which way its hull stands is the page's own doing, from how the tank is steered.

Only the server's own page may connect: the origin a browser sends must be the host the request names.

### Effects

The service declares `serve("8094")` and `console`, and nothing else: it reads no file, no clock and no
random number. A recording holds every request, message and tick with the world, and `vo replay` plays them
again with no network.
