# What the notes API must do. `vo spec status src/main.vo` says where each requirement stands.
FR-001 GET /notes lists the notes as JSON.
FR-002 POST /notes adds a note and gives it the next id.
FR-003 A missing, empty or too long text is refused with the reason.
FR-004 One note can be read, marked done and deleted.
FR-005 Unknown notes and paths are 404, other methods 405.
FR-006 The notes are kept in the database under data/ and nowhere else.
    uses api.Storage
FR-007 A created note is logged with its request's id.
FR-010 /metrics counts created notes and requests by route.
FR-015 /live and /ready answer apart from /health.
