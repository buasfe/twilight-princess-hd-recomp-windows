# Changelog

## v1.0.0

Compared with `v0.1.0-windows-setup.1`.

### Before you update
- **Normal in-game saves (the Quest Log) carry over**, as do settings and controls.
- **Save states from earlier versions and test builds do not load.** A save state (F1, Saves) only works in the exact version
  that made it. Load it in the old version and save in the game before you update.

### Saves and stability
- A crash or a killed process while saving no longer empties the Quest Log. The five previous versions of a save are kept in
  `save/backups/user`.
- Closing the window or pressing Alt+F4 during a game asks first. The settings menu has a Quit button.
- Save states load reliably after a restart of the same version.
- The game survives a lost display surface, and says why when it has to stop.
- Setup updates an earlier version in place or from its old folder, after copying its saves and settings.

### Frame rate
- No more slow motion at 120 fps after a while in some areas. Late pictures are left out instead of slowing the game down.
- Lantern light on Link, particles, the Twilight's black squares, weather, clouds and lens flare move in every picture at 60 fps and above.
- The white flash on the buttons at the top right is gone.

### Picture and wide screens
- Shots land on the crosshair, and the crosshair keeps its shape on wide screens.
- Menus, maps, HUD and button glow are laid out for 16:10, 21:9 and 32:9.
- Aspect ratio, bloom, HUD, fog and sharpness settings are kept. The sharpness setting now works.

### Controllers
- HUD buttons, items, counts and labels stand where the button is on an Xbox or PlayStation controller and follow your
  bindings. The Nintendo arrangement stays available in F1.
- New button artwork, drawn for this project at the screen's resolution.
- Large white button letters no longer appear in place of items and rupees.
- A 15% stick dead zone by default. Bindings already saved are kept.

### Support
- The Language / About tab in F1 has a Support Development button that opens the maintainer's Ko-fi page. Support is optional
  and unlocks nothing. The project stays free.

### Known issues
- Some distant scenery, such as the fences in Ordon Village, looks soft even at 2x resolution.
- With the lantern lit at 60 fps and above, grass beside a running Link brightens in small steps.
- The green spiral under dialogue lies half over the black bar in cutscenes, as in the original layout.
- The amiibo label in the quest log's details may stand away from the screen's edge on wide screens.
- Water, cloth, ropes, chains and shadows were not checked for smoothness at 120 fps.
