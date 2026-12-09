# Data model: spec 090

- **N_ARM** (unchanged fields) gains the flag `NF_ARM_JOINED`: this pattern runs the next arm's body;
  its body field is empty. A group is a run of joined arms ending in an arm with a body.
- **E0416 grouped_arm_binding**: a pattern in a group that binds a name.

See [contracts/grouped-arms.md](contracts/grouped-arms.md).
