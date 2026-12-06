# Feature Specification: Event streams the server holds, not a worker

**Feature Branch**: `070-held-streams`

**Created**: 2026-11-30

**Status**: Implemented

**Input**: User description: "Event streams the server holds, not a worker (std.sse topics). Today (spec
063) serve_events keeps the handler, and so one serving process, busy for as long as the stream is open:
at most 63 streams, and every open stream is a worker ordinary requests cannot use. An application whose
streams are notifications (kvitter: the bell's unread counts, the inbox, 'new posts' on a timeline; 12 of
an instance's 16 workers held, the rest of the users fall back to polling) needs hundreds of idle streams
per instance. Build: subscribe (a handler hands its stream to the server under topic names and returns),
publish (any handler sends an event to a topic's streams), the server keeping the streams (keep-alive,
dropping dead clients, a bound, the gauge, the log, the stop), one background function per server that
may publish (events from outside, e.g. Postgres notifications), the same in the single-process server
and in tests, record and replay. serve_events is unchanged. Out of scope: replay of missed events from
the server, WebSocket rooms, publishing across hosts, per-topic authorization."

Background: spec 063 gave a server event streams, and decided that each is held by the handler that
answers it. A handler runs in one serving process, so a stream costs a process for as long as the browser
tab is open. That spec said so ("a service for thousands of idle browser connections is not what this
builds") and left broadcast for later. Kvitter is now at that limit: its three live streams per page are
all of the kind "something changed for you", one instance holds 12 of them in its 16 processes, the 13th
user polls, and with 12 open only 4 processes answer everything else.

Such a stream is idle nearly always, and what it sends is decided elsewhere: by the request that wrote
the post, or by another instance through the database. Nothing about it needs a handler that waits. The
server's own process already keeps every connection between requests; it can keep these too.

What this spec must keep:
- **Every existing program** behaves as before and compiles unchanged; `serve_events` and its bound are
  as spec 063 left them, for a stream a handler computes itself.
- **Principle III**: a recording replays to the same output and exit status with no network.
- **Principle V**: the smallest surface that covers the need: no rooms, no presence, no stored history.

## User Scenarios & Testing *(mandatory)*

The users: AI coding agents writing a vo service that tells signed-in browsers when something changed,
the people who review that service, and the people who operate it.

### User Story 1 - A stream that costs no worker (Priority: P1)

An agent writing kvitter's bell answers the stream's request in a handler as before: it checks who asks,
loads their unread counts, and then, instead of waiting in the handler, hands the stream to the server
under the topic of that user, with the counts as the stream's first event. The handler returns; the
process answers the next request. Later, the handler of the request that creates a reply publishes an
event to that user's topic, and the browser receives it.

**Why this priority**: it is the limit that was hit; with it alone a one-instance service has live
streams for all its users.

**Independent Test**: a server with 2 workers; 200 clients open the stream; an ordinary route still
answers in its usual time; one request publishes to a topic 50 of them hold; exactly those 50 receive
the event, once.

**Acceptance Scenarios**:

1. **Given** a handler that subscribes its request to a topic with two first events, **When** a client
   opens the route, **Then** the client receives an event stream's head and the two events in order, and
   the handler's process is free as soon as the handler returned.
2. **Given** streams held on topics `a` and `b`, **When** a handler publishes an event to `a`, **Then**
   every stream on `a` receives it once, no stream on `b` does, and the publisher is told how many
   streams it went to.
3. **Given** a stream subscribed to several topics, **When** events are published to each, **Then** it
   receives them all, in the order the server took them.
4. **Given** one publisher that publishes events 1 to 1,000 to a topic, **When** a held stream reads,
   **Then** it receives them in that order, none twice, none missing.
5. **Given** a topic no stream holds, **When** a handler publishes to it, **Then** the result is 0
   streams and no error.
6. **Given** a server with W workers and 10 × W held streams, **When** ordinary requests arrive,
   **Then** all W workers answer them, at the throughput of the same server with no stream held.
7. **Given** a handler that subscribes and whose later steps add headers or fail, **When** it returns,
   **Then** the client has the stream regardless (as with `serve_events`), and the request log has one
   line for the request.

---

### User Story 2 - The server looks after what it holds (Priority: P1)

An operator runs the service behind a proxy. Streams that say nothing for a while must not be cut by
the proxy; a browser that vanished must not be kept; one slow reader must not delay the others; the
number held must be bounded, visible, and ended in an orderly way when the service stops.

**Why this priority**: without it the first story trades a known small limit for unbounded held
connections, which is worse.

**Independent Test**: hold streams, of which some clients disappear, one stops reading, and one reads
slowly; publish steadily; observe the comments on idle streams, the dropped ones, the gauge, the log
lines and the stop.

**Acceptance Scenarios**:

1. **Given** a held stream nothing is published to, **When** time passes, **Then** it receives a
   comment line at least every 25 seconds, and the client is handed no event.
2. **Given** a held stream whose client closed the connection, **When** the server next writes to it
   or notices the close, **Then** the stream is dropped and logged once with its request id, duration
   and the reason `client_gone`.
3. **Given** a held stream whose client takes nothing while events are published to it, **When** 30
   seconds pass or the events waiting for it exceed 1 MiB, **Then** it is dropped with the reason
   `not_reading`; other streams on the topic received every event meanwhile, without delay.
4. **Given** the bound on held streams is reached, **When** another handler subscribes, **Then** the
   client gets 503 with `Retry-After`, the handler sees that answer as its response, and nothing is
   held.
5. **Given** held streams, **When** the server is told to stop, **Then** each is closed at once and
   logged with the reason `stopping`; they do not delay the stop.
6. **Given** held streams and streams held by handlers (`serve_events`), **When** the metrics are
   read, **Then** `http_conversations_open` is their sum.
7. **Given** a worker that ends unexpectedly, **When** it is replaced, **Then** the held streams are
   untouched.

---

### User Story 3 - Events from outside the server's requests (Priority: P2)

Kvitter runs several instances on one host. A reply written through instance A must reach a bell held
by instance B. The instances already share a channel (Postgres notifications, spec 069). The agent gives
the server one background function: it runs beside the workers for as long as the server runs, waits for
notifications on its own database connection, and publishes each to the topic it names. One connection
and one process per instance replace one of each per open stream.

**Why this priority**: a one-instance service does not need it (story 1's publish is enough); a service
on several instances, or one whose events come from a queue or a timer, cannot use held streams without
it.

**Independent Test**: a server with a background function that publishes a counter to a topic every
100 ms; a held stream on that topic receives the numbers in order while ordinary requests are answered.

**Acceptance Scenarios**:

1. **Given** a server started with a background function, **When** it serves, **Then** the function
   runs once, in its own process, after its own run of the setup, and may publish; ordinary requests
   are never given to it.
2. **Given** a background function that returns or fails, **When** that happens, **Then** the failure
   is written to the server's log, and the function is started again after a pause that grows from 1
   second to at most 30 seconds; the server goes on serving meanwhile.
3. **Given** a server told to stop, **When** it stops, **Then** the background process is ended with
   it, without waiting for the function to return.
4. **Given** a server started without a background function, **When** it serves, **Then** nothing
   differs from today.
5. **Given** two instances of one service and a background function that relays the shared channel,
   **When** a handler of one instance notifies the channel, **Then** streams held by both instances
   receive the event.

---

### User Story 4 - Test, record and replay (Priority: P2)

An agent tests a subscribing handler and a publishing one without a server and without a network: the
test calls the handlers and then asks what was subscribed and what each topic was sent. A reviewer
replays a recording of the running service and gets the same output.

**Why this priority**: Principles III and IV; a feature a test cannot reach is not done, but stories 1
and 2 can be demonstrated before it.

**Independent Test**: a `vo test` that calls a subscribing handler and a publishing handler in its own
process and compares the subscriptions and the events per topic; a recording of story 1's server
replayed with the network off.

**Acceptance Scenarios**:

1. **Given** a test that calls a subscribing handler outside a server, **When** it runs, **Then** the
   handler gets the response it would get from a server that took the stream, and the test can read the
   topics and first events of what was subscribed.
2. **Given** a test that calls a publishing handler, **When** it runs, **Then** the test can read the
   events published to each topic, in order, and the publisher was told the number of subscriptions the
   test made to that topic.
3. **Given** `vo run --record` of a server with subscribers, publishers and a background function,
   **When** the recording is replayed, **Then** output and exit status equal the run's, no connection
   is opened, and each publish returns the number it returned in the run.
4. **Given** the single-process server (`http.serve`), **When** handlers subscribe and publish,
   **Then** the results are those of the concurrent server (the streams are held between requests, and
   written to when a handler publishes); it has no background function.

---

### Edge Cases

- A topic name that is empty, longer than 200 bytes, or has a line break or NUL: an error value from
  subscribe (the 500 answer, as for invalid options) and from publish; nothing is sent.
- An event with a line break or NUL in its name or id: refused as `send_event` refuses it.
- An event larger than 1 MiB as the stream carries it: publish refuses it (`too_large`).
- Subscribing with no topic, or more than 16: refused. The same topic twice: counted once.
- Subscribe called outside a serving handler, or twice for one request, or after the connection was
  taken by `serve_events`: the 500 answer of spec 063's "no connection".
- The client sent bytes after its request: refused as spec 063 does (400).
- Publish outside a running server (and outside a test): 0 streams, no error — a program's other code
  paths need not know whether a server runs. [Recorded as a choice under Assumptions.]
- A publish and a subscribe to the same topic at the same moment: the stream receives the event or
  not, by the order in which the server took the two; it never receives an event partly.
- A client that connects, is held, and never reads at all: dropped by story 2, scenario 3, at the
  first event or comment it does not take in 30 seconds.
- A burst of publishes larger than what a stream's client takes at once: the events wait for that
  stream up to the 1 MiB of story 2, scenario 3.
- A publisher faster than the server writes: the publish waits (it returns when the server took the
  event), so memory stays bounded and the publisher is slowed, not the streams' readers.
- The server stops while a publish is in flight: the publish returns 0 or the count; no error is
  raised in the handler.
- More held streams than the process may have open files: subscribe is refused as "busy" (503) from
  the point where the server cannot hold one more connection, and accepting ordinary requests keeps
  working.

## Requirements *(mandatory)*

### Functional Requirements

**Subscribing**

- **FR-001**: A handler of a running server MUST be able to answer its request with an event stream
  that the server holds: it names 1 to 16 topics and gives the events to send first; the client receives
  the stream's head and those events, in order, before anything published.
- **FR-002**: Subscribing MUST return at once with the response the server's steps and request log see
  (as `serve_events` does: status 200 and a marker that the stream is held); the serving process MUST be
  free for the next request when the handler returns.
- **FR-003**: The stream's head MUST be that of `serve_events` (same content type, no caching, no
  proxy buffering, the program's extra headers under the same rules).
- **FR-004**: A subscribe that cannot be granted MUST answer the client itself and give the handler
  that answer: 503 with `Retry-After` at the bound, 400 for bytes after the request, 500 outside a
  serving handler or for invalid topics or options.

**Publishing**

- **FR-005**: Any handler of the server, and the background function, MUST be able to publish one
  event to one topic; every stream that holds the topic when the server takes the event receives it
  exactly once; the publisher gets the number of such streams.
- **FR-006**: Events published by one process to one topic MUST reach each stream in the order
  published. Across processes the order is the one in which the server took them, the same for every
  stream.
- **FR-007**: Publish MUST validate the topic and the event as subscribe and `send_event` do, and
  refuse an event over 1 MiB, each as an error value; a topic nobody holds is not an error.
- **FR-008**: Publishing MUST NOT wait for any client: a stream that does not take its events is the
  server's to drop (FR-011), and never delays the publisher beyond the server taking the event.

**Holding**

- **FR-009**: The number of streams a server holds MUST be bounded by a number the program sets (1 to
  4,096), 1,000 when it sets none; the bound is independent of the number of workers and of the bound
  on `serve_events` conversations.
- **FR-010**: A held stream that was sent nothing for 25 seconds MUST be sent a comment line.
- **FR-011**: A held stream MUST be dropped when its client has gone, when the client took nothing for
  30 seconds while something waited for it, or when more than 1 MiB waits for it. Dropping one stream
  MUST NOT affect another.
- **FR-012**: Holding streams MUST NOT take serving processes from ordinary requests, and MUST NOT
  slow them measurably (SC-002).
- **FR-013**: When the server is told to stop, held streams MUST be closed at once; they do not count
  as work to drain.
- **FR-014**: Each held stream MUST be logged once at its end with the request id of the request that
  subscribed it, its duration, the number of events it was sent and why it ended (`client_gone`,
  `not_reading`, `stopping`); the gauge `http_conversations_open` MUST include held streams.
- **FR-015**: A worker ending or being replaced MUST leave held streams as they are.

**Background function**

- **FR-016**: A program MUST be able to give the concurrent server one background function. The
  server runs it in a process of its own, after that process's own run of the setup and with the
  setup's result, for as long as the server runs. That process answers no requests. It has the effects
  its declaration states, as a handler has.
- **FR-017**: When the background function returns, fails with an error value, stops with a runtime
  error, or its process ends, the server MUST log it and start it again, waiting 1 second the first
  time and doubling to at most 30 seconds, back to 1 second once a run lasted a minute. The server keeps
  serving meanwhile. A failing setup of the background process counts as a failed run, not as the
  server's failure.
- **FR-018**: The background process MUST end when the server stops, without being waited for.
- **FR-019**: A server given no background function MUST behave exactly as today.

**Single-process server, tests, recording**

- **FR-020**: Subscribe and publish MUST work in the single-process server with the same results;
  its streams are looked after (FR-010, FR-011) whenever it is not inside a handler. It takes no
  background function.
- **FR-021**: Under `vo test`, outside a running server, subscribing MUST succeed without a
  connection and be remembered, and publishing MUST be remembered and return the number of remembered
  subscriptions to the topic; the test MUST be able to read both, and each test starts with none.
- **FR-022**: `vo run --record` and `vo replay` MUST cover subscribe (granted or the refusal),
  publish (its count) and what the background function wrote; a replay opens no connection, does not
  run the background function (as it starts no spec 047 worker) but writes its recorded output, and
  gives the run's output and exit status.

**General**

- **FR-023**: Every exported item MUST have a doc comment with examples that run. The guide MUST show
  a notification stream with subscribe and publish, the background function relaying an outside
  channel, and when to use `serve_events` instead; the reference stays within its token budget.
- **FR-024**: The feature MUST work on x86-64, ARM64 and RISC-V. Existing servers and tests MUST pass
  unchanged.
- **FR-025**: Failures MUST be error values or the documented HTTP answers, never a runtime error or
  a hang, whatever a client or a publisher sends.

### Key Entities

- **Topic**: a name (1 to 200 bytes of text without line breaks) that streams are held under and
  events are published to. It exists while a stream holds it; nothing is stored for it.
- **Held stream**: one client's connection, kept by the server: its topics, the request id of its
  request, when it started, what waits to be written to it.
- **Published event**: a `StreamEvent` of spec 063 (name, data, id) and the topic it goes to.
- **Background function**: one function of the program the server keeps running beside its workers.
- **Held-stream bound**: how many streams the server holds at once.

## Success Criteria *(mandatory)*

### Measurable Outcomes

- **SC-001**: A server with 2 workers holds 1,000 streams at once; an event published to a topic all
  of them hold reaches every one within 1 second on the development machine.
- **SC-002**: With 1,000 streams held and idle, the throughput of an ordinary route is at least 95% of
  the same server's with none held; with 16 workers all 16 answer ordinary requests.
- **SC-003**: The server's memory grows by no more than 16 KiB per idle held stream.
- **SC-004**: 100,000 events published by 4 concurrent handlers to 100 streams over 10 topics: every
  stream receives exactly the events of its topics, each once, per publisher in order.
- **SC-005**: Among 100 held streams of which 10 never read, the 90 others receive 10,000 published
  events with no event later than 1 second; the 10 are dropped and logged.
- **SC-006**: A stop signal ends a server holding 1,000 streams within 1 second beyond what it takes
  with none.
- **SC-007**: A background function that fails every time costs the server no requests: an ordinary
  route answers throughout, and the log has one line per failed run.
- **SC-008**: Kvitter's live routes moved to subscribe and publish with a relaying background function:
  one instance with 16 workers serves 500 live users with no page falling back to polling, using one
  database connection for listening instead of one per stream.
- **SC-009**: 100 recordings of a server with subscribers, publishers and a background function each
  replay to the output and exit status of their run with the network off.
- **SC-010**: Hostile peers (clients that close early, never read, send bytes after the request;
  topics and events at and over every limit) produce only the documented answers and error values.
- **SC-011**: Every doc example passes; the full suite passes on x86-64 and the feature's cases on
  ARM64 and RISC-V.

## Assumptions

These were decided without asking and are listed for review; the first four shape the scope.

- **`serve_events` stays.** A stream a handler computes itself (relayed model output, a job's
  progress it reads as it goes) keeps a worker, with spec 063's bound. Held streams are for events
  decided elsewhere.
- **Nothing is stored for a topic.** A client that reconnects gets no missed events from the server;
  the handler loads the current state and passes it as the first events (kvitter's counts). A
  `Last-Event-ID` is the handler's to read. Stored history per topic would be a queue with retention
  rules, which no present user needs.
- **The background function is part of this feature**, not a later one. Without it a service on more
  than one instance cannot use held streams, and that is kvitter's deployment. It is one function, not
  a table of jobs: a program that needs two things done in it does both in its loop.
- **One host.** The server publishes to the streams it holds itself. Instances reach each other
  through a channel the application already has (Postgres notify) and the background function.
- **The handler chooses the topics; that is the authorization.** A client cannot name a topic except
  through what the handler does with its request.
- **Publish outside a running server is 0, not an error**, so code shared by a server and a batch
  program need not branch. Under `vo test` it is remembered (FR-021).
- **Fixed times**: the comment interval (25 s) and the not-reading limit (30 s, as spec 063) are not
  options; the bound on held streams is.
- **A subscribe's first events and the head count against the same 1 MiB** as what waits for a stream.
- **Names are chosen in the plan.** Proposed: `sse.subscribe`, `sse.publish`, test readers beside
  `scripted_stream`, the bound as a field beside `max_open`, the background function as an addition to
  `serve_workers` and to `std.web`'s way of starting a server.
- **HTTP/1.1 only**, one connection per stream, as spec 063. A browser's limit of six connections per
  host is the application's to mind (kvitter's three streams per page could be one stream on three
  topics; that is the reason a stream may hold several).
- Out of scope: WebSocket rooms (the same holding, when a user needs it; built by spec 071), presence ("who is on this
  topic"), per-topic history and replay, publishing across hosts, compression, a browser-side script,
  more than one background function, a schedule for it.
