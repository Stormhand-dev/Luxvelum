## What's new in v1.2.1

- **Swaying grass under Wine and Proton.** On Linux and the Steam Deck the grass stayed still: the shader compiler
  that comes with Wine writes the grass shader's numbers in a form it cannot read back, so the wind was never added.
  Luxvelum now writes those numbers as plain decimals and tries again, and the grass sways as it does on Windows.
  Nothing changes on Windows.

Tested by a player under Wine or Proton on 2026-12-03.
