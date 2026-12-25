# SpotLite

SpotLite is a lightweight launcher for Windows, inspired by macOS Spotlight. Press **AltGr + Space**, type the name of an app, file, or folder, and press **Enter** to open it.

## Download and run

1. [Download SpotLite.exe for Windows x64](https://github.com/maehrfelix/SpotLite/releases/latest/download/SpotLite.exe).
2. Save the file in a permanent folder and double-click it. SpotLite adds a magnifying glass to the notification area.
3. Press **AltGr + Space** (or **Ctrl + Alt + Space**) and try `vsc` for Visual Studio Code or `125*4+32` for a calculation.

To update, right-click the notification area icon, choose **Quit**, replace the executable in the same folder and start it again. Your settings and favorites are stored in your Windows account.

## Using SpotLite

| Action | Shortcut |
| --- | --- |
| Open or close the search panel | AltGr + Space |
| Show recent searches in an empty search box | Up |
| Show the app grid in an empty search box | Right |
| Pin or unpin the selected app | Ctrl + D |
| Edit the selected app's alias | Ctrl + K |
| Search Windows clipboard history | Ctrl + Shift + V |
| Preview an image or the first page of a PDF | Space |
| Reveal a file or folder in Explorer | Ctrl + Enter |
| Move through results | Up / Down |
| Open the selected result | Enter |
| Remove a selected search from history | Delete |
| Dismiss the search panel | Esc |

You can also click a result to launch it. Right-click the notification area icon to open the search, change the language, or quit SpotLite.

SpotLite searches apps listed by Windows, including Microsoft Store apps. It matches full names, partial names, and initials. For example, `vsc` finds Visual Studio Code. The catalog refreshes when you open the panel after the cached list is more than two minutes old.

## Favorites and shortcuts

Press **Right** in an empty search box to open the app grid. Until you pin a favorite, the grid lists installed apps, with frequently launched apps first. Pin an app with **Ctrl + D**. The grid now shows your favorites. To add more, type an app name in the search box and press **Ctrl + D** on the desired result. Navigate with the arrow keys, press **Enter** to launch, **Delete** to unpin, or **Esc** to return to search.

Select an app, press **Ctrl + K**, type an alias such as `mc`, and press **Enter**. Save an empty alias to remove it. App names tolerate a single typo in words of four or more characters, including swapped letters such as `chrmoe`. Launch counts break ties between equally ranked apps. Favorites, aliases and counts are stored locally under `HKCU\Software\SpotLite`.

Right-click the notification area icon and open **Settings** to choose a keyboard shortcut, window width and opacity. Size and opacity apply when the panel next opens.

## Search commands

| Input | Result |
| --- | --- |
| `app: code` | Applications matching Code |
| `pdf: plan` | PDF files with “plan” in the name. Other extensions work too. |
| `folder: school` or `file: notes` | Only folders or files |
| `g electric motors` | Press Enter to send the query to Google in your default browser |
| `clip: notes` | Text matches from Windows clipboard history. Enter copies the selected text. |
| `125*4+32` | 532 |
| `230 V / 47 Ohm` | About 4.89 A |
| `4.7 kΩ to Ω` | 4700 Ω |
| `22 µF to nF` | 22000 nF |
| `1 MHz to kHz` | 1000 kHz |
| `5 V * 20 mA to mW` | 100 mW |
| `2.5 km to m` | 2500 m |

Use **Enter** to copy a calculation result. Decimal commas and points are supported. Unit symbols are case-sensitive. Windows clipboard history must be enabled via **Win + V** for clipboard search. SpotLite reads text entries on demand and keeps them in the current panel's memory.

Press **Space** on a supported image or PDF to preview it, then **Space** or **Esc** to return. Use **Shift + Space** to insert a space when a previewable file is selected.

## Recent searches

Press **Up** in the empty search box to see your ten most recent searches, newest first. Use the arrow keys to select a term and press **Enter** to search again. Press **Enter** a second time to open the selected result. Typing starts a new search.

SpotLite saves a term when you successfully open a result. Repeated terms move to the top. The history is stored locally in the current user's Windows registry under `HKCU\Software\SpotLite\RecentSearches`. Press **Delete** in the history list to remove the selected term.

## Find files and folders

Type all or part of a name, including the extension if you want to narrow the results. Each file and folder shows its parent path. Enter opens a folder in File Explorer or a file with its default Windows app. SpotLite shows up to 48 matching files and folders alongside your apps.

SpotLite indexes names in your user profile's Desktop, Documents, Downloads, Pictures, Music, Movies, Videos and OneDrive folders. It skips hidden and system items, dot-prefixed entries, AppData, node_modules and directory links. Search uses names and paths only. The local index is stored in `%LOCALAPPDATA%\SpotLite\names-v1.bin`.

The first index build runs in the background. Subsequent launches can use the existing index during a refresh. Opening the panel after a monitored name change or after 30 minutes triggers a refresh. New or renamed items may take a little time to appear.

## Pin to the taskbar

1. Keep `SpotLite.exe` in a permanent location and run `SpotLite.exe /install-shortcut` from that folder. This creates a **SpotLite** shortcut in the Start menu and registers its taskbar menu.
2. Find **SpotLite** in Start, right-click it, and choose **Pin to taskbar**. On some Windows versions, the option is under **More**.
3. Drag the magnifying glass to your preferred position among the pinned app icons. Click it to open the search panel.

Windows controls the position of its built-in buttons. SpotLite can be placed at the start of the pinned apps.

## Change the language

SpotLite supports English, German, French, and Spanish. It uses your Windows language when supported and otherwise starts in English.

- In the notification area, right-click the magnifying glass and open **Language**. The menu label follows the current language.
- On the taskbar, right-click the pinned SpotLite icon and select a language from its Windows Jump List.

The selection is saved for your Windows account and applies the next time you open the search panel. App names come from Windows.

## Start with Windows

1. Keep `SpotLite.exe` in a permanent location.
2. Press **Win + R**, enter `shell:startup`, and press **Enter**.
3. Add a shortcut to `SpotLite.exe` in the folder that opens.

Windows will then launch SpotLite when you sign in.

## Performance

SpotLite is written in native C++ using Win32. The background process waits for the shortcut and starts a separate process for the search panel. Closing the panel releases the memory used by that process. The first search may take a moment while SpotLite reads the app list from Windows. Later searches reuse a cached catalog.

The separate index builder and search panel use additional memory while running. Image and PDF previews load on demand.

## Build from source

The x64 build requires Visual Studio or Visual Studio Build Tools with **Desktop development with C++** and a Windows SDK. Open the **x64 Native Tools Command Prompt for Visual Studio** in the repository directory and run:

```bat
rc /nologo SpotLite.rc
cl /nologo /utf-8 /std:c++17 /O1 /MD /EHsc /DUNICODE /D_UNICODE /Fe:SpotLite.exe AppSuche.cpp Media.cpp SpotLite.res /link /SUBSYSTEM:WINDOWS /DELAYLOAD:d3d11.dll
```

Run the resulting `SpotLite.exe`. The build has been tested on Windows 11 x64.
