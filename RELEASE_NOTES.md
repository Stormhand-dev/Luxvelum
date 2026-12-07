## What's new in v1.4.1

- **Grass wind works under Proton and Wine again.** Luxvelum now writes the grass sway straight into the bytecode of
  the client's grass shader. It no longer passes the shader through a disassembler, whose Wine build gave back text
  that could not be read again, so on some Proton and Wine setups the grass never moved.
- **Project Reforged's tall grass sways.** Its blades are curved models cut from a texture atlas, so the old rule,
  which took the wind from where a vertex sits in the texture, left most of them still while only the small blades
  moved. The wind now follows each vertex's height in its own blade: the base stays rooted and the upper part sways.
  This also stops Blizzard's own grass from moving at its base. On graphics drivers without vertex textures
  (AMD's native Direct3D 9 drivers), the grass keeps the previous wind.

Tested in game by the owner on 2026-12-07 (Windows, DXVK).
