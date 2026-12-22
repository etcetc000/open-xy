# SDK library

Internal shared objects maintained by the SDK maintainers. Keep each independently
selectable table or function family in one translation unit. Register its exports
in tooling/runtime.py. The device and browser select members by reference. The
host tests and previews use the same sources.
