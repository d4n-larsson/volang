# Results: expected types through map_err

- `tests/cases/lambda_types/through_map_err`: three forms check and run (`2 4 6 8`); before, 15 errors
  (E0343, E0310, E0301, E0501).
- `tests/cases/lambda_types/through_map`: nested map_err and map's function (`10 12 14`); before, E0343
  and E0301 in both.
- The golden areas that check calls and inference (lambda_types, typed_errors, generic, check, func,
  workers, json_derive, web, sqlite: 276 cases) pass unchanged.
