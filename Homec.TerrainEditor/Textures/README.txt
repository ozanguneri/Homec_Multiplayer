Drop your terrain textures here (.png / .jpg / .jpeg / .bmp / .tga / .tif).

How it works
------------
1. Place texture files in this folder.
2. In the editor, open the "Terrain Texture" group on the right panel.
3. Click "Refresh" to rescan this folder.
4. Pick a file from the dropdown.
5. When you "Export Map Folder", the chosen texture file is copied next to
   map.json and referenced as the terrain diffuse ("terrain.texture" key).

If no texture is selected, the editor falls back to the procedural height-band
colormap.png (water -> sand -> grass -> rock -> snow).

Tips
----
- Tile-able / seamless textures look best.
- 1024 or 2048 px square textures work well for large maps.
- Textures placed here are NOT modified; the editor only copies the chosen one
  on export.
