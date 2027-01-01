# What the service must do. `vo spec status src/main.vo` says where each requirement stands.
items POST /items adds an item with the next id, and GET /items lists the items as JSON.
items/one One item can be read and deleted.
items/refused A missing text is refused with 400, an empty one with 422, an unknown item or path with 404.
health GET /health answers 200 while the service runs.
