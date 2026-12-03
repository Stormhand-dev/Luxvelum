## What's new in v1.2.0

- **God rays leave your character alone.** Shafts no longer seem to stream out of your character or the tip of a
  staff when you walk or turn the camera with the sun behind you. Luxvelum now has the game draw your character after
  the rest of the world and takes the light for the shafts just before it, so the trees and sky behind you are really
  there instead of being guessed. It costs about 0.16 ms of GPU time per frame.
- **Stronger god rays.** `GodRays` now goes up to 8 (it stopped at 4), and the shipped settings use 4.84.
- **Your character no longer shows up in the water.** With the camera low behind your character on a shore, the
  reflection could pick up your staff or body and mirror it on the lake beside you.
- **Swaying grass.** The game's grass now moves in a light wind, ported from WarcraftXL's grass wind module, and leans
  away from your character as you walk through it (`GrassWind`, `GrassWindStrength`, `GrassParting`). The game builds
  its grass shaders once per start, so switching it takes a restart.
- **Warmer sun highlight on water.** The sun's highlight on the water takes the sun's own colour, fades into the fog
  toward the horizon and can be widened sideways with `WaterGlintWidth` (shipped at 4.15). The moon's highlight is
  softer (`WaterMoonGlint=1.5`).
- **Darker Nights 2.0 recognised.** Luxvelum picked the fog data meant for clients without Project Reforged's Darker
  Nights after its rework, so night fog matched the wrong light. The fog data was rebuilt from the new tables and is
  chosen correctly again.
- **More zones tuned.** Darkshore, Un'Goro Crater, Deathknell, Tirisfal Glades and Ashenvale received their own sun and
  moon halo or fog density values in `Data\Luxvelum\zones.ini`.
- **New shipped look.** The shipped settings grade colours at full strength (`ColorGrading=1`) and use
  `ClassicExposure=1`.
- **Debug view for god rays.** `DebugView=5` shows what the god rays treat as your character, as the sky and as
  occluders.

Tested in game on the owner's client (RTX 4060 behind DXVK, 2560x1080, MSAA 4x, Project Reforged patches).
