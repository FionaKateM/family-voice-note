# Build plan

Tickets are handed over one at a time, in order. Each one finishes with tests passing, a pull request, and a short plain-English note of what was built and anything that changed from the requirements.

| When | Stage |
| --- | --- |
| Now to 23 Nov 2026 | Stage 1: everything that doesn't need the device, on the desktop build |
| 23 Nov to 14 Dec | Stage 2: get it working on the Core2, try interface ideas, real-world testing |
| Mid Dec to end Jan | Stage 3: three devices, set up by someone non-technical |

## Stage 1: Before the device arrives

Goal: a working box on a laptop that talks to real Telegram. Everything except the actual hardware.

**1.1 Project setup.** Repo structure, two builds (`core2` and `desktop`) from one codebase, small interfaces for each piece of hardware, a test runner, and GitHub Actions running the tests on every push. Add `.gitignore` rules and `secrets/setup.example.txt` so real secrets can't be committed. The `core2` build only needs to compile at this stage.

**1.2 Storage.** Settings, people lists (admins, contacts, monitors), per-contact folders and index files, the outbox, the bin, and `setup.txt` handling (read, store, delete). All with tests.

**1.3 Telegram connection.** Long polling, sending text, buttons and button presses, uploading voice notes with duration, downloading files, reactions, profile photos and invite links. Decide whether to use UniversalTelegramBot or write a small client, and note why.

**1.4 Conversation engine.** Works out who each message is from (admin, contact, monitor, unknown), routes commands, and runs multi-step conversations that survive a restart. Unknown people are ignored.

**1.5 Invite and setup flows.** Contact, monitor and admin invites, the contact setup conversation, admin approval, and `/me` for contacts.

**1.6 Admin settings.** The `/settings` button menu and direct commands, the timezone picker (country then city), the moved-country prompt (see section 8 of the requirements), `/status` and `/trash getlast`.

**1.7 Message handling.** Storing incoming voice notes and marking them unread, the voice-only auto-reply, the outbox with retries, read reactions, and monitor copies.

**1.8 Time.** Internet clock, timezones and daylight saving, quiet hours that cross midnight, the contact asleep check, and the timezone guess from the internet connection at setup. (The moved-country prompt moved to ticket 1.6.)

**1.9 Housekeeping.** Bin clear-out after 30 days, removing old messages, the storage alert, the offline-for-24-hours alert, and the low battery alert logic.

**1.10 Updates.** A GitHub Action that builds the firmware and publishes a release with a version number and checksum. The `/update` conversation and daily check. On the desktop build, installing is simulated.

**1.11 Desktop screen.** A 320×240 window with keyboard keys standing in for the three buttons, and rough versions of the home, recording, review and history screens. Uses the laptop mic and speakers.

**Stage 1 is done when** Fiona can, from her phone: invite a test contact, approve them, have them send a voice note that plays on the laptop box, record a reply that arrives as a normal voice bubble, see the 👀 reaction, change settings with buttons, and receive copies of voice notes.

## Stage 2: The device arrives

Goal: everything from Stage 1 running on the Core2, the audio proven, and an interface Fiona is happy with.

**2.1 Bring-up.** Done and merged. M5Unified, screen, touch, buttons, LEDs, SD card and Wi-Fi all working. `/status` reports which Core2 hardware revision it is. Done as a hardware check build (`pio run -e core2-check -t upload`) that shows each part working on screen. `/status` gained a Device line, which shows on the device once Telegram runs there (ticket 2.3).

**2.2 Audio test (do this before anything else in Stage 2).** Done 29 Nov and merged: passed. Play a real Telegram voice note, then record an MP3 and send it, with the screen running at the same time. Report on sound quality, memory and processor load. This is a go/no-go point.

**2.3 Move the Stage 1 code onto the device.** Done 29 Nov and merged. Task and core setup, and locking for the shared screen and SD card bus.

**2.4 Wi-Fi setup.** Remembering several networks, the setup hotspot with its password on screen, and the setup problem screens. Also pick up the commit "Hardware check: accept pasted setup at any time, so Wi-Fi can be changed" (a960697) from the `ticket-2.1-bring-up` branch, which never reached main. It will clash a little with ticket 2.6's `loud` and `stop` commands in the hardware check (`src/core2_check.cpp`): once pasting works at any time, keep those two words working as commands when nothing has been pasted yet.

