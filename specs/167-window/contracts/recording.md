# Contract: recordings

One new event kind, `window`. Recordings without it replay as before.

```
{"v":1,"kind":"window","name":"open","result":"ok"}
{"v":1,"kind":"window","name":"open","result":"err","value":"refused No protocol specified"}
{"v":1,"kind":"window","name":"frame 1, checksum 9ae0daaf","result":"ok","value":""}
{"v":1,"kind":"window","name":"frame 2, checksum 5d1f00c2","result":"ok","value":"1 97 0 3 120 64"}
{"v":1,"kind":"window","name":"frame 3, checksum 5d1f00c2","result":"err","value":"closed"}
```

- `value` of a frame: its events, three numbers each ([data-model.md](../data-model.md)), separated by spaces. Of an `err`: the case, then its text.
- The checksum is CRC-32 over width and height (4 bytes each, low byte first) and the low 32 bits of each pixel (low byte first).
- Replay opens no window and does not wait. A count of numbers that is not a multiple of three, an unknown kind or a number out of range is a
  damaged recording, reported as for other kinds.
- A frame with other pixels is a changed program: *the program shows `frame 412, checksum …`, the recording has `frame 412, checksum …`*.
