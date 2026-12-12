# Codes: files embedded in a program

| Code | Name | Exit | Fixable | Notes |
|---|---|---|---|---|
| E0218 | `embed_file` | 65 | sometimes | an embedded file's path is not a literal or a constant, or the file is missing, not a regular file, outside the repository, larger than 16 MiB, not UTF-8 for `embed`, or named in a package |