**2.5 Real screens.** Built from what Fiona decides in testing: home, recording, review, history, unread, asleep, quiet hours, low battery and offline. The screens are merged (pull request 20), and so is the start-up screen showing the child's name, "<name>'s voice box" and the version (pull request 22). Left to do: the admin setting to turn swipes off (requirements section 12).

**2.6 Audio polish.** Volume levels, levelling of quiet and loud voices, the hearing safety cap and chimes.
- Chimes: done and merged (pull request 21). The speaker turned out to have separate channels with their own volumes, so alerts play on their own channel at the alert volume and nothing needs switching back. A chime waits for anything playing to finish; voice notes arriving together get one chime. The low battery sound plays too (its LED pattern is 2.8).
- Volume levels (branch `ticket-2.6-levels`): one set of rules (`lib/app/src/app/audio/Volume.h`) used by `/volume`, `/alertvolume`, the `/settings` menu, the Volume screen and the speaker code. Voice volume 10% to 100% in steps of 10 (`/volume 75` saves 80%), alert volume 0% to 100%. The speaker itself now only takes a new voice volume when the next voice note starts, so a change can never land part way through one.
- Hearing safety cap: `kHearingSafetyCapDb` in `lib/app/src/app/audio/Volume.h`, the speaker's main volume, applied to every channel and put back every time the speaker starts. Printed in the log at start-up. Measured 29 Nov on the first box with a phone app, at 0.5 m: 68 dBA with the cap at -6 dB, and 71.8 dBA at 0 dB (the speaker flat out). That's under the 80 to 85 dBA target even at full, so the cap is 0 dB. Measure each of the other boxes the same way. Measure with the hardware check: type `loud` into the serial monitor for 10 seconds of steady hiss at 100% voice volume, levelled like a voice note.
- Levelling: voice notes and the child's recordings are evened out as they play or record, with a limiter so nothing clips (`lib/app/src/app/audio/Leveller.h`). It replaces the fixed doubling voice notes had before. The laptop build does the same.
- Still to do: measure the cap on the box and set the number, then try levelling with real voice notes from quiet and loud senders.

