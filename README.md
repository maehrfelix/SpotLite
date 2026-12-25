# SpotLite

SpotLite is a lightweight app launcher for Windows, inspired by macOS Spotlight. Press **AltGr + Space**, type an app name, and hit **Enter** to launch it.

## Using SpotLite

Start `SpotLite.exe` once. It adds a magnifying glass icon to the Windows notification area and waits for the keyboard shortcut in the background.

| Action | Shortcut |
| --- | --- |
| Open or close the search panel | AltGr + Space |
| Move through results | Up / Down |
| Launch the selected app | Enter |
| Dismiss the search panel | Esc |

You can also click a result to launch it. Right-click the notification area icon to open the search, change the language, or quit SpotLite.

SpotLite searches apps listed by Windows, including Microsoft Store apps. It matches full names, partial names, and initials. For example, `vsc` finds Visual Studio Code. The catalog refreshes when you open the panel after the cached list is more than two minutes old.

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

On the development laptop, the background process used about **2.75 MiB of private working set** with the panel closed. Memory use can vary by system and while the panel is open.

## Build from source

The x64 build requires Visual Studio or Visual Studio Build Tools with **Desktop development with C++** and a Windows SDK. Open the **x64 Native Tools Command Prompt for Visual Studio** in the repository directory and run:

```bat
rc /nologo SpotLite.rc
cl /nologo /utf-8 /std:c++17 /O1 /MD /EHsc /DUNICODE /D_UNICODE /Fe:SpotLite.exe AppSuche.cpp SpotLite.res /link /SUBSYSTEM:WINDOWS
```

Run the resulting `SpotLite.exe`. The build has been tested on Windows 11 x64.
