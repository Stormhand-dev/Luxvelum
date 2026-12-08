## What's new in v1.4.2

- **No more freeze after loading screens.** v1.4.1 froze the client for up to about ten seconds each time a loading
  screen ended, after logging in, teleporting or taking a portal. While it learned the shape of the grass around you,
  Luxvelum read the grass from the graphics card in a way that made it wait for the card to finish its work, dozens
  of times in a row. It now reads only what it needs without that wait, a few milliseconds at most and never more
  than once per frame. The grass sways as in v1.4.1.

Tested in game by the owner on 2026-12-08 (Windows, DXVK).
