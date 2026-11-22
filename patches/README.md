# Changes to code taken from other projects

`sdk/` and `tools/` are sa2-nx's at commit `baf523b8e93a1b02d8b73d13aebf86780f8cc0c6`, copied as they are, with
one change:

| File | Change | Why |
|---|---|---|
| `sdk/include/rex/platform/fpscr.h` | The x64 `FPSCRPlatform::setcsr` ORs `ExceptionMask` into every value it writes | Table-Tennis-Rockstar-PC makes the same correction (its `project/sdk-overrides/rex/platform/fpscr.h`): every x64 floating-point exception stays masked. The ARM (Switch) code is not changed |

To take a newer sa2-nx: copy its `sdk/` and `tools/` over these, then make the change above again.
