# Data model: spec 088

- **Url** (std.http, exported): `tls: bool`, `host: str` (lower case, non-empty, no `@`, not an IPv6
  literal), `port: int` (1–65535; 80/443 by default), `target: str` (path and query, starts with `/`, no
  fragment).
- **Width table** (generated, `src/text_width_table.c`): sorted ranges for zero width, wide, Emoji,
  Extended_Pictographic; Unicode 16.0.0.

See [contracts/functions.md](contracts/functions.md).
