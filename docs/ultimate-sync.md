# Ultimate base sync

| Date | Base commit | Last port | How |
|---|---|---|---|
| 2026-12-11 | 8ebba8188c5c | 736 | Full rebase: the branch `ultimate` starts as the base's tree ([ultimate-rebase-plan.md](ultimate-rebase-plan.md)) |
| 2026-12-14 | 67a15767 | 773 | `tools/ult_port_sync.py` over the base's commits for ports 737-773 (143 files merged clean, 194 new, 3 conflicts by hand: `command_buffers.cpp`, `xboxkrnl_io.cpp`, `app/CMakeLists.txt`); the base's changed docs copied whole (none had been edited here) |

Later base ports: `python tools/ult_port_sync.py --range 67a15767..<base commit>` (docs/building.md, section 7).
