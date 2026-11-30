## What's new in v1.1.1

- **Brazier smoke no longer turns pink.** Smoke over braziers that carry their own light, such as the Project
  Reforged braziers in Stormwind, flickered between pink and grey with `TransparentFog=1`. A see-through model no
  longer takes the glow of its own light as its fog, so the smoke stays grey. Banners and glass near other lamps keep
  the lamps' light.
- **More zones tuned.** Stormwind City joins the zones with their own sun and moon halo, and Tirisfal Glades and
  Loch Modan were retuned; 43 zones now ship in `Data\Luxvelum\zones.ini`.

Tested in game on the owner's client (RTX 4060, DXVK 3.1.1, Project Reforged patches).
