# Changelog

## 2.2.0 (2026-12-31)

- **Sublime7 can play the LiquidSonics captures again**, as an option beside Vapor7. They are a free 2.6 GB download from the LiquidSonics website: Sublime7 opens the page in your browser, finds the archive in Downloads and unpacks it for you. If you still have them from version 1, they are found by themselves.
- **Programs** in the gear menu switches between Vapor7 and the captures when you have both. Program and settings stay, in every open instance. Vapor7 is the default.
- Either set is enough: Sublime7 also works with the captures alone.
- **Remove** moves Vapor7 or the captures to the trash, after asking.
- **Vapor7 And Captures** in the gear menu shows both sets in one window. It replaces the download screen and **Vapor7 IR Pack**.
- Drag the corner at the bottom right to resize the window: it always keeps its proportions.
- Each instance remembers its window size, also in the session, and whether Advanced Controls or the Master Equaliser is open. New instances open at the normal size.

## 2.1.3 (2026-12-31)

- Vapor7 is now downloaded from the Sublime7 page on GitHub. If you already have it, nothing changes.

## 2.1.2 (2026-12-31)

- Fixed: if audio stopped during a program change, no other program was loaded until it ran again.

## 2.1.1 (2026-12-30)

- **Open Vapor7 Folder** in the gear menu shows where the IR pack is, so you can move or delete it.

## 2.1.0 (2026-12-30)

- **Vapor7 now comes as the IR pack**, so programs load faster. The installer no longer holds the programs: the first time you open Sublime7 it offers to download the pack (1.4 GB, once). You can stop and carry on later, choose the file yourself, or download it in your browser: Sublime7 finds it in Downloads.
- If you already have Sublime7, it keeps playing from the data file you have. **Vapor7 IR Pack** in the gear menu now downloads the pack instead of building it.
- Fixed: on Linux, the mouse pointer could keep the host's shape inside the window, such as REAPER's trim or fade cursor.

## 2.0.2 (2026-12-30)

- Fixed: in REAPER, the VST3 version could freeze for several seconds each time it was added or a project was opened while the audio device was closed or missing. The CLAP version was not affected there.

## 2.0.1 (2026-12-23)

- The header now reads "Vapor | Weave technology": Vapor generates the programs, Weave moves between their takes. The sound is the same as in 2.0.0.

## 2.0.0 (2026-12-22)

- **Sublime7 plays Vapor7 only.** The LiquidSonics captures are no longer read or offered: the welcome, the steps to add them and **Programs** in the gear menu are gone. Everything Sublime7 plays now comes with the installer.
- Sessions and presets from version 1 open with the same program and settings, whichever source they were made with.
- If you had added the captures, you can delete their folder and free about 2.6 GB. The manual says where it is.
- If the Vapor7 data file is missing or damaged, Sublime7 says so and lets you choose the file.
- Fixed: a session, preset or undo loaded right after a program change could come back with the program's factory settings instead of its own.

## 1.9.1 (2026-12-20)

- Vapor7 programs are generated at 48 kHz at most, which covers everything you can hear, and converted to the rate of your project. The **Vapor7 IR Pack** now works at every sample rate.
- With Low CPU on, a new program plays after its first take. Before, it waited for all eight, although Low CPU uses only one.

## 1.9.0 (2026-12-19)

- **Sublime7 plays as soon as it is installed.** New: **Vapor7**, all 221 programs modelled on the Bricasti M7. Every sample is generated when you choose a program; there are no recordings inside. Each program has eight takes for Weave, and is generated at your sample rate up to 96 kHz.
- The LiquidSonics captures work as before and are now optional: a short welcome offers them the first time you open Sublime7, and the gear menu at any time. When they are there, Sublime7 plays them; **Programs** in the gear menu switches every instance between the two. Sessions and presets work with either.
- New in the gear menu: **Vapor7 IR Pack** writes all generated programs to one file (1.4 GB), so they load faster at 44.1 and 48 kHz. It runs in the background, and you can stop it and carry on later.

## 1.8.1 (2026-12-16)

- The gear menu is one narrow column again. It had become very wide in 1.8.0. Colour, New Instances, Keep On Program Change, Weave, CPU and Surround are now submenus, and Colour and Weave show the current choice.

## 1.8.0 (2026-12-16)

- Every category has its own colour: Halls violet, Plates sky, Rooms amber, Chambers tomato, Ambiences mint, Spaces pink, Nonlin lime. The new default, **Auto**, follows the program you load.
- New in the gear menu: **Colour**, with Auto or one of the seven colours for every category. It applies to all instances.
- **Light Theme** works with every colour and has white cards, so values are easier to read. Its crimson accent is gone.
- The gear menu is laid out in three columns.
- The colours are from [Radix Colors](https://www.radix-ui.com/colors) (MIT).

## 1.7.3 (2026-12-16)

- Master Equaliser: the filters now follow analogue curves up to the top of the range. Bells, shelves and Hi Cut at high frequencies no longer get narrower or steeper at 44.1 and 48 kHz, so settings there sound slightly different.

## 1.7.2 (2026-12-16)

By chmaha, with [pschopen](https://github.com/pschopen) as co-author.

- New name: Sublime7.
- New in the gear menu: **About Sublime7**, with the version, the credits and links to the website and the source code.
- VST3: surround tracks of every width now work in REAPER. 4 channels play as quad, 8 as 7.1, 10 as 5.1.4, 12 as 7.1.4, 14 as 7.1.6 and 16 as 9.1.6, the same as the CLAP. Before, only 6 channels (5.1) did.
- VLF Cut is now called Very Low Freq everywhere.
- The program name no longer shows a tooltip with the program's settings.
- Unused code for other capture libraries is gone.
