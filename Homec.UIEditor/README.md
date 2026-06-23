# Homec UI Layout Editor

Homec UI Layout Editor is a small Windows Forms tool for editing MMO UI layout JSON files without starting the full game client.

## Default Output

The editor saves to:

```text
Homec.Renderer/assets/UI/game_ui_layout.json
```

That file is meant to be loaded by `Homec.UI` through `GameUILayoutLoader`.

## Current Features

- White 1920x1080 canvas.
- Add HP bar, mana bar, skill bar, skill button, options panel, button, label, panel, nameplate and minimap components.
- Manage separate UI screens such as `hud`, `options`, `skills` and `inventory`.
- Configure hotkeys such as `Escape -> ToggleScreen options`, `K -> ToggleScreen skills`, `I -> ToggleScreen inventory`.
- Configure element click actions with `onClickAction` and `targetScreen`, for example a Close button can run `HideScreen options`.
- Drag components to reposition them.
- Drag the lower-right handle to resize them.
- Edit selected component properties with the property grid.
- Save and load JSON layout files.

## JSON Shape

```json
{
  "version": 1,
  "defaultScreen": "hud",
  "canvas": {
    "width": 1920,
    "height": 1080,
    "backgroundColor": "#FFFFFFFF"
  },
  "hotkeys": [
    { "key": "Escape", "action": "ToggleScreen", "targetScreen": "options" },
    { "key": "K", "action": "ToggleScreen", "targetScreen": "skills" },
    { "key": "I", "action": "ToggleScreen", "targetScreen": "inventory" }
  ],
  "screens": [
    {
      "id": "hud",
      "name": "Default HUD",
      "startsVisible": true,
      "modal": false,
      "pausesGameInput": false,
      "elements": [
        {
          "id": "health_bar_1",
          "type": "HealthBar",
          "name": "HealthBar",
          "x": 40,
          "y": 32,
          "width": 320,
          "height": 28,
          "anchor": "TopLeft",
          "text": "HP",
          "onClickAction": "None",
          "targetScreen": "",
          "backgroundColor": "#DD1F2937",
          "foregroundColor": "#FFE11D48"
        }
      ]
    }
  ]
}
```

Colors use `#AARRGGBB`.