**2.7 Updates for real.** Installing and rolling back on the device. Built on branch `ticket-2.7-updates`: the box installs into its spare app slot (the partition table didn't need changing) and goes back by itself if a new version keeps restarting or can't reach Telegram within 5 minutes of Wi-Fi; time offline doesn't count. Admins are told why, and that version isn't offered again. Tested on the device with a separate `core2-updatetest` build and a GitHub pre-release no real box looks at, not by publishing a broken version (details in `docs/updates.md`).

**2.8 Power.** Battery level, charging detection and low battery alerts. Also the unplugged warning (on battery for 30 minutes) and the switching-off message at 3%, then a clean shutdown (section 4 of the requirements).

**2.9 Approving name and photo changes.** When a contact changes their name or photo with `/me`, the change waits for an admin to approve it. Every admin gets a message showing what it's changing from and to, with Yes and No buttons. The first admin to answer decides, the others are told, and the contact gets an approved or not approved message (no reason given). The box keeps the old name and photo until then, and a newer change replaces one that's still waiting. Also: when a new contact finishes setting up, send the admins' "Approve?" message as their photo, with all their details underneath. Also: admins can add themselves as a contact from `/addcontact` (Me or Someone else), with no invite link and no approval, and their own `/me` name and photo changes save straight away. The other admins are told, with no buttons (requirements section 10). Built on branch `ticket-2.9-approvals`. Decided during the ticket (now in the requirements): a new contact's photo is downloaded when they finish setup and deleted with everything else if they're turned down; a new name or photo from `/me` is kept separately until an admin answers; and both kinds of approval send every admin a reminder after 6 days and run out after 7, when anything new is deleted and the person is told. The bot now sends photos (`sendPhoto`, `editMessageCaption`). In `/settings`, the Contacts menu's "Invite a contact" button is now "Add a contact".

**2.10 Idle dim, unread glow and asleep.** Decided 29 Nov 2026, built on branch `screens-dim-glow-zzz` (requirements section 4):
- Idle dim: after a set time with no taps or presses (default 1 minute; admins set 30 seconds to 10 minutes with Screen dim in `/settings` or `/idledim`), the screen dims and shows a holding screen ("<name>'s voice box", white on black). The next tap or press only takes it away and brightens the screen, and does nothing else. On waking, a recording on review stays there; otherwise the contacts list, on the first contact with unread messages, or the one it was last on. The time doesn't count while playing or recording. A new message brightens the screen and restarts the time. Quiet hours aren't affected.
- A recording left on review is no longer binned after 2 minutes: it waits until the child sends or deletes it.
- Unread: a gentle blue glow (red, gold and white were tried first) behind the photo of every contact with unread messages, middle or side. The count badge is only on the middle contact; side contacts get no badge or dot.
- Asleep: a small "Zzz" on top of the darkened photo, following the inside of its bottom left edge, clear of the unread badge.
- The glow is smooth: one-pixel rings fading out gently, and on the Core2 the photo's round edge is now blended into what's behind it rather than cut pixel by pixel. To leave a gap between the glow and the top of the screen, the glow is about 11 pixels wide and the middle photo's radius went from 82 to 78.
- To tune on the device: how dim it goes (`kDimBrightness`, 15% to start) and how strong the glow is.

**Admins get copies (no monitors).** Decided 29 Nov 2026, on branch `admins-get-copies`. There's no separate monitor role any more: `/addmonitor`, monitor invites and the monitors list are gone. Each admin chooses their own copies (off, sent only, received only or all) with "My copies" in `/settings` or `/copies`. There's no default: new admins choose during invite setup, after Join, and admins who didn't go through setup (the first admin, and existing admins) are asked once in Telegram when the box connects. They get no copies until they choose. An admin who is the contact in a conversation doesn't get a copy. Monitors saved by older versions who weren't admins are dropped, and the old box-wide setting is deleted. The contact setup notice now always says "[Child]'s parents can hear voice notes to and from you." Admin invites now get the 6-day reminder and run out after 7 days, like contacts. (This changes what tickets 1.2, 1.4, 1.5 and 1.7 above describe.)

**2.11 Possessive names.** Decided 29 Nov 2026, built on branch `possessive-names` (requirements section 9). Wherever a name is made possessive, on the box or in bot messages (the child's name or a contact's), a name ending in s or S gets just an apostrophe: "Dennis' voice box", not "Dennis's". One helper, `possessive` in `lib/app/src/app/Names.h`, used everywhere: the starting and holding screens, and every bot message that made a name possessive.

**2.12 Quiet hours on the box.** Decided 29 Nov 2026, built on branch `ticket-2.12-quiet-hours` (requirements section 5). Before this, quiet hours only stopped the chimes and held the low battery sound; the screen and LEDs stayed on.
- During quiet hours the screen and LEDs are off, with no sounds, and a new message doesn't light the screen.
- A tap or press shows the quiet hours screen for about 10 seconds, then it goes dark again. It's dim, like the idle dim, with a Zzz in the same style as a sleeping contact's photo and the time the box works again. In the last 3 hours (or all of quiet hours, if they're shorter) a row of 10 dots goes out one by one, one every 18 minutes. Taps and presses while it shows do nothing else.
- When quiet hours end, the unread LEDs come on if anything arrived, and any missed low battery sound plays.
- `/quiettest <minutes>` (admins, not in `/help`) pretends it's quiet hours with that long left, to try it during the day; `/quiettest off` stops it.

## Stage 3: Three devices

Goal: all three devices installed and working, set up by someone who isn't technical.

**3.1 Browser installer.** A web page (GitHub Pages) where someone plugs the device into a computer and clicks one button in Chrome or Edge to install the firmware. No developer tools needed.

**3.2 Setup guide.** Plain language, step by step, with pictures of what they should see.

**3.3 Self-test screen.** The device checks its speaker, mic, SD card, Wi-Fi and Telegram connection and shows a tick or a cross for each.

**3.4 Family setup test.** Before February, the two parents who'll look after the boxes each go through the whole setup using only the guide, without help: first setup, joining their home Wi-Fi through the setup hotspot, adding a second Wi-Fi network, and changing the child's name (`/childname`). Fix whatever trips them up and update the guide. Check early that their routers have a 2.4 GHz network, because the box can't use 5 GHz.
