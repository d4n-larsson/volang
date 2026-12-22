# Events and WebSockets

Some conversations stay open. A service reads a stream of events from another system (a model's
answer as it is written, a build's progress, a feed of changes), holds a WebSocket with a system that
offers nothing else, or sends a frontend its own progress as it happens. `std.sse` reads and answers
server-sent event streams; `std.websocket` connects to and accepts WebSockets. With either one, a
program handles events and whole messages and needs no parsing or framing code of its own.

Both work under the effects you already know. Reading a stream or opening a WebSocket needs `net`
with the host (and port) in its scope, and answering one needs `serve`. Everything received is recorded by
`vo run --record`, and `vo replay` opens no connection.

## Reading an event stream

`read_events(method, url, headers, body, last_id, timeout_ms, f)` sends the request and calls `f` with
each event as it arrives: its `name` (`"message"` when the stream gave none), its `data` (lines joined
with `"\n"`) and the last `id` the stream set. `f` answers `ok(true)` to go on, `ok(false)` to stop.
The result says why the stream ended and the id to go on from.

```vo
import std.http;
import std.sse;

fn main() uses console, net("localhost:8090") {
    let end = sse.read_events("GET", "http://localhost:8090/jobs/7/events", new list[http.Header], "", "", 0, fn(e) {
        print(e.name + ": " + e.data);
        return ok(e.name != "done");
    });
    print("last id: " + end.last_id);
}
```

`timeout_ms` bounds each wait for the next bytes, not the whole stream (0 means the most, ten
minutes); a server that means to stay silent sends comments, which keep the stream alive. Headers and
a body are sent as with any request, so a POST with a JSON question and an `Authorization` header is
one call.

`StreamEnd.why` is one of `ended` (the server ended it), `broken` (the connection was lost, or a
chunked body ended early), `timed_out`, `stopped` (`f` said so), `not_a_stream(status)`, `too_large`
(an event over 1 MiB) and `failed(text)`. `read_events` never reconnects by itself. When the program
wants to go on, it calls again with `end.last_id`, which is sent as `Last-Event-ID`, and the server
can continue after it.

`parse_events(text)` applies the same rules to text a program already has.

### Reading in a worker

To wait on a stream and something else at once, read it in a [worker](workers.md) and pass each event
on as a message. The program then uses `receive_first` over the stream and its other sources, and
`stop_worker` closes the connection.

```vo
import std.http;
import std.sse;
import std.workers;

fn reader(link: workers.Link[int, sse.StreamEvent]) uses net("localhost:8090") {
    let _ = sse.read_events("GET", "http://localhost:8090/feed", new list[http.Header], "", "", 0, fn(e) => ok(workers.emit(link, e) == ok()));
}
```

## A WebSocket client

`ws_connect(url, options, timeout_ms)` opens a `ws://` or `wss://` address; a `wss://` server's
certificate is checked as for `https://`. The socket sends text and binary messages and receives whole
ones; pings from the other side are answered for you.

```vo
import std.http;
import std.websocket;

fn main() -> result[void] uses console, net("localhost:9001") {
    let options = new websocket.ConnectOptions { headers: new list[http.Header], protocols: new list[str], max_message: 0 };
    let s = try map_err(websocket.ws_connect("ws://localhost:9001/echo", options, 5000), websocket.ws_error_text);
    try map_err(websocket.send_text(s, "hello"), websocket.ws_error_text);
    let reply = try map_err(websocket.receive_message(s, 5000), websocket.ws_error_text);
    match reply {
        case text(t) {
            print(t);
        }
        case binary(_) {
            print("binary");
        }
    }
    return map_err(websocket.close_socket(s, 1000, ""), websocket.ws_error_text);
}
```

Every failure is a `WsError`: `nothing_in_time` (the socket is still usable), `closed` with the other
side's code and reason (every later call says the same), `broken`, `protocol` when the other side
broke the rules, `not_text`, `too_large` (a message over `max_message`, 1 MiB unless set, at most
16 MiB), `refused(status)` and `connect(error)` from `ws_connect`. Nothing a peer sends stops the
program with a runtime error.

## Answering with a stream

`serve_events(request, options, f)` is called inside an ordinary handler. It sends the stream's head,
calls `f` with the stream, and ends the stream when `f` returns. `send_event` puts one event on its
way; `keep_alive` sends a comment that keeps proxies from closing a quiet connection.

```vo
import std.http;
import std.sse;
import std.time;

fn steps[E: effects](s: sse.EventStream[uses E]) -> result[void] uses E, clock {
    for i in 1..6 {
        try map_err(sse.send_event(s, new sse.StreamEvent { name: "step", data: str(i), id: str(i) }), sse.stream_error_text);
        time.sleep(1000);
    }
    return ok();
}

fn handle(r: http.Request) -> http.Response uses serve, clock {
    let options = new sse.StreamOptions { headers: new list[http.Header], max_open: 4 };
    return sse.serve_events(r, options, steps);
}

fn setup() -> result[int] {
    return ok(0);
}

fn main() -> result[void] uses clock, serve("8090") {
    return http.serve_workers("8090", 8, setup, fn(n, r) => handle(r));
}
```

A send fails with `client_gone` when the client has left (within a second of the next send),
`not_reading` when it took nothing for 30 seconds, and `stopping` when the server is told to stop;
`f` then returns. A client that closes its own side of the connection after sending its request is
taken to have left. The client's `Last-Event-ID` is an ordinary request header.

In a `std.web` application the route is an `on_request` route, whose operation gets the request:

```vo
import std.http;
import std.sse;
import std.web;

fn quiet[E: effects](s: sse.EventStream[uses E]) -> result[void] uses E {
    return map_err(sse.keep_alive(s), sse.stream_error_text);
}

fn events(n: int, r: http.Request, vars: map[str, str]) -> result[http.Response] uses serve {
    let options = new sse.StreamOptions { headers: new list[http.Header], max_open: 2 };
    return ok(sse.serve_events(r, options, quiet));
}

fn routes() -> list[web.Route[int, uses serve]] {
    return [web.on_request("GET", "/jobs/{id}/events", events)];
}
```

The application's steps run before the stream opens, so a sign-in step refuses a request before any
event is sent. A step that adds headers *after* the handler (CORS) comes too late for a stream, whose
head is already sent, so give such headers in `StreamOptions.headers`.

## Streams the server holds

A stream answered with `serve_events` keeps its handler, and so one of the server's processes, for as
long as it is open. That fits a stream the handler computes itself. A notification stream is different. It is quiet
nearly always, and what it carries is decided elsewhere, by the request that changed something. For
those, `subscribe` hands the stream to the server and returns. The handler's process then answers the
next request, and the server holds the stream under the topics the handler named.
`publish`, from any handler, sends an event to every stream on a topic.

```vo
import std.http;
import std.sse;
import std.web;

fn user_topic(vars: map[str, str]) -> str {
    return "user:" + vars["user"];
}

# The bell of one user: its count now, then whatever is published for them.
fn bell(n: int, r: http.Request, vars: map[str, str]) -> result[http.Response] uses serve {
    let options = new sse.HeldOptions { headers: new list[http.Header], max_held: 0 };
    let now = new sse.StreamEvent { name: "unread", data: "3", id: "" };
    return ok(sse.subscribe(r, options, [user_topic(vars), "everyone"], [now]));
}

# Something happened for a user: every stream of theirs is told.
fn mention(n: int, r: http.Request, vars: map[str, str]) -> result[http.Response] uses serve {
    let e = new sse.StreamEvent { name: "unread", data: "4", id: "" };
    let told = try map_err(sse.publish(user_topic(vars), e), sse.stream_error_text);
    return ok(new http.Response { status: 200, headers: new list[http.Header], body: str(told) });
}

fn routes() -> list[web.Route[int, uses serve]] {
    return [web.on_request("GET", "/bell/{user}", bell), web.on_request("POST", "/mention/{user}", mention)];
}
```

The handler chooses the topics, and that choice is the only authorization. A client cannot name a
topic except through what the handler does with its request. A stream holds 1 to 16 topics, so one
connection can carry everything a page shows (a browser allows only six connections to a host).
`publish` returns the number of streams the event went to, 0 when nobody holds the topic; it returns
when the server has taken the event and waits for no client. Events one process publishes to a topic
arrive in the order published.

Nothing is kept for a topic, so a client that connects again does not get what it missed, only the
events in `first`. Load the state at connect (the count above) and pass it there.

The topics are chosen when the client connects. A topic per group goes on reaching someone removed
from the group until they connect again. When membership can change while a stream is open, give each
client only its own user's topic (and the topics everyone may read), and publish a group's event to the
topic of each member, looked up when the event is sent. Whoever is a member at that moment gets it, and
no stream has to leave a topic. The same holds for the held WebSocket conversations below.

The server looks after the streams it holds: a quiet stream gets a comment line every 25 seconds, a
client that has gone or takes nothing for 30 seconds is dropped, and every stream ends at once when
the server stops. It holds at most `max_held` streams (0 means 1,000; at most 4,096) and answers 503
with `Retry-After` beyond that; the number has nothing to do with the number of workers. Under `serve`,
which answers one request at a time, held streams are written to between requests.

### Events from outside the server

`publish` reaches the streams of the server it is called in. When events come from elsewhere (another
instance of the service, a queue, a timer), give the server a background function. It runs in a
process of its own beside the workers for as long as the server runs, with its own context from
`setup`, and passes each event on.

```vo
import std.sse;
import std.time;
import std.web;

fn setup() -> result[int] {
    return ok(0);
}

# Waits for what happens elsewhere and tells the streams. Here: the time, every ten seconds.
fn relay(n: int) -> result[void] uses serve, clock {
    while true {
        time.sleep(10000);
        let e = new sse.StreamEvent { name: "time", data: str(now_ms()), id: "" };
        let _ = try map_err(sse.publish("everyone", e), sse.stream_error_text);
    }
}

fn main() -> result[void] uses clock, serve("8090") {
    let app = web.web_app(new list[web.Route[int, uses serve]]);
    return web.serve_app_background("8090", 8, setup, app, relay);
}
```

A service on Postgres that runs several instances has each one's background function `listen` on a
channel and loop on `wait_notification` (see [Postgres](postgres.md)). Then one database connection per
instance tells every stream, where a stream per handler needs a connection and a process each. When the
function returns or fails, the server writes a log record (`background_ended`, with the error) and
starts it again after a pause that grows from 1 to 30 seconds; requests are answered throughout.

When the server stops, the background function is ended where it is, unless the server was given a
teardown ([Stopping](operating.md#stopping)). Then it is told instead. `http.stopping()` turns true and
the sleep it is in ends at once, so a loop written `while not http.stopping() { ... }` finishes its step
and returns, and the server waits for it until the end of the stop's time.

## Accepting a WebSocket

`ws_accept(request, options, f)` checks the request, answers the handshake, calls `f` with the socket,
and closes the conversation when `f` returns (code 1000, or 1011 when `f` returns an error). `f` uses
the same operations as a client.

```vo
import std.http;
import std.websocket;

fn echo[E: effects](s: websocket.Socket[uses E]) -> result[void] uses E {
    while true {
        match websocket.receive_message(s, 0) {
            case ok(m) {
                match m {
                    case text(t) {
                        try map_err(websocket.send_text(s, t), websocket.ws_error_text);
                    }
                    case binary(b) {
                        try map_err(websocket.send_binary(s, b), websocket.ws_error_text);
                    }
                }
            }
            case err(_) {
                return ok();
            }
        }
    }
}

fn handle(r: http.Request) -> http.Response uses serve {
    let options = new websocket.AcceptOptions { origins: ["https://app.example"], protocols: new list[str], max_message: 0, max_open: 8 };
    return websocket.ws_accept(r, options, echo);
}
```

`origins` names the browser pages that may connect, exactly as browsers send them, and a request from any
other origin gets 403 before `f` runs. `[]` admits only clients that send no `Origin` (other
programs), and `["*"]` admits every site, in words a reviewer can find. A request that is not a
WebSocket gets 400 or 426. When the client offers sub-protocols, the first one that `protocols` also
names is chosen, and `s.protocol` says which.

## Conversations the server holds

A conversation kept by `ws_accept` holds a worker for as long as it is open. Most conversations, such as
a chat, a game's lobby or a shared board, are idle between messages. For those, `ws_hold` hands the conversation to
the server and returns, and the server gives each message the client sends to one message function, in
a worker, like a request. The handler chooses the conversation's topics (its rooms) and a text the
message function will see with every message (who it is).

```vo
import std.http;
import std.websocket;

fn handle(r: http.Request) -> http.Response uses serve {
    let options = new websocket.HoldOptions { origins: ["https://app.example"], protocols: new list[str], max_message: 0, max_held: 0 };
    return websocket.ws_hold(r, options, ["room:lobby"], r.query, [websocket.Message.text("welcome")]);
}

# Each line goes to the others in the conversation's rooms; a player that leaves is announced.
fn on_message(n: int, c: websocket.HeldConversation, m: websocket.Incoming) -> result[void] uses serve {
    match m {
        case text(t) {
            for room in c.topics {
                let _ = try map_err(websocket.publish_held_except(room, websocket.Message.text(c.text + ": " + t), c.id), websocket.held_error_text);
            }
        }
        case binary(_) {
            return err("this chat takes text");
        }
        case ended(_) {
            for room in c.topics {
                let _ = try map_err(websocket.publish_held(room, websocket.Message.text(c.text + " left")), websocket.held_error_text);
            }
        }
    }
    return ok();
}

fn setup() -> result[int] {
    return ok(0);
}

fn main() -> result[void] uses serve("8094") {
    return websocket.serve_held("8094", 4, setup, fn(n, r) => handle(r), on_message);
}
```

The message function gets one message of a conversation at a time, in the order the client sent them;
messages of different conversations are handled side by side. `Incoming.ended` is its last call for a
conversation, with why it ended (the client closed it, its connection dropped, it read nothing, it sent
too much, or the program closed it). Any handler, the message function and the background function
(`serve_held_background`) may `send_to` one conversation by its `HeldId`, `publish_held` to a topic
(`publish_held_except` leaves one out), move a conversation between topics with `join_topic` and
`leave_topic`, and `close_held` it. A lobby keeps waiting players on one topic and moves two of them to
a match's topic; the ids and the state of the match are the program's to keep, in its database.

When the server stops, every held conversation is closed with 1001. In a server given a teardown
([Stopping](operating.md#stopping)) the message function also gets each conversation's end,
`Ending.stopping`, before the workers clean up, so it can mark the player offline or record the match
as interrupted. When the message function fails, its conversation is closed with 1011. The server answers pings, pings
a client it has not heard from for 25 seconds, drops a client silent for 60 seconds or that reads nothing for
30, and stops reading a client whose messages wait (64 of them, or 1 MiB) until they are handled.
`web.serve_app_held` serves an app this way.

Use `ws_accept` when the handler drives the conversation itself (it relays another connection, or
streams what it computes); use `ws_hold` when the work happens per message.

## Rooms: state kept by the server, and a tick

A match, a lobby or a shared board has state of its own that every message changes. When that state
is kept in the database, each message reads it and writes it back in a transaction. A room keeps it in
the server instead. `with_rooms(on_message, on_room)` wraps the message function, and `on_room` gets each event of
a room with the room's state and returns the next one. Calls for one room are made one at a time, in the
order their events came; different rooms run side by side in the workers. A room is also a topic, so
`publish_held(room.name, m)` reaches its members.

```vo
import std.websocket;

# A heap of stones; each player takes 1 to 3 in turn; a player who waits 30 ticks (seconds) loses.
record Match {
    heap: int;
    turn: int;
    waited: int;
}

fn tell(room: websocket.Room, line: str) uses serve {
    match websocket.publish_held(room.name, websocket.Message.text(line)) {
        case ok(_) {
        }
        case err(_) {
        }
    }
}

# "take N" as N; 0 for anything else.
fn taken(t: str) -> int {
    if len(t) < 6 or slice(t, 0, 5) != "take " {
        return 0;
    }
    match parse_int(slice(t, 5, len(t))) {
        case ok(k) {
            return k;
        }
        case err(_) {
            return 0;
        }
    }
}

fn on_room(n: int, room: websocket.Room, m: Match, e: websocket.RoomEvent) -> result[Match] uses serve {
    match e {
        case message(said) {
            match said.message {
                case text(t) {
                    let k = taken(t);
                    if k < 1 or k > 3 or k > m.heap {
                        return ok(m);
                    }
                    tell(room, said.from.text + " took " + str(k));
                    return ok(new Match { heap: m.heap - k, turn: 1 - m.turn, waited: 0 });
                }
                case binary(_) {
                    return ok(m);
                }
            }
        }
        case tick(t) {
            if m.waited + 1 + t.skipped >= 30 {
                tell(room, "too slow: the match is over");
                try map_err(websocket.close_room(room), websocket.room_error_text);
            }
            return ok(new Match { heap: m.heap, turn: m.turn, waited: m.waited + 1 + t.skipped });
        }
        case gone(g) {
            tell(room, g.who.text + " left");
            return ok(m);
        }
        case joined(_), left(_), closing(_) {
            return ok(m);
        }
    }
}
```

The message function opens a room when it pairs two players, `open_room("match:" + str(id), new Match {
heap: 21, turn: 0, waited: 0 }, [a, b], 1000)`, with a tick of 1,000 ms; `join_room`, `leave_room`,
`set_tick` and `close_room` change it from any handler, the message function, the room function or the
background function. A member's messages, its end (`gone`), its joining and leaving, the ticks and the
room's last call (`closing`) all go to `on_room`; conversations in no room go to `on_message` as before.

A tick comes about every period. One that comes due while a call of the room runs or another tick waits
is skipped, not queued, and the next tick says how many were skipped, so a game steps by elapsed time. A call
that fails, or returns a state larger than the limit, leaves the state as it was and is logged
(`room_failed`); each room is logged once when it ends (`room_closed`), and the gauge `http_rooms_open`
counts them. In a server given a teardown ([Stopping](operating.md#cleaning-up)) each room gets its
`closing` call when the server stops, so the program can save it.

The state's type is one the program chooses, made of data (`S: json`: no functions), and one per
server; kinds of room are cases of a variant. It is kept as bytes between calls, at most 64 KiB per room
and 1,024 rooms (`with_rooms_limited` sets other limits), so the server stays small and its pauses
short. Keep large or lasting data (accounts, history, results) in the database, and save what must
survive the process in the `closing` call. Tests call `on_room` with a state and an event, with rooms from
`scripted_room`; `room_state` and `room_opened` read what the program did.

## How many conversations a server holds

A conversation holds one of `serve_workers`' processes for as long as it lasts, where a request holds
one for milliseconds. Each route therefore says how many of its conversations the server holds at once
(`max_open`; 0 means half the workers), and the server never gives away its last free worker. A
request beyond the bound is answered 503 with `Retry-After`, and ordinary requests go on being answered.
A server needs at least two workers to hold a conversation. Under `serve`, which answers one request at
a time, a conversation is possible but the server answers nothing else while it lasts.

When the server is told to stop (SIGTERM or Ctrl-C, with or without `--drain`), each WebSocket is
closed with code 1001 ("going away") and each stream ends; a handler that ignores this is ended at the
drain limit, like a slow request. `--timeout` limits a handler until it opens its conversation, not the
conversation itself, which its time limits, its client and the bound keep in check.

With `request_logs` a conversation is logged once, when it ends, with its duration and why it ended
(`end`: `done`, `client_gone`, `closed 1000`, ...). The gauge `http_conversations_open` counts the
conversations being held.

A conversation held with `ws_hold` holds no worker either. A server holds up to `max_held` of them
(1,000 unless set; held streams and held conversations together are at most 4,096). Each is logged once
when it ends, in a record `held_ended` with its accepting request's `request_id`, its `id`, duration,
messages received and sent, and why it ended; a failing message function adds `held_failed`.

A stream handed over with `subscribe` holds no worker and does not count against `max_open`. Its
request is logged at once with `end` `held`, and the server writes a record `stream_ended` when it
ends, with that request's `request_id`, its duration, the events it was sent and why it ended
(`client_gone`, `not_reading`, `stopping`). The gauge counts it too.

## Testing

Write the function that talks over any effect, `[E: effects](s: Socket[uses E])` or
`(s: EventStream[uses E])`, and a test runs it on a scripted socket or stream, with no port and no
effect. `scripted_socket(incoming)` gives the messages of `incoming` and then a close, and
`scripted_stream()` keeps what is sent.

```vo-test
import std.websocket;

fn shout[E: effects](s: websocket.Socket[uses E]) -> result[void] uses E {
    match websocket.receive_message(s, 0) {
        case ok(m) {
            match m {
                case text(t) {
                    return map_err(websocket.send_text(s, upper(t)), websocket.ws_error_text);
                }
                case binary(_) {
                    return ok();
                }
            }
        }
        case err(_) {
            return ok();
        }
    }
}

test "answers in capitals" {
    let s = websocket.scripted_socket([websocket.Message.text("hi")]);
    expect(shout(s) == ok());
    expect(websocket.sent_messages(s) == [websocket.Message.text("HI")]);
}
```

```output
PASS answers in capitals (0ms)
1 passed, 0 failed
```

A handler that subscribes or publishes is tested by calling it. Outside a server, `vo test` remembers
what a test subscribed and published: `subscribed()` gives the subscribes with their topics and first
events, `published(topic)` the events sent to a topic, and `publish` answers with the number of the
test's subscribes that name the topic.

```vo-test
import std.http;
import std.sse;

fn bell(r: http.Request, user: str) -> http.Response uses serve {
    let options = new sse.HeldOptions { headers: new list[http.Header], max_held: 0 };
    return sse.subscribe(r, options, ["user:" + user], [new sse.StreamEvent { name: "unread", data: "3", id: "" }]);
}

test "a mention reaches the user's bell" uses serve {
    let r = new http.Request { method: "GET", path: "/bell/7", query: "", headers: new list[http.Header], body: "", peer: "" };
    expect(bell(r, "7").status == 200);
    expect(sse.subscribed()[0].topics == ["user:7"]);
    expect(sse.publish("user:7", new sse.StreamEvent { name: "unread", data: "4", id: "" }) == ok(1));
    expect(sse.published("user:7")[0].data == "4");
}
```

```output
PASS a mention reaches the user's bell (0ms)
1 passed, 0 failed
```

A message function is tested by calling it with a conversation from `scripted_held(text, topics)`.
Outside a server, `held_sent(id)` gives what a conversation was sent, `held_published(topic)` what went
to a topic and `held_state(id)` its topics now, and `held_accepted()` what the test's `ws_hold` calls held.

```vo-test
import std.websocket;

fn on_message(c: websocket.HeldConversation, m: websocket.Incoming) -> result[void] uses serve {
    match m {
        case text(t) {
            return map_err(websocket.join_topic(c.id, t), websocket.held_error_text);
        }
        case binary(_), ended(_) {
            return ok();
        }
    }
}

test "a player asks to join a room" uses serve {
    let ann = websocket.scripted_held("ann", ["lobby"]);
    expect(on_message(ann, websocket.Incoming.text("room:7")) == ok());
    expect(websocket.publish_held("room:7", websocket.Message.text("hi")) == ok(1));
    expect(websocket.held_sent(ann.id) == [websocket.Message.text("hi")]);
}
```

```output
PASS a player asks to join a room (0ms)
1 passed, 0 failed
```

The client side is tested on a recording. `vo test --record` keeps what a test received from a stream
or a WebSocket (and what it sent, with `Authorization` and `Cookie` values as `[redacted]`), and
`vo test --replay` runs it offline, reporting the first send that differs.

## Replay

A recording of a program holds every event and message it received, every time limit that passed and
how each conversation ended; `vo replay` gives them back in the same order without a network. For a
server, the recording holds each conversation with its request, and the handler runs again on it.
A conversation's part of a recording grows until it ends, so record conversations of bounded length.
A subscribe and a publish are recorded with their answers, and so are a hold and every operation on
held conversations. A replay holds no stream, and each message a conversation delivered runs the
message function again in its turn, the stop's ends included. A replay runs the teardown once, at its
end. A replay does not run a server's background function; what it wrote is in the recording and is
written again.

## What is left out

No state kept per topic (topics carry messages; the program keeps the rest), no stored events for a client that connects again, no automatic reconnection (the program
reads again from `last_id`), no compression, no fragments in the program's hands (messages are whole,
at most 16 MiB), and no HTTP/2.
