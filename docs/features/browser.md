# Browser

A text web browser (`SCR_BROWSER`, `browser_renphone.ino`, `browser_core.h`). Status: `BETA`. The pure logic is tested on a PC; the app has not been compiled for or run on a device yet.

## Using it

1. Open **Browser** from Home. The keyboard opens on the first start.
2. Type a web address (`example.com`, `http://...`) or keywords. Anything that does not look like an address is searched on DuckDuckGo Lite.
3. Tap **Buka**. The page appears as plain text.
4. Drag up and down to scroll.

| Control | Action |
|---|---|
| Address box | Tap to edit the address; the keyboard opens |
| **Buka** | Open what is typed, or reload the current page when not typing |
| `<` | Previous page (history of 8) |
| **Muat** | Reload |
| **Tautan N** | List of the N links found on the page, paged; tap one to open it |
| **Atas** | Back to the top of the page |

Links appear in the text as `[1]`, `[2]`, ... after the link text. Links that cannot be opened (`#...`, `javascript:`, `mailto:`) are not numbered.

## What it can and cannot do

- Needs WiFi. HTTPS is accepted without checking the certificate, like the other network apps.
- Text only: images, CSS, JavaScript, forms and logins do not work. Pages that need JavaScript to show content will look empty.
- ASCII only (the built-in font): curly quotes, dashes and the ellipsis are mapped to `' " - ...`; accented letters and other scripts are dropped.
- Limits: 160 KB of HTML downloaded, 48 KB of text kept, 3000 lines, 30 links per page.
- The text, line index and link list live in PSRAM; the download runs in a task with its stack in PSRAM and refuses to start when internal RAM is too low (same guard as Weather and Earthquakes).

## Files

`firmware/phone/browser_renphone.ino` (screen, touch, download task), `firmware/phone/browser_core.h` (URL handling, HTML to text, line wrapping), `tests/browser/` (`sh tests/browser/run.sh`).

## Web uji on the Luckfox (Accretion v3 only)

The fifth chip, **Web uji**, opens the page that is currently shown in the `webview` program running on the Luckfox (the text browser is drawn by the Luckfox and streamed to the screen over the SPI link, like Doom and Minecraft). With no page loaded it opens a local test page. The ESP32-S3 downloads every page over WiFi (HTTP/HTTPS, up to 700 KB, longer pages are cut) and hands it to the Luckfox; links inside the page are opened the same way.

Needs: *Update Luckfox* done once (installs `webview`), WiFi connected. Back leaves the page like leaving Minecraft. Only addresses made of plain URL characters are accepted. (Marker `WEB_S3_V1`.)
