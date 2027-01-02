# Changelog

## 1.1.0-beta.3

### Fixes

- A game with many DLC no longer shows some of them, or its update, as missing in the Library when they are installed. Thanks to @gosseux for reporting it (#25)
- Check all games, asked from the library, can be cancelled there (with Switch Library Manager Web 2.0.71 or newer) and goes on where it was after closing NXDock halfway. Thanks to @gosseux for reporting it (#25)
- Closing NXDock no longer waits for the copies of the saves (they go on the next time) nor for the reading of what is installed. If it ever takes long again, the report of Settings tells what it waited for. Thanks to @gosseux for reporting it (#25)

## 1.1.0-beta.2

### New

- B in the Library asks whether to leave NXDock or only to disconnect, over the cable too. Disconnected, a button connects to the same library again, and another one can be chosen. Thanks to @gosseux for the idea (#25)
- Settings › Library › "Connect when opening": when off, NXDock opens without connecting to the library. Thanks to @gosseux for the idea (#25)

### Fixes

- A game merged with its update no longer shows that update as missing in the Library. Thanks to @gosseux for reporting it (#25)
- Closing NXDock no longer waits for a DNS that does not answer, nor for the library: it could take a minute. If it ever takes long again, the report of Settings tells what it waited for. Thanks to @gosseux for reporting it (#25)

## 1.1.0-beta.1

### New

- The library over a USB cable, for a console with no network or in airplane mode: plug it into the computer of Switch Library Manager Web (2.0.69 or newer, for Windows, macOS or Linux) and accept its code there, with no users to create. Without a network NXDock offers it by itself; it is also in Settings › Library. Thanks to @gosseux for the idea and for testing the cable (#25)
- How the dumps are named can be chosen, in each dump and in Settings
- Several games of the Library install at once: mark them from the menu of + or by holding a cover, and a window shows what goes of each, its room on the microSD card and about how long it takes
- What the library sends shows its room on the microSD card before saying yes
- Compress games shows how much all the games compressed until now save. Thanks to drmniq for the idea

### Improvements

- The long lists of a window also move with a finger, and a thin bar tells that there is more

### Fixes

- An NSZ or XCZ whose game starts with very small parts installs, instead of failing with a table that is not valid
- The headings of an error left the accented letters in lower case
- In Compress games, the row of a compressed game also counts what its DLC saved, and the free space is no longer cut in Russian

## 1.0.13

### Improvements

- Over MTP, deleting the zip of a save only hides it until the next connection: the save is not touched

### Fixes

- Over MTP, replacing the zip of a save restored nothing if the computer deleted the old one first

## 1.0.12

### Improvements

- `mtp.log` says what the computer deletes and renames over MTP
- In Spanish, merge is "unir", instead of "juntar"

### Fixes

- Over MTP, a computer that remembered the files of an earlier connection could delete, rename or write over a different file or folder

## 1.0.11

### New

- The bar on top always shows the free space of the internal memory and of the microSD, each with its name
- The list of Cheats and mods says how many cheats each game has for the version installed, with those games first, or for which other version there are (with SLMW 2.0.63 or later)

### Improvements

- The memory card is called microSD in all of NXDock
- The console also stays awake while NXDock updates itself, downloads mods from the library or turns them on and off
- Cheats and mods tells when the library does not answer, instead of saying that it has no cheats

### Fixes

- Cheats and mods found no cheats for games with an update until the Library tab was opened a second time
- Until then, the shops did not mark what is installed either, and updating a game did not warn about its cheats and mods
- Titles in capitals left the accented letters in lower case
- The line that names the game in some files of cheats was listed as one more cheat

## 1.0.10

### Improvements

- The list of a large library takes half the memory, and is not read again when nothing in it changed

### Fixes

- Every cover shown kept about 1 MB until NXDock was closed: opened from the Album with a large library, installs ended in «Not enough memory» or NXDock closed
- Running out of memory while unpacking a compressed game stops that install with its error, instead of closing NXDock and the HOME menu (2144-0001)

## 1.0.9

### New

- Parental controls (Settings › Parental controls): behind a PIN, NXDock shows only the games to play and, if you want, the ones of the library to ask for; with SLMW 2.0.58, a game asked for shows a notice in SLMW, and the ones you accept install by themselves
- The Album can open the photos instead of the homebrew menu, which then opens only by holding its button; it can be undone in the same place

### Improvements

- Settings: an icon for each section on the left, to tap or to go through with ZL and ZR, and switches instead of Yes and No
- The speed test shows a gauge that moves with the speed, and tells which number of connections is best and what sets the limit
- The setup wizard ends with what you chose; pressing a line goes back to its step
- The empty queue has a button to the Library, and More keeps a place for the game card, which falls into it when you put one in

### Fixes

- The setup wizard no longer cuts two of its switches, nor its note about installing without the library, in languages with longer words
- The name and the address of the library are read whole in Settings
- Pairing and Shops no longer say the same thing twice, and in More the chosen tile keeps clear of the title of its group

## 1.0.8

### Improvements

- Each long task (installs, compressing, MTP, copies, Space, saves, the SD card check) writes the most memory it used to memory.log, which reports include
- The tests also run with AddressSanitizer and UndefinedBehaviorSanitizer (tools/test.sh --sanitize)

## 1.0.7

### Improvements

- The console stays awake while moving games between the SD card and the internal memory, dumping or archiving them, sending or bringing back saves, and checking games before compressing
- Over MTP, the folder of the internal memory shows up on the computer only once it is allowed with X. Thanks to @gosseux for the idea (#21)
- Compressing a game on the internal memory warns before it starts, more plainly on a console without emuMMC. Thanks to @gosseux for reporting it (#21)

## 1.0.6

### New

- When the library does not answer, NXDock can wake its computer with Wake-on-LAN (Y, or a touch on "Wake the PC"). It needs Switch Library Manager Web 2.0.55 or newer on a computer, not in Docker
- The list of dumps tells which games the library already has, and the dump of a game with a personal ticket warns that it starts only on this console
- Settings › Help has Credits: who makes NXDock and who tests it

## 1.0.5

### Fixes

- With no network, B leaves NXDock again from the Library, as its hint says. Thanks to @gosseux for reporting it (#19)

## 1.0.4

### New

- X opens MTP from any tile of More. Thanks to @gosseux for asking (#19)
- With no network, an error or an empty library, B leaves NXDock from the Library; it asks first while something installs. Thanks to @gosseux (#19)

## 1.0.3

### Fixes

- Games compressed or merged no longer need a ticket: the key goes inside their NCAs, so the system does not ask to check the license online. Thanks to @gosseux for reporting it (#21)
- Before compressing, the notes no longer say it can always be undone: Undo and Repair need the game in the Switch Library Manager Web library (#21)
- The free space of the SD card and of the internal memory fit together at the top with tasks in the queue: the number of tasks goes on the corner of the Queue icon. Thanks to @gosseux (#21)

## 1.0.2

### New

- Compress games can skip only the game at work and go on with the queue: X with games waiting has a third choice, "Only this game". Thanks to @gosseux for asking (#21)
- The console no longer goes to sleep or dims while MTP runs. Thanks to @gosseux (#21)

### Fixes

- A game whose installed program is the one Nintendo made, at a version above 0, is no longer refused in Compress games, nor its update at install, with "Does not start with its update". Thanks to @gosseux for reporting it (#21)
- Compress games shows "Saved on this game", from 0 for each game, instead of a figure that kept growing over the round; the total of the round stays below it (#21)
- The tiles of More fit their texts in every language (#21)

## 1.0.1

### New

- The free space of the internal memory is shown next to the SD card in the top bar (the two take turns when the tab names would not fit), and Compress games shows both with the space gained. Thanks to @gosseux for asking (#20)

## 1.0.0

The first version: everything the betas and the 20 release candidates brought, with the fixes found while testing them. Thanks to everyone who tried them and reported problems, especially @gosseux, @KimPig, @dc-ode-r, @SwedishGojira, @TerrorSource and @h3llb3nt.

### Fixes

- Compress games no longer stops the console with an Atmosphère error halfway through a game. Thanks to @gosseux for reporting it (#20)
- Opened from the Album, Compress games asks to open NXDock from HOME or from a game holding R to merge a game with its update, which needs more memory (#20)
- Opened from the Album, NXDock keeps fewer covers in memory and no longer stops while drawing text when memory runs short (#20)
- Opened from the Album, NXDock reads one cover at a time; In the console and Compress games use less memory and CPU on every frame (#20)

## 1.0.0-rc.20

Twentieth release candidate for 1.0. If something fails, please open an issue with the report NXDock makes.

### Fixes

- A DLC that needs a newer version of its game no longer makes the console offer the update each time the game opens: NXDock records it for the version installed, and in More › In the console "Don't ask again" does the same for the DLC already installed. Thanks to @gosseux (#18)

## 1.0.0-rc.19

Nineteenth release candidate for 1.0. If something fails, please open an issue with the report NXDock makes.

### Fixes

- The console no longer offers to download an update each time a game opens after installing it: NXDock takes back that request when it installs, and in More › In the console a game that still has it shows it with a "Don't ask again" button. Thanks to @gosseux for reporting it (#18)

## 1.0.0-rc.18

Eighteenth release candidate for 1.0. If something fails, please open an issue with the report NXDock makes.

### Improvements

- Installing a game whose DLC on the console needs a newer version now says so, and offers to add the update from the library; without it, the console offers the update each time the game starts. Thanks to @gosseux (#18)

### Fixes

- The window of actions scrolls when its rows do not fit on the screen. Thanks to @gosseux (#18)
- The details of a game in In the console no longer show a button that does nothing. Thanks to @gosseux (#18)

## 1.0.0-rc.17

Seventeenth release candidate for 1.0. If something fails, please open an issue with the report NXDock makes.

### Fixes

- Mods with a name in Korean or other non-Latin letters download and activate. Thanks to @KimPig (#15)

### Improvements

- Mods are downloaded only when you choose them in Mods. Thanks to @KimPig (#17)
- Names and covers follow the language of NXDock, with Switch Library Manager Web 2.0.44 or newer. Thanks to @KimPig (#16)

## 1.0.0-rc.16

Sixteenth release candidate for 1.0. If something fails, please open an issue with the report NXDock makes.

### Improvements

- A part whose check code does not match its name no longer says it arrived damaged: it may also have been rewritten by a tool, and the message says how to tell which with NXPress or the library. Thanks to @gosseux (DeLFuS77/NXPress#171)

## 1.0.0-rc.15

Fifteenth release candidate for 1.0. If something fails, please open an issue with the report NXDock makes.

### Improvements

- A mod made to go on top of another one can now be turned on over it: NXDock asks first, keeps a copy of the files it replaces and puts them back when it is turned off. Turning off a mod with another one on top turns off both, the top one first. Thanks to @dc-ode-r (#14)

## 1.0.0-rc.14

Fourteenth release candidate for 1.0. If something fails, please open an issue with the report NXDock makes.

### Improvements

- In Saves, copies can be deleted: + on a copy offers to delete it, and Y marks several to delete them together. Copies in the library need Switch Library Manager Web 2.0.40 or later, and pinned ones stay. Thanks to @gosseux (#7)

## 1.0.0-rc.13

Thirteenth release candidate for 1.0. If something fails, please open an issue with the report NXDock makes.

### Improvements

- Mods from the library show how their download goes: a card above the mods of the game with a bar, the size, speed and time left, and the percent in the list of games. A game opened meanwhile waits its turn instead of stopping the download, and a mod that can't be downloaded says why and can be tried again. Thanks to @dc-ode-r (#13)

## 1.0.0-rc.12

Twelfth release candidate for 1.0. If something fails, please open an issue with the report NXDock makes.

### Fixes

- Games of a shop with a user and password, like a private Ownfoil, install again: the download now sends them too. Thanks to @h3llb3nt (#9)

## 1.0.0-rc.11

Eleventh release candidate for 1.0. If something fails, please open an issue with the report NXDock makes.

### Fixes

- In Saves, A on a game goes to its copies to restore one; touching the game again does the same. Thanks to @gosseux (#7)

## 1.0.0-rc.10

Tenth release candidate for 1.0. If something fails, please open an issue with the report NXDock makes.

### New

- Files changed by another tool show an orange warning while they install, and an orange «!» in place of the green tick in the queue and in Installed. Settings › Installing › Modified files chooses whether they are refused, installed with a warning (the default) or allowed without one; the content is always checked. Thanks to @gosseux for the idea (#10)

## 1.0.0-rc.9

Ninth release candidate for 1.0. If something fails, please open an issue with the report NXDock makes.

### Fixes

- Files changed by another tool (their header signature does not match) install with sigpatches, with a notice, and without them the message says why instead of a damaged part. Thanks to @SwedishGojira for the report (#10)

## 1.0.0-rc.8

Eighth release candidate for 1.0. If something fails, please open an issue with the report NXDock makes.

### Fixes

- The buttons of the dialogs and of the + menu show the button that really runs them. Thanks to @gosseux for reporting it (#11)

## 1.0.0-rc.7

Seventh release candidate for 1.0. If something fails, please open an issue with the report NXDock makes.

### Improvements

- Lists show a scroll bar, the focus glides and they scroll smoothly; queue rows slide to their new place.
- Installed: the Console, Session and History pill glides, the history shows covers already kept, and empty screens have a drawing.
- Reading the console shows placeholder rows instead of a spinner.

### Fixes

- The Shops list scrolls past eight shops.
- Animations set to none stop every moving picture; better contrast, colours that follow the style and larger touch targets.

## 1.0.0-rc.6

Sixth release candidate for 1.0. If something fails, please open an issue with the report NXDock makes.

### Fixes

- Ownfoil shops open: NXDock asks for their index as a known client, a wrong user or password and the server's own errors are told apart from a lost connection, and a shop.log tells what happened (#9, thanks @h3llb3nt).
- Saves opens and changes kind much faster (#7, thanks @gosseux).

### New

- Saves: games can be marked with Y to copy only those; Copy all says it makes one copy per game (#7).

## 1.0.0-rc.5

Fifth release candidate for 1.0. If something fails, please open an issue with the report NXDock makes.

### New

- MTP: a whole folder can be dragged to an install folder; the games in it, also in subfolders, are installed one after another (#6, thanks @gosseux).
- With no network at the start, NXDock opens on More, where MTP, USB and the SD card are (thanks Gosseux).

## 1.0.0-rc.4

Fourth release candidate for 1.0. If something fails, please open an issue with the report NXDock makes.

### Fixes

- MTP: while the install is behind, the cable keeps being read, so Windows does not give up the copy.
- MTP: an install that ended well is told to the computer as a copy that went well, even if more data arrives.
- MTP: the empty transfer that closes some files is read before answering, so the copy does not stall.
- MTP: a copied file stays in the install folder for the session, so it can be deleted and copied again.

## 1.0.0-rc.3

Third release candidate for 1.0. If something fails, please open an issue with the report NXDock makes.

### Fixes

- Installing over MTP no longer fails with error 2506-0002 when it starts (#6, thanks @gosseux).

## 1.0.0-rc.2

Second release candidate for 1.0, with the rest of the review: the medium and low findings. These changes have not
been tested in depth yet. If something fails, please open an issue with the report NXDock makes.

### Fixes

- Install: contents already on the console are checked before they are used again, no ticket is skipped, and a game
  missing a content can be removed. Removing an update no longer deletes a content its game still uses.
- Install: an older update that cannot downgrade says so instead of "damaged file". Consoles on 22.0.0 and 23.0.0 are
  known.
- Compressed files (NCZ): a damaged or oversized one is refused before it takes memory or time.
- Merge and Compress games:
  - the original is checked while it is read;
  - an update over a merged game waits until it is known it can be merged;
  - undoing keeps the recipe until the reinstall ends;
  - the manual and the legal information are kept;
  - the compressed mark is no longer lost;
  - a power cut no longer takes the icon away from HOME.
- Network: shop files on another https server are checked with the console's own certificate authorities. A library
  found at another address is shown in the list to pick, instead of being sent the key by itself. Leaving NXDock no
  longer waits for downloads.
- Mods are put in place and taken away in the background, so the screen and HOME keep answering. Changing game in
  Cheats and mods no longer freezes.
- Saves: of the copies made before restoring, the newest five of each game are kept.
- The old HOME shortcut stays if the SD card is full.
- A power cut while saving no longer loses the history, the pairing or the files copied over MTP.
- The report no longer has the first, cut line of a large log.
- The text viewer, a game card swapped quickly, the quick menu of a cover that switched games, test files left on the
  SD card, and several smaller hangs and memory uses.

## 1.0.0-rc.1

Release candidate for 1.0. Since beta.19 all of the code has been reviewed for bugs. If something fails, please open an
issue with the report NXDock makes.

### New

- Language per game, cheats turned on one by one, and saves made when missing.
- The library can ask to check every game, repair one, or get this console ready from another.
- Shops found on the network, an address away from home with user and password, and installing compressed.
- Dumps to the SD card or a USB disk.
- A picture viewer in the file explorer.
- A waiting job in the queue is moved up or down by holding it.
- Merge a game alone, without its update.
- Compress games is marked experimental.

### Fixes

- Install: the new version is registered before the old one goes, and games from XCI or a game card no longer show as
  damaged when checked.
- Compress games: the console reads the new game whole before the original is deleted, and the tasks of Space wait for
  it.
- Saves: an empty zip is refused, and a restore cut half way gets the save from before back.
- Cheats: the user's own cheat file is kept.
- MTP: a copy cancelled on the computer no longer leaves the session stuck.
- The SD card closed by the system (error 2001-0123) is opened again once.
- USB, the speed test, the SD card check and covers: several hangs and false warnings.
- 2 % of each storage is kept free (between 64 MB and 1 GB).
- Less memory when merging and compressing, installing over the network and over MTP.

## Unreleased

- Compress games: a game whose first section starts before 0x4000 (some tools put it at 0xC00) comes out with its
  sections from 0x4000, as Nintendo lays them out

## 0.9.0-beta.19

These changes have not been tested in depth yet, so some bugs may remain.

- MTP: leaving the MTP screen or NXDock while the computer is copying can no longer hang NXDock.
- MTP: a file an install never takes no longer keeps MTP busy for the next one.
- MTP: a copy cancelled or cut short on the computer no longer throws the session out of step.
- MTP: the log says the speed of the cable (USB 1, 2 or 3), and NXDock asks for it again if the system does not
  know it yet (#6).
- The notice of Merge and compress says that official updates coming from another console must not be accepted
  either.

## 0.9.0-beta.18

These changes have not been tested in depth yet, so some bugs may remain.

- Copying a game over MTP with a USB 3 cable no longer stays stuck on "Waiting for more files" (#6, thanks @gosseux).

## 0.9.0-beta.17

These changes have not been tested in depth yet, so some bugs may remain.

- Installing over MTP starts once the file begins to arrive, so it no longer fails at once with "The connection was
  lost" (#6, thanks @gosseux).
- A copy from the computer that stops, over MTP or USB, now says to check the cable instead of the WiFi and the
  library, and the log says how much of the file arrived.

## 0.9.0-beta.16

These changes have not been tested in depth yet, so some bugs may remain.

- Send a report leaves out game names, addresses of the library and of shops, and IP addresses from the logs and
  the history (#4, thanks @TerrorSource).

## 0.9.0-beta.15

These changes have not been tested in depth yet, so some bugs may remain.

- Going on with an update after the console went off no longer copies the saves and checks the mods a second time:
  that was done before the install stopped (#4, thanks @TerrorSource).
- The log of an install that stopped is kept as install-stopped.log next to the new one, and goes with a report.
- When the same install stops again on its way, NXDock says so in orange and puts Discard in focus, with "Try once
  more" beside it; opened from the Album, it also points to the HOME shortcut, which has more memory.
- Opened from the Album, an install takes much less memory: about 36 MiB less up front for each part, and smaller
  rounds for the threads. When memory still runs out, the install ends with the "Not enough memory" error instead of
  closing NXDock and the HOME menu with it (#4).
- A compressed part whose stream is only a few bytes long installs whole.
- Ending an install no longer lets two of its threads into the same buffer at once, which could close NXDock.

## 0.9.0-beta.14

These changes have not been tested in depth yet, so some bugs may remain.

- An Atmosphère with the signature patches built in (such as the fork by borntohonk for firmware 23.5.0) counts as
  sigpatches: the warning on the page of a game and the "No sigpatches" mark in the library no longer show with it
  (switch-library-manager-web#204, thanks @TerrorSource).
- The signature error (2002-4058) and the explanation of sigpatches name sys-patch and an Atmosphère with the patches
  built in, as the sigpatches of 23.0.x do not apply to firmware 23.5.0.
- After sending a report to the library, NXDock says where to find it: in Switch Library Manager Web, on the card of
  the console in Consoles, and in Diagnostics (switch-library-manager-web#205, thanks @TerrorSource).

## 0.9.0-beta.13

These changes have not been tested in depth yet, so some bugs may remain.

- While a game installs or waits in the queue, its cover in the library shows a blue ring with the percentage or a
  blue clock; installing it again says its place in the queue.
- Installed › On the console finds games that are installed but not on the HOME menu (its list lost them), and +
  puts them back with their update and DLC. Only that list changes.
- The newest version of each update is known again: the list comes from the titledb that is still updated.
- When the console refuses the signature of a game (2002-4058), the error says that the sigpatches are missing or
  are not for this firmware, instead of blaming the SD card.

## 0.9.0-beta.12

These changes have not been tested in depth yet, so some bugs may remain.

- Compressing a game and merging it with its update leave 64 MB free on the card, and installing an NSZ or
  XCZ counts the room each part takes once it is decompressed.

## 0.9.0-beta.11

These changes have not been tested in depth yet, so some bugs may remain.

- Games that keep their names compressed in the control data show a readable name in Space, in Saves and for
  the game card.

## 0.9.0-beta.10

These changes have not been tested in depth yet, so some bugs may remain.

- Shared with the library, when allowed: the firmware, Atmosphère, emuMMC, free space and sigpatches of the console,
  and how long each game was played.
- Settings › Help: Send a report to the library. The logs, the history and the crash reports go to Switch Library
  Manager Web as a ZIP to attach to an issue, without keys, saves or names. The error cards of the queue and of
  Compress games have the same button.
- The page of a game says in an orange line when no sigpatches are found; the game installs all the same. The line
  can be turned off in + and back on in Settings › Installing.
- The library can ask to remove a game. NXDock always asks first, copies its saves as Settings › Saves says, and
  removes the game with its update and DLC.
- Settings › Help › Code and license: who makes NXDock, its license and that it has no warranty, with a QR to the code
- An unofficial build has another name and a plain icon, and says so in the top bar, in its version and on opening

## 0.9.0-beta.9

- Compress games: a collection of several programs is read with all its contents, so its metadata is never left out

## 0.9.0-beta.8

These changes have not been tested in depth yet, so some bugs may remain.

- Compress games: what a game holds more than once is stored once, wherever it is, also when a game is compressed by
  itself, and the next part is read while the one before is compressed: some games come out about 10 % smaller, and
  faster.
- The name and logo of NXDock are not licensed with the code: a modified version needs its own (TRADEMARKS.md).

## 0.9.0-beta.7

These changes have not been tested in depth yet, so some bugs may remain.

- In the console: deleting many games at once, the question fits on the screen (fewer games listed, "and N more"
  grows) and its long lines end in "…". While it deletes, a bar says which game, of how many, and when it copies its
  saves; each game leaves the list as soon as it is gone. "1 update", not "1 updates", and no "0 DLC".
- In the console: up and down reach the boxes of the question to delete, and A ticks them. While several games are
  deleted, Cancel stops before the next one, never in the middle of one, and says which were not touched.
- In the console, Space and their counts: only games by default; the shortcuts of homebrew on the HOME menu show again
  with "Also show homebrew shortcuts" in the + menu.
- Compress games: the screen goes dark to save battery while it works, as when installing. Both say, small, the game
  at work and, in a queue, which of how many.
- Lists that jump by letter (Compress games, In the console, Space): a stick that drifts a little no longer jumps
  to another letter or moves the chosen game. Only the d-pad and the left stick pushed clearly move them.
- Compress games: the screen stays smooth while it compresses. The work runs below the drawing of the screen, spread
  over the cores.
- Compress games: compress.log keeps the whole round, each game under its title, and says the step where a game
  failed. Before, each game emptied it.
- Compress games: the summary at the end says "2 of 3 games compressed" when one failed, shows that game in grey
  among the covers, and its line in red fits inside the box.
- Compress games: a game whose installed data cannot be read says so, with what to do, whether it is the base game or
  the update, and its code, instead of "The game could not be compressed". Games that fail are in the history too.

## 0.9.0-beta.5

These changes have not been tested in depth yet, so some bugs may remain.

- Compress games: mark one, several or all games (Y, a tap on the box, or the + menu) and compress them in a queue,
  with one question for all. More can be added while it works, and it goes on when you leave the screen.
- Compress games: while it works, a card with the cover, the share done, the speed, the time left, the steps, the size
  before and after, and what comes next. At the end, a summary of what each game saved.
- Compress games: Y marks, as in the other lists; showing every game moved to the + menu.
- Compress games: a game with its update is now also merged and compressed in one pass, in about half the time. In
  0.9.0-beta.4 only games without an update were done in one pass. It measures first only when there is no room to do
  it in one go, and the screen says so.
- Compress games: it says "Getting ready" at the start, instead of "Measuring".

## 0.9.0-beta.4

These changes have not been tested in depth yet, so some bugs may remain.

- + opens the menu of actions on every screen: In the console, the queue, the shops, the page of a game, Space and dumps
  and Compress games. − opens it too. Each row shows the button that does the same.
- Mark all and Clear the marks wherever there are boxes to tick.
- Deleting a game from In the console can copy its saves first, to the library or to the SD card, as Settings › Saves
  says.
- The copy of the saves before an update, a repair, a removal or going back now goes to the SD card when no library is
  linked, and takes the console's and BCAT saves too, not only each user's.
- A restore that fails half way puts the save back as it was.
- In the console: the page of a game checks it and repairs it from the library from its + menu.
- In the console: Play opens a game from its page; inside another game NXDock asks first, as it closes.
- In the console: the play time, how many times a game was opened and when it was last played.
- In the console: + sorts the list by name, size, last played, play time or where it is; the page shows the title ID.
- In the console: updates and DLC without their game show in the list, with a filter, and their page can install the game.
- Space › Tickets: every ticket with its game; those without a game can be deleted, saved to the SD card first.
  Clean leftovers also takes the tickets without a game, common and personal, each .tik saved to the SD card first.
- Deleting a game from In the console can also remove its mods and its ticket.
- Install over USB from DBI's dbibackend too, besides NS-USBloader: NXDock finds which one is on the computer.
- NSZ files made with a long window (up to 128 MiB) also install when NXDock is opened from the Album, and lack of
  memory is shown as such.
- Content made for Switch 2 is refused before anything of it is installed.
- Installs write to the SD card in larger pieces when NXDock runs as an applet.
- The install log notes the memory NXDock has at the start and at the end of each job.
- MTP: each game in Installed games has a Mods & Cheats folder, its folder in atmosphere/contents, to copy mods
  into, rename and delete.
- MTP: a save zip dropped back on its game in Saves restores it; the save it replaces is copied to the SD card first.
- MTP: files over 4 GB copied to a FAT32 SD card are kept in parts, so the console reads them as one file.
- When an install does not fit on the SD card, a line under the destination offers the internal memory for that
  install only.
- The file explorer shows which games are installed, which updates and DLC are for installed games, and which files
  are older than what is installed.
- Game card: a tile in More while a card is inserted installs its game, update and DLC.
- Update installed games from here, in the + menu of a folder and of a shop: the newer updates and DLC found there,
  all ticked, go to the queue.
- Invert marks in the + menu of every list with boxes to tick.
- Text files (.txt, .log, .ini, .json, .cfg, .md) open read only in the explorer, up to 4 MB.
- In the console: + plays a random game.
- A .nro opens from the explorer after a question; what the queue had can carry on when NXDock opens again.
- The text viewer keeps Wrap lines for the next time.
- MTP and NS-USBloader: once the cable is in, a chip shows its speed. At USB 2.0 it offers USB 3.0: the line goes in
  system_settings.ini with a copy kept first, and the console reboots when nothing is installing.
- Settings: the copy of the saves and the automatic copies have a group of their own, Saves.
- Settings: the panel on the right says what the row in focus does and its value now; the rows of the network keep
  the speed test.
- Compress games is no longer experimental: it is always on and has its own tile in More.
- Compress games no longer measures every game first: the list is ready in seconds, and what a game saves shows when
  it is compressed. Its DLC are compressed with it when they take less room.
- Compressing a game is much faster: it is compressed once instead of twice, and a part is written while the next one
  is compressed.
- In the console: the + menu of a game compresses it, and that of the list opens Compress games.
- More shows its tools in three rows of tiles of the same size; the game card, while one is in, comes at the end of
  Your console.
- With the screen off in handheld mode, NXDock no longer draws what cannot be seen, and the queue is no longer copied
  every frame: more of the CPU is left for installing.

## 0.9.0-beta.3

These changes have not been tested in depth yet, so some bugs may remain.

- Installing an optimized game over its own update no longer leaves it unable to start: the files it shares with
  that update stay when the update is removed.
- Installing an optimized game with its update under it no longer asks whether to install it again.
- + opens the menu of actions of each screen, and no longer closes NXDock: the HOME button does that.
- Every tab of the top menu shows its icon and its name when they fit.
- The first action of a file or folder says only Install.
- A game the library sends without a name or a cover no longer shows only a question mark.

## 0.9.0-beta.2

These changes have not been tested in depth yet, so some bugs may remain.

- Styles in Settings › Look: NXDock, RuneStone, Vampire and Huntress, as in NXPress, in light and dark.
- An official update over a game compressed by NXDock or optimized with NXPress no longer breaks it (error
  2002-4021): before it is queued, NXDock offers to install the original game first or to leave the update out, and
  Compress games shows such a game with both ways out. Thanks to Insane91_PL (GBAtemp) for reporting it.
- The queue always installs a game before its update and its DLC, whatever order they were added in.
- Installing an optimized game removes the updates merged into it, a merged game no longer asks to download its
  update, and merging keeps the system version the update asks for. Thanks to Trickster101 (GBAtemp) for reporting it.

## 0.9.0-beta.1

The first public beta. It has not been tested in depth yet, so it may still have bugs and errors: please
report any problem you find, on the issues page or on Discord.

- Installs NSP, NSZ, XCI and XCZ from Switch Library Manager Web over the network, paired with a code, with no
  addresses or keys to type.
- Also installs from the SD card, a USB disk (FAT32 or exFAT), MTP, NS-USBloader and shops of the kind of Tinfoil and
  Ownfoil.
- Installs the extra compression of NXPress (NCZSECT2 and NCZSECT3) as it is.
- All or nothing: every part checked against its SHA-256, only what is missing downloaded, an install cut by the
  console going off goes on where it stopped; Check and Repair for installed games.
- The save of a game copied before an update, a repair or another version.
- Update all, another version of an update, undo, history, and what is missing for every game on the console.
- Files on the SD card and a USB disk: copy, move, rename, new folder and delete.
- Saves, space and dumps, a check of the SD card, cheats and mods.
- Compress games (experimental): installed games compressed, and a game merged with its update.
- Updates itself after checking the signature of the release.
- A shortcut on the HOME menu that opens NXDock with all the memory of a game.
- Made for the buttons and the touch screen, light and dark themes, 11 languages and a first-run wizard.

Details of each feature are in the [wiki](https://github.com/DeLFuS77/NXDock/wiki).
