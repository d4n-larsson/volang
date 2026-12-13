# vo doc

`vo doc` prints the documentation of the builtins, the standard library and the program's packages: every module, one module's items, or one item with its exact signature, effects and an example.

## Synopsis

```text
vo doc [--json] [NAME]
vo doc [--json] ENTRY.vo NAME
```

`NAME` is one of:

- nothing: every builtin (one line each, with its note), then every standard module and every package
  module of the nearest `vo.packages` (looked up from the current directory), each with its one-line
  description;
- a module, such as `std.json` or a package module `money.format`: every item in source order, its
  signature and description;
- an item, such as `std.json.parse_json` or a builtin such as `print`: its signature, description and example.

With a program before the name, `NAME` is an item of the program itself (`vo doc main.vo total`), or,
written with a dot, a module or item as above with the packages of the program's `vo.packages`, looked up
from the entry file's directory, so `vo doc src/main.vo money.format` works from the directory above `src/`.

The same documentation is on this site under [Standard library](../std/index.md). How to import it is in
the reference's [Standard library and packages](../reference/standard-library-and-packages.md).

## Options

| Option | Meaning |
|---|---|
| `--json` | One `doc` record per item, then a `summary` record. |

## Output

Text, on stdout: one signature per line, its description indented below it (in a list, its first
paragraph; for a single item, every paragraph), and for a single item an `example:` line written
`EXPR is VALUE` for each of its examples. A function's effects are part of its signature
(`fn get(url: str) -> result[Response] uses net`).

With `--json`, each item is a `doc` record: `module`, `name`, `item` (`fn`, `record`, `variant`, `builtin`
or `module`), `signature`, `description` with its first paragraph as `summary`, and, when there is one,
`example` with every example as `examples`. Functions add `tparams`,
`params` (`{name, type}`), `returns` and `effects`; records add `fields`, variants `cases`. A `summary`
with `"command":"doc"` and `items` ends the output:

```json
{"v":1,"kind":"doc","module":"std.text","name":"pad_left","item":"fn","signature":"fn pad_left(s: str, width: int, fill: str) -> str","tparams":[],"params":[{"name":"s","type":"str"},{"name":"width","type":"int"},{"name":"fill","type":"str"}],"returns":"str","effects":[],"description":"s padded on the left with fill (one character) to width characters.","summary":"s padded on the left with fill (one character) to width characters.","example":"pad_left(\"7\", 3, \"0\") is \"007\"","examples":["pad_left(\"7\", 3, \"0\") is \"007\""],"use":"text.pad_left"}
{"v":1,"kind":"summary","command":"doc","errors":0,"warnings":0,"truncated":0,"files":0,"items":1}
```

An unknown name is [T0010](../errors/T0010.md), with the closest name when there is one:
``error[T0010]: Nothing is documented as `std.text.pad_lft`; `vo doc` lists the builtins and modules. Did you mean `std.text.pad_left`?``

## Exit statuses

| Status | When |
|---|---|
| 0 | Printed. |
| 64 | Unknown name ([T0010](../errors/T0010.md)), or more than one name ([T0001](../errors/T0001.md)). |
| 65 | A package to document fails its check (for example its hash changed, [E0701](../errors/E0701.md)). |

## Example

Looking up one function before using it:

```vo
import std.text;

fn main() uses console {
    print(text.pad_left("7", 3, "0"));
}
```

