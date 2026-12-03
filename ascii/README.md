# ASCII drawings

One `.txt` file per drawing. The file name is what you type: `truck.txt` shows with `/art truck`.

- **Built into the plugin**: files in this folder are added automatically at the next build.
- **To try without rebuilding**: put your `.txt` files in `Documents\CMDR\ascii` on your PC, then type `/art reload` in CMDR. A drawing in that folder replaces the built-in one with the same name.
- **Animation**: separate frames with a line containing only `---`. They change every 150 ms.
- **Size**: 70 characters wide at most, and 15 lines tall. `logo.txt` shows on the home screen if it is 7 lines or fewer.
- Save as UTF-8 to keep special characters (█ ═ ║ ░ …).
