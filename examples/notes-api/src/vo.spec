# What the notes API must do. `vo spec status src/main.vo` says where each requirement stands.
notes/list GET /notes lists the notes as JSON.
notes/add POST /notes adds a note and gives it the next id.
notes/refused A missing, empty or too long text is refused with the reason.
notes/one One note can be read, marked done and deleted.
paths Unknown notes and paths are 404, other methods 405.
storage The notes are kept in the database under data/ and nowhere else.
    uses api.Storage
log A created note is logged with its request's id.
metrics /metrics counts created notes and requests by route.
health /live and /ready answer apart from /health.