```console
$ vo doc std.text.pad_left
fn pad_left(s: str, width: int, fill: str) -> str
    s padded on the left with fill (one character) to width characters.
    use: import std.text; then text.pad_left
    example: pad_left("7", 3, "0") is "007"
$ vo doc --json std.text.pad_left
{"v":1,"kind":"doc","module":"std.text","name":"pad_left","item":"fn","signature":"fn pad_left(s: str, width: int, fill: str) -> str","tparams":[],"params":[{"name":"s","type":"str"},{"name":"width","type":"int"},{"name":"fill","type":"str"}],"returns":"str","effects":[],"description":"s padded on the left with fill (one character) to width characters.","summary":"s padded on the left with fill (one character) to width characters.","example":"pad_left(\"7\", 3, \"0\") is \"007\"","examples":["pad_left(\"7\", 3, \"0\") is \"007\""],"use":"text.pad_left"}
{"v":1,"kind":"summary","command":"doc","errors":0,"warnings":0,"truncated":0,"files":0,"items":1}
$ vo doc print
print (s: str)
    stdout, adds `\n`
$ vo doc std.text
fn starts_with(s: str, prefix: str) -> bool
    Whether s starts with prefix.
fn ends_with(s: str, suffix: str) -> bool
    Whether s ends with suffix.
fn contains(s: str, sub: str) -> bool
    Whether sub occurs in s.
fn replace(s: str, old: str, replacement: str) -> str
    s with every occurrence of old replaced by replacement, left to right (an empty old is R0007).
fn repeat(s: str, n: int) -> str
    s repeated n times ("" when n <= 0).
fn pad_left(s: str, width: int, fill: str) -> str
    s padded on the left with fill (one character) to width characters.
fn pad_right(s: str, width: int, fill: str) -> str
    s padded on the right with fill (one character) to width characters.
fn align_left(s: str, width: int) -> str
    s, then spaces up to width columns (display_width, spec 114): s aligned left in a column.
fn align_right(s: str, width: int) -> str
    Spaces, then s, up to width columns (display_width, spec 114): s aligned right in a column.
fn lines(s: str) -> list[str]
    The lines of s: split on newlines, a trailing carriage return dropped, no final empty line.
fn words(s: str) -> list[str]
    The words of s: runs of characters between spaces, tabs, newlines and carriage returns.
fn char_count(s: str) -> int
    The number of characters (code points) in s; len(s) counts bytes.
fn equal_fold(a: str, b: str) -> bool
    Whether a and b are equal when letter case is ignored (lower(a) == lower(b)): Latin, Greek and Cyrillic letters.
fn display_width(s: str) -> int
    How many columns s takes in a terminal (spec 088, Unicode 16): 2 for East Asian wide and fullwidth characters and emoji, 0 for controls, combining marks, joiners, variation selectors and skin-tone modifiers, 1 for the rest; an emoji sequence joined by U+200D or with a skin tone is one 2-column cell, a flag 2, and VS16/VS15 make a character 2/1 columns.
fn trim_start(s: str) -> str
    s without the whitespace trim removes (space, tab, line breaks and other ASCII 9 to 13) at its start only.
fn trim_end(s: str) -> str
    s without the whitespace trim removes at its end only.
fn rfind(s: str, sub: str) -> int
    The byte offset of the last occurrence of sub in s, or -1 (find gives the first); an empty sub is found at len(s).
fn find_from(s: str, sub: str, from: int) -> int
    The byte offset of the first occurrence of sub in s at or after byte from, or -1 (find starts at 0); a from below 0 is 0.
fn html_escape(s: str) -> str
    s with `&`, `<`, `>`, `"` and `'` as `&amp;`, `&lt;`, `&gt;`, `&quot;` and `&#39;` (spec 114), everything else as it is: safe as the text of an HTML element and inside a quoted attribute, for a mail body or an error page.
fn html_unescape(s: str) -> str
    s with its HTML character references decoded, once each (spec 114): the named ones of HTML 4 and `&apos;`, decimal (`&#233;`) and hex (`&#xE9;`); a number that is 0, a surrogate or above U+10FFFF is U+FFFD; anything else, a name it does not know or a reference without its `;`, is left as written.
fn truncate(s: str, columns: int, ellipsis: str) -> str
    s cut to at most columns columns (display_width) with ellipsis at the end, s itself when it fits (spec 114): the longest start of s that fits with the ellipsis, without its trailing white space; it never splits a character from its marks, an emoji sequence or a flag. With columns narrower than the ellipsis, as much of the ellipsis as fits.
fn fit_columns(s: str, columns: int) -> str
    s in exactly columns columns: cut as truncate(s, columns, "…") does, then padded with spaces (spec 114).
fn wrap(s: str, columns: int) -> list[str]
    s as lines of at most columns columns (spec 114): broken at spaces (dropped there; a run of spaces between words on one line becomes one), a newline also breaks, and a word wider than columns is split between characters.
fn is_letter(c: str) -> bool
    Whether c, one character, is a letter (Unicode 16 general category L, spec 114); c must be one character (R0012).
fn is_digit(c: str) -> bool
    Whether c, one character, is an ASCII digit 0 to 9 (spec 114); c must be one character (R0012).
fn is_space(c: str) -> bool
    Whether c, one character, is white space (Unicode White_Space: space, tab, line breaks, no-break and other spaces, spec 114); c must be one character (R0012).
fn has_control(s: str, allow_newline: bool) -> bool
    Whether s has a control character: C0 (U+0000 to U+001F), DEL or C1 (U+0080 to U+009F); a newline (U+000A) is allowed when allow_newline is true (spec 114).
fn strip_control(s: str, keep_newline: bool) -> str
    s without its control characters (those has_control finds); newlines stay when keep_newline is true (spec 114).
fn squish(s: str) -> str
    s with each run of white space (is_space) as one space, and none at either end (spec 114).
fn slug(s: str) -> str
    s as a slug (spec 114): letters lower-cased, letters and ASCII digits kept, each run of anything else one "-", none at either end; letters outside ASCII stay (for an ASCII-only slug, check the result with a regex).
fn distance(a: str, b: str) -> int
    The edit distance between a and b in characters (spec 114): the fewest insertions, deletions, substitutions and swaps of two neighbours (optimal string alignment) that turn a into b.
fn closest(s: str, options: list[str], max_distance: int) -> Option[str]
    The option nearest to s by distance, at most max_distance away, the first of them on a tie; none when no option is that near (spec 114). For "did you mean".
fn fill_template(template: str, values: map[str, str]) -> result[str]
    template with each {name} replaced by values[name] (spec 117); {{ and }} are literal braces, and a value is not filled again. err("fill: no value for {name}") names a placeholder values lacks, so a typo in a template is found; err("fill: an unclosed { at byte N").
```

A package's modules are documented the same way once it is in `vo.packages`; see [vo package](package.md).
