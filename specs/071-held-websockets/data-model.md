# Data model: held WebSocket conversations

## In the server process (C, `src/held.c` and `src/held_ws.c`)

The held table of spec 070 gains a kind per row. Parallel static arrays of 4,096 entries, none over
32 KiB; pointers in arrays of their own (the collector scans them as globals).

| Field | Kind | Of | Meaning |
|---|---|---|---|
| `h_fd`, `h_topics`, `h_label`, `h_out`, `h_off`, `h_started`, `h_written`, `h_waiting` | both | spec 070 | descriptor, topics, request id, queued output and its times |
| `h_kind` | both | new | 0 free, 1 stream, 2 conversation |
| `hw_gen` | conversation | new | the row's generation; id = row + 4,096 × gen |
| `hw_text` | conversation | new | the identifying text (`Str`) |
| `hw_proto` | conversation | new | the sub-protocol (`Str`, "" for none) |
| `hw_limit` | conversation | new | the largest message, bytes |
| `hw_in` | conversation | new | an incomplete frame's bytes (`SB`, 0 while none) |
| `hw_parts`, `hw_part_kind` | conversation | new | a fragmented message being put together (`SB`, 0 while none), its kind |
| `hw_queue`, `hw_queued`, `hw_queue_bytes` | conversation | new | messages waiting to be delivered (`SB`: kind byte, length, bytes per message), how many, their bytes |
| `hw_busy` | conversation | new | a message of this row is being handled by a worker |
| `hw_ready_at` | conversation | new | arrival stamp while on the ready list, else 0 |
| `hw_heard` | conversation | new | when the last frame arrived |
| `hw_closing` | conversation | new | when a close was sent and the client's is awaited, else 0 |
| `hw_end`, `hw_code` | conversation | new | the end reason and code once ended (the row waits for its end item's delivery) |
| `hw_received`, `hw_sent` | conversation | new | counts for the log record |

### States of a conversation row

```text
free ──hold──▶ open ──client close / hang-up / silence / not reading / too large / close_held / failure──▶ ended
                 │                                                                                        │
                 └── reading paused (queue at 64 messages or 1 MiB) ◀──▶ open                              │
ended: socket closed (after the closing exchange, at most 5 s), end item queued ──delivered──▶ free (gen + 1)
stop (any state): close 1001, log `stopping`, no end item ──▶ free
```

A row is never free while its end item waits, so the bound counts it until the program has heard of
the end.

### Ready list

Rows with `hw_queued > 0`, `hw_busy == 0`, ordered by `hw_ready_at` (stamped from the counter that
numbers requests). The dispatcher compares the head with the oldest complete request.

## Between processes

| Message | From → to | Content | Answer |
|---|---|---|---|
| request pipe, kind 1 | server → worker | `{number, length, 1}` then the delivery text | `TW_RESPONSE` (ok byte, error text) |
| `TW_HOLD`, kind 2 | worker → server | bound, largest message, text, topics; 101 answer and first frames | pair: grant byte + id (8 bytes) or refusal byte |
| `TW_HELD_OP` | worker or background → server | op (send, publish, join, leave, close), id, topic, left-out id, code, frame bytes | pair: status byte (done, gone, stopping) + count (8 bytes) |

Delivery text (read by the vo wrapper): lines `id`, `text` (length-prefixed), topics (count, then one per
line), then `t` + text, `b` + bytes (length-prefixed), or `e` + reason word, code, reason (length-prefixed).

## In vo (`std.websocket`)

See [contracts/held-websockets.md](contracts/held-websockets.md) for the records and variants
(`HoldOptions`, `HeldId`, `HeldConversation`, `Incoming`, `Ending`, `HeldError`, `HeldAccept`,
`HeldState`). Validation rules (enforced in vo, sizes checked again in C):

- topic: 1 to 200 bytes, no CR, LF, NUL; 1 to 16 per conversation, duplicates counted once;
- identifying text: at most 1,000 bytes, no NUL;
- `max_held`: 0 or 1 to 4,096; `max_message`: 0 or 1 to 16,777,216;
- a message sent or published: at most 1 MiB as framed; a close code that may be sent and a reason of at
  most 123 bytes (as `close_socket`).

## Recording (`src/replay.c`)

| Event | Kind | Where | Payload |
|---|---|---|---|
| `held_accept` | 39 | the accepting request's block | the id, or the refusal |
| `held_delivery` | 40 | starts a delivery's block | the delivery text |
| `held_op` | 41 | inside a block | op, status, count |
