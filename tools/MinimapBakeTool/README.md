# MinimapBakeTool

Runtime minimap rendering must stay cheap: it loads a pre-baked map image and draws
dynamic icons on top. This tool owns the offline/editor-side bake pipeline.

## Output contract

For each map, write:

```text
assets/Maps/<MapName>/minimap/minimap_baked.png
assets/Maps/<MapName>/minimap/extended_map.png
assets/Maps/<MapName>/minimap/minimap_meta.json
```

`minimap_meta.json`:

```json
{
  "mapName": "HomeTown",
  "bakeMirrorXApplied": true,
  "worldMinX": -300.0,
  "worldMaxX": 300.0,
  "worldMinZ": -300.0,
  "worldMaxZ": 300.0,
  "textureWidth": 1024,
  "textureHeight": 1024
}
```

## Bake phases

1. Load `map.json` and resolve terrain bounds.
2. Load terrain base color/colormap into the output canvas.
3. Load terrain splat data and layer textures when present.
4. Load decal instances with position, size, rotation, texture, alpha, and layer/order.
5. Composite decals into the canvas with alpha blending so roads, dirt, grass patches,
   and stone paths become part of `minimap_baked.png`.
6. Create `extended_map.png` once when it does not exist; users can edit it later
   without the bake pipeline overwriting it.
7. Later: bake static objects as simple silhouettes/footprints.

## Runtime rule

Do not render decals as runtime minimap points. Runtime only draws dynamic icons:
player, party, NPC, monster, quest marker, portal, and remote player.
