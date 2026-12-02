# zeroterm

A tiny terminal for the **M5Stack CardputerZero** (320×170 screen, 46-key keyboard).

- Written in C and draws straight to the framebuffer `/dev/fb0`. No X/Wayland, LVGL or SDL.
- About **265 KB** binary, about **2 MB** RAM while running, near 0% CPU when idle.
- 7 font sizes, switchable with a hotkey. Renders Vietnamese and Chinese, Japanese and Korean text.
- Select, copy and paste right in the terminal, with clipboard history.
- One hotkey starts a small web server and shows a **QR code**. Scan it with your phone to open a clipboard manager: send text from the phone to the device, copy from the device to the phone, or type straight into the terminal.
- UI in 5 languages: English, Tiếng Việt, 中文, 日本語, 한국어.

> Tiếng Việt: [README.vi.md](README.vi.md)

---

## Contents

1. [Installation](#installation)
2. [Launching](#launching)
3. [CardputerZero keyboard and modifiers](#cardputerzero-keyboard-and-modifiers)
4. [Shortcuts](#shortcuts)
5. [Font size](#font-size)
6. [Scrollback](#scrollback)
7. [Select and copy](#select-and-copy)
8. [Paste](#paste)
9. [Links](#links)
10. [Web clipboard via QR code](#web-clipboard-via-qr-code)
11. [Command-line clipboard: ztcopy and ztpaste](#command-line-clipboard-ztcopy-and-ztpaste)
12. [Language](#language)
13. [Vietnamese input (Telex / VNI)](#vietnamese-input-telex--vni)
14. [Configuration](#configuration)
15. [Building from source](#building-from-source)
16. [Source layout](#source-layout)
17. [Troubleshooting](#troubleshooting)
18. [Security](#security)
19. [References](#references)

---

## Installation

### From the .deb

Download `zeroterm_<version>_arm64.deb` from [Releases](https://github.com/xnohat/zeroterm/releases) (or build it yourself, see below), copy it to the device and run:

```bash
sudo apt install ./zeroterm_0.1.0_arm64.deb
systemctl --user restart APPLaunch     # makes the ZeroTerm icon appear in the launcher
```

The M5 launcher only reads its app list at startup, so restart `APPLaunch` after installing or updating.

Installed files:

| Path | Contents |
|---|---|
| `/usr/share/APPLaunch/bin/zeroterm` | the binary |
| `/usr/share/APPLaunch/applications/zeroterm.desktop` | launcher entry |
| `/usr/share/APPLaunch/share/images/zeroterm.png` | icon |
| `/usr/share/zeroterm/wide-*.bin` | Chinese/Japanese/Korean fonts (loaded only when needed) |
| `/usr/bin/zeroterm`, `/usr/bin/ztcopy`, `/usr/bin/ztpaste`, `/usr/bin/ztopen` | shell commands |

Depends on `libc6` and `libqrencode4` (both present on the CardputerZero image).

### Uninstall

```bash
sudo apt remove zeroterm
systemctl --user restart APPLaunch
```

Clipboard history and settings live in your home directory and are kept (see [Configuration](#configuration)).

---

## Launching

- **From the launcher:** scroll the carousel to **ZeroTerm** and press Enter.
- **Exit:** type `exit` (or Ctrl+D) in the shell. You can also **hold Esc for 3 seconds** to return to the home screen like any other app, or press Fn+H then X.
- **Run a specific command instead of a shell:**
  ```bash
  zeroterm -e htop
  ```

zeroterm starts the user's login shell (usually `bash`) in the home directory, sets `TERM=xterm-256color` and `ZEROTERM=<version>` so scripts can detect it.

---

## CardputerZero keyboard and modifiers

The keyboard has no dedicated arrow keys. Navigation lives on the **Fn** layer:

| Keys | Action |
|---|---|
| Fn + F / X / Z / C | Up / Down / Left / Right |
| Fn + K / N | Home / End |
| Fn + L / M | Page Up / Page Down |
| Fn + Backspace | Delete |
| Fn + 1 … 0, Fn + O / P | F1 … F10, F11 / F12 |
| Fn + H | zeroterm help menu |
| Fn + U / I | Brightness down / up |
| Fn + A / S / D | Mute / volume down / volume up |
| Sym + key | The symbol printed in blue on the key (`! @ # / ? { }` …) |

**Sticky Ctrl, Alt, Shift:** besides holding them as usual, you can:

- **Tap once** (without another key): the modifier applies to the **next key**. E.g. tap Ctrl, then press C to send Ctrl+C.
- **Tap twice:** **lock** the modifier until you tap it again.
- The top-right corner shows **SHIFT / CTRL / ALT** labels: yellow means "next key only", orange with **LOCK** means locked (tap that key again to release). A green **WEB** label means the web clipboard is running.

---

## Shortcuts

All zeroterm shortcuts use **Alt**, so Ctrl+C, Ctrl+V, etc. still go to the program running in the terminal.

| Shortcut | Action |
|---|---|
| **Alt+Q** | Start the web clipboard and show the QR code |
| **Alt+S** | Enter select & copy mode |
| **Alt+V** | Paste the current clipboard |
| **Alt+1** (or Alt+-) | Smaller font |
| **Alt+2** (or Alt+=) | Bigger font |
| Ctrl+Shift+C / Ctrl+Shift+V | Same as Alt+S / Alt+V (desktop habit) |
| **Fn+H** | Help menu |
| **Alt+U** | Scroll mode (single keys, see [Scrollback](#scrollback)) |
| **Alt+F** | Search the scrollback (keyword or regex) |
| **Alt+O** | Pick a link on screen and open it in ZeroBrowser (see [Links](#links)) |
| **Alt+T** | New tab: another shell, started in the current directory (up to 8) |
| **Alt+N** / **Alt+P** | Next / previous tab (the top-right pill shows `2/3`; `exit` closes a tab). Each tab keeps its own text size |
| **Alt+Z** | Vietnamese input on / off (the top-right pill shows `VN` or `VNI`) |
| **Alt+K** | Switch Telex ↔ VNI (turns Vietnamese input on) |
| Fn+L / Fn+M | Scroll back / forward a page (outside vim, htop…) |
| Shift + Fn+L / Fn+M | Scroll a page even inside vim, less… |
| Alt or Shift + Fn+F / Fn+X | Scroll one line |

**In the help menu (Fn+H):**

| Key | Action |
|---|---|
| Q / S / U / F / O / V / T / 1 / 2 | Same as the Alt shortcuts above |
| L | Change UI language |
| Arrows / Tab | Pick a tab in the tab list (bottom of the menu: number, running program, `*` = current) |
| Enter | Go to the picked tab |
| W | Close the picked tab |
| X | Quit zeroterm |
| Esc or any other key | Close the menu |

### Alt shortcuts taken from bash

zeroterm keeps Alt+Q, S, U, F, O, V, T, N, P, Z, K, 1, 2 for itself, so bash (readline) never sees them. Two of them are useful in bash:

- **Alt+F** (`forward-word`) moves the cursor to the end of the next word of the command you are typing. With the cursor at the start of `git commit -m "fix scroll"`, each press goes `git|` → `git commit|` → `git commit -m|` → `"fix|` …. Letters and digits form a word; spaces, `-`, `"`, `/` and `.` break it.
- **Alt+U** (`upcase-word`) turns the rest of the current word upper-case (`hello` → `HELLO`).

Related readline keys that still go to bash: **Alt+B** back a word, **Alt+D** delete the next word, **Alt+Backspace** delete the previous word, **Ctrl+A / Ctrl+E** start / end of the line.

To still use the taken ones:

1. **Tap Esc, then the letter.** Readline treats Esc followed by a key exactly like Alt + that key, so Esc F = forward-word and Esc U = upcase-word.
2. **Ctrl + Fn+C / Ctrl + Fn+Z** (Ctrl+→ / Ctrl+←) jump a word forward / back; Debian's `/etc/inputrc` binds them by default.

---

## Font size

Press **Alt+1** / **Alt+2** to cycle through 7 sizes. The bottom of the screen shows the font name and columns × rows. The size is saved for next time.

| Size | Columns × rows | Notes |
|---|---|---|
| 5x9 | 64 × 18 | tiny, fits the most text |
| 6x12 | 53 × 14 | **default**, a good balance of legibility and space |
| 8x14 | 40 × 12 | |
| 8x16 | 40 × 10 | |
| 10x20 | 32 × 8 | |
| 12x24 | 26 × 7 | |
| 16x32 | 20 × 5 | very large |

Latin text uses Terminus. Vietnamese accented letters and the 5x9 size come from DejaVu Sans Mono. Chinese, Japanese and Korean come from Noto Sans CJK and take 2 cells; that font is only mmapped when CJK characters appear on screen, so it costs no RAM otherwise.

When the size changes, zeroterm notifies the running program (SIGWINCH), so vim, htop and tmux redraw to fit.

---

## Scrollback

zeroterm keeps **600 lines** that scrolled off the screen.

- **Alt+U**: scroll mode. Goes back one page and then takes single keys, no Fn needed:

  | Key | Action |
  |---|---|
  | F / K / ↑ | One line up |
  | X / J / ↓ | One line down |
  | Z / B / U / PgUp | One page up |
  | C / Space / D / PgDn | One page down |
  | G / Shift+G | Oldest line / back to the bottom |
  | / or ? | Search older / newer lines |
  | N / Shift+N | Next match / previous match |
  | < / > | Match above (older) / below (newer) |
  | Q / Esc / Enter | Leave scroll mode |
  | any other key | Leave scroll mode and type that key |

- **Fn+L** (Page Up) / **Fn+M** (Page Down): scroll a page. Inside full-screen programs such as vim, less or htop, Page Up/Down go to the program; hold **Shift** as well to scroll instead.
- **Alt** or **Shift + Fn+F / Fn+X**: scroll one line.
- While scrolled back, a purple **SCROLL n/total** label shows top-left and a scrollbar on the right edge. New output no longer pulls you down, so you can read while a program keeps printing. Typing a key goes back to the bottom.
- **Search:** press **/** in scroll mode, or **Alt+F** from anywhere. Type a keyword or an extended regex (POSIX ERE plus `\w \s \b \< \> \d`); results update as you type. Every match on screen is highlighted yellow, the current one orange, and the label shows `[3/17]`. **<** jumps to the match above (older), **>** to the match below (newer), both while typing and after Enter; to search for a literal `<` or `>` write `[<]` or `[>]`. **Enter** keeps the search (then **n / N** or **< / >** jump between matches), **Esc** cancels, **Backspace** on an empty line cancels, **Ctrl+U** clears. Lower-case text matches any case; an upper-case letter makes it case-sensitive. Text typed without accents also matches accented letters, so `tieng viet` finds "tiếng việt" (`d` finds "đ"); type the accents to match them exactly. The search wraps around at the end. The prompt turns red while the regex is invalid. Examples: `error`, `warn|fail`, `^\$ `, `[0-9]+ files`, `\bfoo\w*`.
- Full-screen programs (less, man, vim, htop…) have no scrollback of their own here; inside them the scroll keys send mouse-wheel events if the program uses the mouse, otherwise ↑/↓ arrows.

---

## Select and copy

1. Press **Alt+S**. A yellow selection cursor appears at the terminal cursor (or on the visible line if you have scrolled back).
2. Move it to the start of the text you want.
3. Press **v** (or Space) to start a character selection, or **V** (Shift+V) for a line selection.
4. Move to the end. The selection is highlighted in blue.
5. Press **Enter** (or **y**) to copy. The bottom of the screen shows how many characters were copied.

Keys in select mode:

| Key | Action |
|---|---|
| Fn+F/X/Z/C, or f/x/z/c, or k/j/h/l | Up / down / left / right |
| w / b | Next word / previous word |
| 0 / $ (or Fn+K / Fn+N) | Start / end of line |
| Fn+L / Fn+M | Page up / down (scrolls into history) |
| g / G | Oldest line in history / last line |
| v or Space | Toggle character selection |
| V | Toggle line selection |
| Enter or y | Copy and leave select mode |
| Esc or q | Leave without copying |

Trailing spaces on each line are trimmed. Each copy creates a new clipboard history entry; if the text matches an older entry, that entry moves to the top instead of being duplicated.

**Copy from programs (OSC 52):** vim, neovim, tmux and other programs that support OSC 52 copy directly into the zeroterm clipboard. For tmux:

```
set -g set-clipboard on
```

---

## Paste

- **Alt+V** pastes the current (newest) clipboard entry into the terminal.
- Pasting uses *bracketed paste* when the program supports it (bash, zsh, vim…), so multi-line pastes **don't run** line by line. Esc characters in pasted text are stripped so pasted content can't inject control sequences.
- To paste an older entry: open the web clipboard and press **Type into terminal** on it, or **Make current** and then Alt+V.

---

## Links

**Alt+O** (or **O** in scroll mode) finds the `http://` and `https://` links on screen. The chosen one is green, the others blue, and the bottom bar shows the full address. A link that fills a row up to the right edge carries on into the next row, so long links (like the Claude Code login link) are picked up whole.

| Key | Action |
|---|---|
| Tab, Fn+X / Fn+F, n / N, > / < | Next / previous link |
| **Enter** (or O) | Open in [ZeroBrowser](https://github.com/xnohat/zerobrowser) |
| Y | Copy the link |
| Esc / Q | Back to the terminal |

ZeroBrowser takes over the screen and keyboard; quit it (Q) to come back. The program in the terminal keeps running meanwhile, and the clipboard is shared, so a code copied in the browser can be pasted with Alt+V.

Programs can open links too: zeroterm sets `BROWSER=ztopen`, so `xdg-open URL` (and tools that follow `$BROWSER`, such as `claude /login`) ask zeroterm to open it. You get the same link bar first and press Enter to open, Esc to refuse. `ztopen URL` does it by hand.

`ztopen` also takes a local file, e.g. `ztopen photo.png` or `ztopen report.pdf`: it is opened as `file://` in zerobrowser (after the same confirmation). Use it to look at images, since a text terminal cannot draw them (Claude Code only shows `[Image #1]` in any terminal).

---

## Web clipboard via QR code

Move text between your phone and the CardputerZero, e.g. a Wi-Fi password, a link or a long command, without typing it on the small keyboard.

### How to use

1. The device and the phone must be on the **same Wi-Fi network**.
2. Press **Alt+Q**. The screen shows a QR code and a link like `http://192.168.1.93:8080/?t=abcd2345`.
3. Scan the QR code with the phone camera and open the link.
4. Press **Esc** to return to the terminal. The web server **keeps running**; the green **WEB** label in the top-right corner shows it's on.
5. Press Alt+Q then **X** to stop the server. It also **stops by itself after 10 minutes** without page activity.

### On the web page

- **Text box + "Send to clipboard":** type or paste text on the phone and send it to the device clipboard. Then press Alt+V on the device to paste.
- **"Type into terminal":** sends the text straight into the terminal, as a paste (also bracketed).
- **Clipboard list:** up to 30 entries, newest first (blue border = current entry). Each entry has buttons:
  - **Copy to this phone:** copies the entry to the phone clipboard.
  - **Type into terminal:** pastes that entry into the terminal.
  - **Make current:** moves an older entry to the top so Alt+V pastes it.
  - **Delete.**
- The page refreshes every 3 seconds, so text you copy on the device shows up on the phone right away.
- The page language defaults to zeroterm's language; change it in the top-right corner (the browser remembers it).
- Entries longer than 32 KB show only a preview, but the copy button still copies the full text. Each entry is limited to 256 KB.

> **About the copy button:** the page is served over `http://`, so some browsers restrict clipboard writes. zeroterm uses a fallback that works on most phones; if it's still blocked, the page tells you and you can select the text manually.

### Port

The default port is **8080**. If it's taken, zeroterm tries 8081 … 8089. To change it, set `port=` in the [config file](#configuration).

---

## Command-line clipboard: ztcopy and ztpaste

These share the clipboard with zeroterm and the web page, and work over SSH too:

```bash
cat ~/.ssh/id_ed25519.pub | ztcopy       # copy command output to the clipboard
ztpaste > note.txt                        # write the clipboard to a file
ztpaste | sh                              # run a command sent from the phone (careful!)
git log -1 --format=%H | ztcopy
```

Equivalent forms: `zeroterm --copy` and `zeroterm --paste`.

---

## Language

Press **Fn+H** then **L** to cycle **English → Tiếng Việt → 中文 → 日本語 → 한국어**. The choice is saved and is also the default language of the web clipboard page. The initial language is English.

---

## Vietnamese input (Telex / VNI)

zeroterm has a built-in Vietnamese input method, so everything running in the terminal (bash, nano, vim, Claude Code…) gets Vietnamese without any setup. There is no X11/Wayland on the CardputerZero, so ibus/fcitx cannot be used.

- **Alt+Z** turns it on / off, **Alt+K** switches between Telex and VNI. The choice is saved.
- **Telex:** `aa` â, `aw` ă, `ee` ê, `oo` ô, `ow` ơ, `uw` / `w` ư, `uow` ươ, `dd` đ; tones `s` sắc, `f` huyền, `r` hỏi, `x` ngã, `j` nặng, `z` removes the tone. Example: `Vieejt Nam`, `dduowcj`, `nguwowif`.
- **VNI:** `6` circumflex (â ê ô), `7` horn (ơ ư, `uo7` ươ), `8` breve (ă), `9` đ; tones `1` sắc, `2` huyền, `3` hỏi, `4` ngã, `5` nặng, `0` removes the tone. Example: `Vie65t Nam`, `d9u7o7c5`.
- Marks may be typed at the end of the word (`tieengs`, `hoaf` → hòa, then `n` → hoàn: the tone moves by itself). Tones go on the old-style position (hòa, khỏe, thủy).
- Pressing a mark twice types the key itself: `ass` → as, `aaa` → aa, `a11` → a1.
- Only words that can be Vietnamese syllables are changed, so most commands (`ls`, `git`, `make`, `cd ~/src`) pass untouched. Words like `test` still turn into `tét`: switch off with Alt+Z while typing commands or code, or in vim normal mode.
- The engine edits what you typed by sending Backspace (DEL) and the new letters, like Unikey's backspace mode. It works in any program that treats DEL as "delete one character".

The engine (`src/vnime.c`) is a standalone file with no dependencies; other apps can reuse it.

---

## Configuration

| File | Contents |
|---|---|
| `~/.config/zeroterm/config` | settings (created when you change font size or language) |
| `~/.local/share/zeroterm/clip/` | clipboard history, one file per entry, up to 30 entries |

Example `~/.config/zeroterm/config`:

```ini
font=6x12      # 5x9, 6x12, 8x14, 8x16, 10x20, 12x24, 16x32
lang=en        # en, vi, zh, ja, ko
port=8080      # web clipboard port (1024-65535)
ime=telex      # telex or vni
vn=1           # Vietnamese input on (1) / off (0)
```

Clear all clipboard history: `rm -rf ~/.local/share/zeroterm/clip`.

Environment variables (mainly for development/testing):

| Variable | Meaning |
|---|---|
| `ZEROTERM_FB` | framebuffer path (default: `APPLAUNCH_LINUX_FBDEV_DEVICE`, else `/dev/fb0`). Can be a regular file to run off-screen. |
| `ZEROTERM_INPUT` | read keys from a file or FIFO of `struct input_event` instead of `/dev/input/event*` |
| `ZEROTERM_DATA` | directory containing `wide-*.bin` (CJK fonts) |

---

## Building from source

Build directly on the CardputerZero (Debian 13 arm64):

```bash
git clone https://github.com/xnohat/zeroterm
cd zeroterm
make                 # builds ./zeroterm
make deb             # builds zeroterm_0.1.0_arm64.deb
sudo make install    # or install directly without a .deb
```

Only `gcc`, `make` and `python3` (to embed the web page in the binary) are needed. No `-dev` packages: `libqrencode` is loaded with `dlopen` when drawing a QR code.

Fonts are pre-generated and committed (`src/fonts.c`, `data/wide-*.bin`). Regenerate them only to change fonts or sizes:

```bash
python3 tools/mkfont.py src/fonts.c   # needs python3-pil and console-setup fonts
python3 tools/mkwide.py data          # needs fonts-noto-cjk, takes a few minutes on the CM0
python3 tools/mkemoji.py NotoEmoji.ttf data   # then merge monochrome emoji (Noto Emoji, OFL)
```

### Headless testing

`tools/zt-test.py` runs zeroterm with a fake framebuffer (a file) and a fake keyboard (a FIFO), sends keys and saves screenshots as PNG without touching the real screen:

```python
import importlib.util
spec = importlib.util.spec_from_file_location("zt", "tools/zt-test.py")
zt = importlib.util.module_from_spec(spec); spec.loader.exec_module(zt)
t = zt.ZT()
t.type("ls -la\n")
t.key(zt.CODE['s'], ("ALT",))   # Alt+S
t.shot("/tmp/screen.png")
t.close()
```

---

## Source layout

| File | Contents |
|---|---|
| `src/main.c` | `poll()` loop, rendering, shortcuts, select mode, menu, QR screen, pty |
| `src/term.c` | VT100/xterm emulator: 256/truecolor, scroll regions, alternate screen, bracketed paste, OSC 52, wide characters |
| `src/fb.c` | RGB565 framebuffer drawing, glyph lookup, mmapped CJK fonts |
| `src/input.c` | evdev input, tca8418 Sym map, sticky Ctrl/Alt/Shift, auto-repeat |
| `src/vnime.c` | Vietnamese input engine (Telex / VNI), standalone |
| `src/clip.c` | file-based clipboard shared by the terminal, web page and `ztcopy`/`ztpaste` |
| `src/http.c` | single-threaded non-blocking HTTP server inside the main loop |
| `src/qr.c` | QR code generation via `libqrencode` (dlopen) |
| `src/page.html` | web clipboard page, embedded into the binary at build time |
| `src/fonts.c` | bitmap fonts (generated by `tools/mkfont.py`) |
| `data/wide-*.bin` | CJK fonts (generated by `tools/mkwide.py`) plus monochrome emoji (`tools/mkemoji.py`, from Noto Emoji) |
| `assets/` | launcher icon and `.desktop` file |

Designed for a weak machine:

- One process, one thread, sleeping in `poll()`; it only wakes for output, keypresses or web requests.
- Only changed cells are redrawn (per-cell cache), at most about 60 frames per second.
- No UI toolkit; bitmap fonts are compiled into the binary.
- The web server and QR library are only active when you turn them on.

---

## Troubleshooting

| Symptom | Fix |
|---|---|
| No ZeroTerm icon in the launcher | `systemctl --user restart APPLaunch` after installing |
| QR screen says "No network" | the device has no IP; check Wi-Fi (`nmcli dev status`) |
| Phone can't open the page | both must be on the same network; some public/guest networks block devices from seeing each other |
| Page says "Link expired" | the server stopped (10-minute idle timeout or zeroterm exited) and the next start uses a new token; press Alt+Q and scan again |
| Chinese/Japanese/Korean show as boxes | `/usr/share/zeroterm/wide-*.bin` missing; reinstall the package |
| Emoji show as boxes | emoji (non-BMP characters) are not supported yet |
| Sym keys produce wrong characters | zeroterm reads `/usr/share/keymaps/tca8418_keypad_m5stack_keymap.map`; check the file is intact |
| Screen frozen after zeroterm crashed | the launcher redraws when it regains focus; otherwise `systemctl --user restart APPLaunch` |

---

## Security

- The web server **only runs after you press Alt+Q** and stops after 10 idle minutes.
- Each zeroterm start generates a **random 8-character access token**. Requests without it are rejected (403).
- The connection is **unencrypted HTTP**. Fine on a trusted Wi-Fi (home, office); **don't** enable the web clipboard on public Wi-Fi or while the clipboard holds important passwords.
- The page can **type into the terminal**: anyone with the link can run commands as your user. Don't share the link or QR code, and stop the server (Alt+Q then X) when done.
- Clipboard history is stored as plain text in `~/.local/share/zeroterm/clip` (mode `0700`).
- Programs in the terminal **cannot read** the clipboard via OSC 52 (write only), to avoid leaking data.

---

## References

- [CardputerZero documentation (cardputer.cc)](https://cardputer.cc/#/documents)
- [M5Stack CardputerZero docs](https://docs.m5stack.com/en/CardputerZero)
- [CardputerZero/Template](https://github.com/CardputerZero/Template): official app template
- [m5stack-cardputer-zero-app-guide](https://github.com/Prophet60191/m5stack-cardputer-zero-app-guide): app development guide
- [m5stack-cardputer-zero-app-shell](https://github.com/Prophet60191/m5stack-cardputer-zero-app-shell): app shell example
