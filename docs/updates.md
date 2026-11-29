# Updates

How new firmware gets from this repo onto the boxes (section 13 of the requirements). The box's side is in `lib/app/src/app/updates/`; publishing is `.github/workflows/release.yml`.

## What's in a release

Each release is a GitHub Release on this repo, tagged `v` plus the version (for example `v0.2.0`), with two files attached:

- `firmware.bin`: the Core2 firmware.
- `firmware.json`: what the box reads to decide whether to update. For example:

  ```json
  {"version": "0.2.0", "notes": "Louder voices", "size": 1234567, "sha256": "…"}
  ```

`scripts/make-release.sh` makes both from a built firmware file.

## Publishing a new version

1. In a pull request, change `kFirmwareVersion` in `lib/app/src/app/Version.h` (for example from `"0.1.0"` to `"0.2.0"`), and merge it into main.
2. On GitHub, go to **Actions**, then **Release**, then **Run workflow**.
3. Write a sentence or two on what's new. Admins see this in Telegram, so write it for them, not for developers.
4. Tick **Publish** and run it.

The workflow runs the tests, builds the firmware, makes `firmware.json` and publishes the release. It refuses to publish from any branch other than main, or a version that's already been released.

Leave **Publish** unticked for a practice run. Everything is built and checked, and the two files are kept with the run under **Artifacts**, but nothing is published and no box sees it.

## How a box finds and installs it

- The box only ever looks at `https://github.com/FionaKateM/family-voice-note/releases/latest/download/firmware.json`. That address is built into the firmware, and no message can change it. GitHub's "latest" skips drafts and pre-releases.
- Once a day, at 6pm in the box's time zone, it fetches that file. If the version is newer than its own, every admin gets "Version 0.2.0 is available. Send /update to install." Each version is only announced once. If the box is off or offline at 6pm, it checks as soon as it can that evening, up to 10pm; after that it waits for 6pm the next day, so nobody gets the message late at night. If GitHub can't be reached, it tries again an hour later, within the same hours.
- The check is skipped until the box's time zone has been set during setup.
- `/update`, or the Update button in `/settings`, checks straight away. It replies with the version, the note on what's new and Yes and No buttons, or "Already up to date". While there are no releases at all, GitHub answers "not found", which the box treats as up to date.
- On Yes, the box downloads `firmware.bin` from that version's own release, checks its size and SHA-256 checksum against `firmware.json`, installs it and restarts. A download that doesn't match is thrown away and nothing changes.
- Once it's back and has reached Telegram, the admin who said Yes gets "Updated to 0.2.0." and the other admins are told who updated it.
- If the new version doesn't work, the box goes back to the old one by itself (see below), and every admin is told the update didn't work, why, and which version the box is on. That version is never offered again. A newer one is.

## Installing and going back on the device (ticket 2.7)

The Core2's 16 MB of flash has two app slots of 6.25 MB each (the standard `default_16MB.csv` partition table, unchanged). The firmware is about 3.4 MB, so there's room for it to nearly double. The box runs from one slot and writes an update into the other, then restarts into it. The old version stays in its slot, untouched, until the next update.

A new version is **on trial** until it reaches Telegram. While it's on trial, the box goes back to the old version if:

- it starts more than **3 times** without reaching Telegram (it keeps crashing or restarting), or
- it has had **Wi-Fi for 5 minutes** in total and still hasn't reached Telegram.

Time without Wi-Fi doesn't count, so a box that's offline never goes back for that reason: it waits until it's online to decide. (Being switched off and on does count as a start.)

Two things make this work:

1. **The ESP32's bootloader.** This Arduino framework has ESP-IDF's "app rollback" turned on. A newly installed version starts in a "waiting to be checked" state, and if it restarts in that state, the bootloader starts the old version instead. That catches a version so broken it crashes before any of our code runs. The framework normally clears that state the moment the app starts; `src/core2_main.cpp` stops it (`verifyRollbackLater`).
2. **Our own rules** (`UpdateTrial`, in `lib/app/src/app/updates/`). The bootloader only allows a new version one start, so a single power cut would send it back. So as soon as `setup()` starts, `Core2FirmwareInstaller` tells the bootloader the version is fine and counts starts itself, and checks every 10 ms for the 5 minutes of Wi-Fi.

To go back, the box marks the running version as not working and restarts, and the bootloader starts the old one. The old version knows an update didn't work because the update code saved where it was going before it restarted, and it isn't running that version.

## Testing updates on the device

Never publish a broken version as a real release: every box looks at the latest release. Instead there's a separate test build, `core2-updatetest`. It's the real box, except that it looks for updates in one GitHub **pre-release** tagged `update-test`. GitHub's "latest" never points at a pre-release, so no real box can see it. Typing `update` into the serial monitor installs whatever is there, as if the first admin had pressed Yes. Its version, and any deliberate fault, come from two settings when it's built:

```bash
FVB_TEST_VERSION=0.1.0.3 FVB_TEST_FAULT=FVB_TEST_BREAK_CRASH pio run -e core2-updatetest
```

- `FVB_TEST_NONE`: a good version.
- `FVB_TEST_BREAK_CRASH`: crashes 3 seconds after its start-up checks, every time. Should go back after 3 starts.
- `FVB_TEST_BREAK_CRASH_EARLY`: crashes before its start-up checks. Only the bootloader can catch it; should go back after 1 start.
- `FVB_TEST_BREAK_NO_TELEGRAM`: runs, but never connects to Telegram. Should go back after 5 minutes with Wi-Fi.

Any of these flags in another build stops it compiling. To run a test: install a good test version over USB, put the next version's `firmware.json` and `firmware.bin` (from `scripts/make-release.sh ... --version`) on the `update-test` pre-release, and type `update`. Ask Fiona before creating or changing that pre-release, and delete it afterwards. GitHub can keep handing out the old `firmware.json` for a few minutes after it's swapped, so if `update` does nothing (the reply in Telegram names the previous version), wait a few minutes and type it again. Install the real build (`pio run -e core2 -t upload`) when done.

**Building on Fiona's Mac:** the project is in Documents, which syncs to iCloud Drive, and iCloud can delete files from `.pio/build` part way through a build ("No such file or directory" for files the build just made). Building somewhere outside Documents avoids it: `PLATFORMIO_BUILD_DIR=~/pio-build pio run -e core2-updatetest`.

Versions are compared as numbers, so `0.10.0` is newer than `0.9.0`. An older or equal version is never offered.

## Trying it on the laptop

On the desktop build, installing is pretend: the download really happens and is really checked, but the laptop program can't replace itself. Instead it saves the file in `desktop-data/firmware/`, stops, and the next time you start it, it acts as if it were the new version. That way you can see the whole conversation.

You don't need a real release. Make a pretend one in a folder (any file will do as the "firmware"):

```bash
scripts/make-release.sh .pio/build/desktop/program desktop-data/test-release --version 9.9.9 --notes "A test update"
```

Start the box pointed at that folder instead of GitHub:

```bash
.pio/build/desktop/program --release-folder desktop-data/test-release
```

Send `/update` to the bot from an admin's phone (or press Update in `/settings`), press Yes, and the program stops. Start it again the same way and you'll get "Updated to 9.9.9."

To see what admins are told when an update doesn't start properly, start it with `--undo-update` straight after a pretend install. It throws away the pretend version, as the device does when it goes back to the old firmware.

To go back to normal, start the program once with `--undo-update` (or delete `desktop-data/firmware/`). Building a version newer than the pretend one also clears it.

## Not done yet

- The laptop build doesn't simulate going back by itself: use `--undo-update` (above) to see the messages.
