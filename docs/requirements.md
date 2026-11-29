# Requirements (v1)

> The screen layout, buttons and LED patterns aren't decided yet. Anything here about how things look is a starting point to try on the device once it arrives. The workflows and rules are the part that matters.

## 1. Who uses it

- **Child:** aged 0 to 5. Can't read, so nothing on the device can depend on text. For the youngest, a parent does the pressing.
- **Admin:** a parent who manages the device by messaging its Telegram bot. Each device has one or more admins. The maintainer (Fiona) is an admin on every device. Each admin can choose to get copies of the child's voice notes (the BCC feature, section 11).
- **Contact:** an approved family member. Sends and receives voice notes using the normal Telegram app.
- One person can have both roles. A parent could be an admin and a contact.
- There's no separate monitor role. Only admins can get copies of voice notes, and each chooses their own setting (decided 29 Nov 2026).

## 2. How it fits together

- Each device has its own Telegram bot. One bot, one device, one child.
- There's no server. The device runs the bot: it keeps asking Telegram for new messages, and every reply, command response and auto-reply comes from the device.
- If the device is offline, nothing happens until it reconnects. Telegram only holds undelivered updates for about 24 hours. Anything older is lost (see the offline alert in section 7).
- Every device runs identical firmware. The only things that differ are in the setup file: Wi-Fi, bot token, child's name and first admin. Contacts, other admins and settings are all added through the bot and stored on the device.

## 3. Hardware

- M5Stack Core2 (ESP32 with 8 MB PSRAM) with the base that has 10 RGB LEDs. Built-in mic, speaker, 2-inch touch screen, three touch buttons under the screen and a battery.
- There are two hardware revisions of the Core2 with different power chips. Use the M5Unified library so either works.
- microSD card, 16 GB (the most M5Stack supports for the Core2), formatted FAT32.
- Mostly plugged in. On battery it should manage about an hour of active use.

## 4. The child's experience

### Contacts

- **The contacts list (home screen):** the current contact big in the middle with their photo, and the previous and next contacts smaller either side, half off the screen, so the child can see the list carries on and where swiping goes. Moving along slides the list: the next contact grows into the middle as the current one shrinks to the side (about a quarter of a second). The list wraps round. Move by swiping, tapping a side contact, tapping the arrows, or with the left and right buttons. Tap the middle contact (or the ring, or the middle button) to open them. Nothing plays or records from the list. (Decided on the device in ticket 2.5.)
- **A contact's screen:** laid out like a chat. A bar along the top with a back arrow on the left and their name and small photo on the right. Under it, their voice notes as bubbles: theirs on the left, the child's on the right, newest at the bottom, three at a time. Tap a bubble to play it. The buttons under the screen scroll up (older) and down (newer), either side of record; the arrows can be tapped too. It opens at the oldest unheard message, so nothing unheard is off the screen; after sending, it shows the newest. Tapping the name or photo in the bar opens a pop-up for grown-ups: the time where they are (with the day, if it's a different day there), whether they're asleep or awake and when that changes, how many messages each way are on the box (and how many are waiting to send), and when the last one was. Any tap or button closes it, and does nothing else. Recording and review come back to this screen. Left alone for 2 minutes with nothing playing, it goes back to the list.
- **Unread messages:** on the list, a gentle blue glow behind the photo of every contact with unread messages, whether they're in the middle or at the side, and the LEDs pulse. The middle contact also has a count badge on their photo; side contacts get no badge or dot, just the glow. (Ticket 2.10.) On a contact's screen, a red dot on each unheard bubble, and on the down arrow if there are unheard ones further down.
- **Asleep:** if it's within a contact's sleep hours in their own timezone, their photo is darkened with a small "Zzz" on top of it, following the inside of its bottom left edge, so it's clear of the unread badge (top right). (Ticket 2.10; it used to be outside the circle.) The child can still send to them. It's up to the contact to silence their phone.

### Idle dim

- After a set time with no taps or button presses, the screen dims and shows a holding screen: "[Child]'s voice box" in white on black, and nothing else. The default is 1 minute; admins can set anything from 30 seconds to 10 minutes, in `/settings` (Screen dim) or with `/idledim` (section 12). (Ticket 2.10.)
- The next tap or button press only takes the holding screen away and brightens the screen. It does nothing else, so a toddler's wake-up tap never opens a contact or starts a recording.
- On waking: if a recording is on review (or its delete question), it stays there. Otherwise it goes to the contacts list, on the first contact with unread messages, or, if there are none, the one it was last on.
- The time doesn't count while something is playing or recording; it starts again when that ends.
- A new message brightens the screen (going to the list in the same way) and restarts the time.
- Quiet hours aren't affected: the screen is off then (section 5), and a new message during quiet hours doesn't brighten it.
- How dim it goes is one number in the code (`kDimBrightness` in `lib/app/src/app/screens/Screens.h`), to tune on the device. The normal brightness is 70%.
- A contact's screen still goes back to the list after 2 minutes with nothing pressed or playing, dimmed or not.

### Recording

- Tap to start, tap to stop. Recording also stops at the maximum length (default 360 seconds, admins can change it).
- Clear feedback that it's listening: something moving on screen, and the LEDs react to the child's voice level. This must look different from the unread pulse.
- Recordings under 2 seconds are thrown away without going to review (accidental taps). Tune this on the device.

### Review (after recording)

- Listen back, send, delete. (Re-record was taken out in ticket 2.5: delete, then record again.)
- Delete needs a confirmation that works without reading. It moves the recording to the bin rather than deleting it.
- Send saves the recording to the outbox and goes straight back to the contact's screen. Sending happens in the background.
- Once sent, the child can't delete a message.
- A recording left on review waits there until the child sends or deletes it, however long that is. (Ticket 2.10. It used to go to the bin after 2 minutes.) The screen dims as usual (see "Idle dim" below), and waking it stays on review.

### Listening

- The child plays a message by tapping its bubble on the contact's screen. The screen opens at the oldest unheard message, so none get skipped. (Decided on the device in ticket 2.5; this replaced a play button and a separate history screen.)
- The conversation scrolls back through every message still on the box, sent and received.
- When the child plays a received message to the end, the sender gets a reaction on their message in Telegram (👀). Telegram only allows reactions from a fixed list of emoji; 👀 is on it (confirmed in ticket 1.3).
  - Only the first time a message is heard. If the box is offline, the 👀 waits and goes when it's back. If Telegram turns it down (for example the sender deleted their message), it's dropped. (Ticket 1.7.)

### Sounds and lights

- A chime for every new message, even if the LEDs are already pulsing (except during quiet hours). (Ticket 2.6.)
  - Voice notes that arrive together (found in the same check, about every 2 seconds) get one chime, so a box catching up after being offline doesn't chime ten times.
  - A chime waits while a voice note or the child's own recording is playing, or while recording, then plays once it ends. It never plays over someone talking.
  - None in quiet hours, and none saved up for when they end (the unread LEDs cover that).
  - Played at the alert volume. An alert volume of 0 means no chime.
  - The chime (two notes going up) and the low battery sound (three notes going down) are made in the code, not kept as sound files.
  - The speaker mixes separate channels, each with its own volume: voice notes on one at the voice volume, alert sounds on another at the alert volume. So a chime never changes a voice note's volume. The speaker's main volume is the hearing safety cap and applies to both.
- **Low battery** at 20%, 10% and 5%: a sound plus a distinct LED pattern. Admins also get a Telegram message. (Ticket 1.9.)
  - Each level alerts once. It can alert again once the battery has gone 5% above it, normally by being charged, so a wobbly reading doesn't repeat it. A restart doesn't repeat it either.
  - Nothing is sent while the box is plugged in. A box switched on at 8% gets one alert (for 10%), not two.
  - During quiet hours admins are still told straight away, but the sound and lights wait until quiet hours end.
- **Unplugged:** if the box has been running on battery for 30 minutes (one named value in the code, so it can become an admin setting later), admins get a Telegram message: "[Child]'s box isn't plugged in. It has [n]% battery left." This is so a parent notices before it runs flat, because once it's off it can't tell anyone.
  - Once each time it's unplugged. It can come again only after the box has been plugged back in for at least 5 minutes, so a loose cable doesn't repeat it.
  - Sent at any time of day, including quiet hours (admins only; nothing shows on the box).
- **Switching off:** when the battery reaches 3%, admins get "[Child]'s box is switching off now because its battery is empty. Plug it in and it will pick up messages sent in the last 24 hours." The box then saves what it's doing and switches itself off cleanly.
  - Once per discharge. If the box is offline at the time, the message can't be sent; the offline alert (section 7) covers that when it comes back.
- **Why there's no alert while it's off:** there's no server, so nothing else can notice the box has gone quiet. The unplugged and switching-off messages are the warning beforehand, and the offline alert is the report afterwards.
- **Volume:** the child can change voice note volume on the device, from a Volume item (a speaker) in the contacts list, after the last contact. It has ten bars, minus, done and plus, goes from 10% to 100% in steps of 10, and beeps at the new volume on each press. It's the same setting as an admin's `/volume`, so the latest change from either wins. A change takes effect from the next message played, never partway through one. The alert volume (chimes, low battery) can only be changed by an admin. Nothing else is set on the box: everything else is for grown-ups, in Telegram. The rules are in one place in the code (`lib/app/src/app/audio/Volume.h`), so the box, `/volume`, `/alertvolume` and the `/settings` menu can't disagree. (Ticket 2.6.)
- **Hearing safety:** hard cap on maximum loudness, whatever the settings. Target no more than 80 to 85 dBA at 0.5 m. Check with a sound meter app. (Ticket 2.6.)
  - The cap is the speaker's main volume, which every sound goes through: voice notes, the Volume screen's beep, chimes and the low battery sound. It's put back every time the speaker starts, so nothing can leave it higher.
  - It's one number, `kHearingSafetyCapDb` in `lib/app/src/app/audio/Volume.h`, in decibels below the speaker's full output. It's printed in the box's log at start-up.
  - To measure it: install the hardware check, type `loud` into the serial monitor, and measure 0.5 m from the speaker. It plays 10 seconds of steady hiss in the voice's range, at 100% voice volume, levelled like a voice note, so it's as loud as a voice note can be kept. If it measures too loud, lower the number by the difference and install again.
- **Levelling:** quiet and loud senders are evened out so they sound roughly the same. The same applies to the mic, so the child's voice comes through clearly whether they're close or far away. (Ticket 2.6.)
  - Done as the sound plays (and as it's recorded), not by reading the whole voice note first, which would mean decoding it twice. For the first second of voice it uses the average so far, so it's about right after the first few words.
  - Voice notes: aimed at one loudness, turned up by at most 18 dB (a phone held far away) and down by at most 12 dB. Silence and pauses don't count, so the gaps between words aren't pumped up.
  - The child's recordings: gentler, at most 12 dB up and 6 dB down, so room noise isn't made loud. The LEDs still follow how loudly the child is really talking.
  - A limiter checks each 10 ms before it's played and turns it down if it would go over, so nothing clips.

## 5. Quiet hours (the child's own Do Not Disturb)

- Admins set the hours, e.g. 19:00 to 07:00.
- During quiet hours the screen and LEDs are off and there are no sounds, and a new message doesn't light the screen. Messages still download in the background. (Ticket 2.12.)
- A tap or button press shows the quiet hours screen for about 10 seconds, then it goes dark again (each tap or press starts the 10 seconds again). The screen is dim, like the idle dim (section 4), with a "Zzz" in the same style as a sleeping contact's photo and the time the box works again, e.g. 07:00.
  - In the last 3 hours of quiet hours it also shows a row of 10 dots that go out one by one as the end gets closer, one every 18 minutes. If quiet hours are shorter than 3 hours, the countdown runs the whole time (one dot every tenth of them).
  - Taps and presses while it shows do nothing else: they never open a contact, play anything or start a recording.
- Quiet hours wait for a voice note that's playing, or a recording being made, to finish before the screen goes dark. A recording left on review stays there through quiet hours.
- Admins can try the quiet hours screen during the day with `/quiettest 100` (pretend it's quiet hours, with 100 minutes left) and `/quiettest off`. It's kept in memory only, so restarting the box stops it too. It isn't listed in `/help`.
- Bot commands are still answered straight away. The device keeps checking Telegram at normal speed during quiet hours.
- When quiet hours end, the screen comes back as it does from the idle dim (a recording on review stays there; otherwise the contacts list, on the first contact with unread messages), the unread LEDs come on if anything arrived overnight, and any missed low battery sound plays.

## 6. Setup and status screens

- **Setup file:** on first boot, the device reads `setup.txt` from the SD card (Wi-Fi name and password, bot token, child's name, first admin's Telegram ID). It saves these to its internal memory and then **deletes** the file, so the bot token isn't left on the card. To change them later, put a new `setup.txt` on the card.
  - The first time, the bot token, child's name and admin ID are required. Wi-Fi is optional, because the setup Wi-Fi network can add it instead.
  - A later `setup.txt` only needs the lines being changed. A Wi-Fi network is added to the known list, an admin is added to the admin list, and a new bot token or child's name replaces the old one.
  - `ADMIN_ID` can list several people separated by commas (for example the parent and the maintainer).
  - If the file has a problem (missing or badly formed values), nothing is saved and the file stays on the card to be fixed. The setup problem screen will show this once screens exist.
  - The file is overwritten with blanks before it's deleted, so the token can't be recovered from the card.
- **Wi-Fi:** the device remembers several networks (up to 5, forgetting the oldest), so it can be set up at one house and then work at another. On boot it tries known networks for 30 seconds. If none work, it starts its own setup Wi-Fi network (`VoiceBox-Setup` plus a short code) with a password shown on the screen. A parent connects with their phone, picks their home Wi-Fi and enters the password.
- **Bot check:** once online, the device checks the bot token with Telegram (`getMe`). If it's missing or rejected, the device shows a setup problem screen, the LEDs show amber, and it goes no further.
- **Offline after setup:** stored messages can still be played and new ones recorded. Sent messages wait in the outbox. A small indicator shows it's offline.
- All these screens need to make sense to a parent without needing to read much, and should never scare the child.

## 7. Messages and storage

- **Incoming:** voice notes from approved contacts are downloaded to the SD card. Messages from anyone else are ignored with no reply, unless they've arrived through a valid invite link.
  - A voice note from a contact always goes to the child, even if the contact is partway through `/me`. Their `/me` carries on afterwards.
  - Downloads that fail are tried again later, and voice notes from one contact are stored in the order they were sent. If Telegram won't hand the file over at all, the contact is told "Sorry, your voice note didn't reach [Child]'s box. Please send it again."
  - Telegram won't let bots download anything over 20 MB (many hours of voice). The contact is asked to send a shorter one.
  - Admins who aren't also contacts can't send the child voice notes. They're told "Only [Child]'s contacts can send voice notes to the box."
- **Not a voice note:** if a contact sends text, a photo, a sticker, a video, a round video message, a music file or anything else, the bot replies "[Child] can only receive voice notes." At most once a minute per person, so an album of photos gets one reply, not ten. (Ticket 1.7.)
- **Outgoing:** recordings are MP3 and sent with Telegram's `sendVoice`, including the duration, so they show as normal voice note bubbles.
- **Outbox:** survives power cuts and reboots, sends in order, and retries with longer gaps each time if the network is down.
  - Gaps double from 5 seconds up to 15 minutes, or longer if Telegram asks the box to slow down. The child's recordings are never given up on.
  - Recordings to one contact always arrive in the order the child sent them. A problem sending to one contact doesn't hold up the others.
  - If Telegram says a contact can't be reached (usually because they've blocked or stopped the bot), all admins are told once, and the box keeps trying every hour in case the contact starts the bot again. (Ticket 1.7.)
- **Folders:** everything is stored by contact, with a small index file per contact so the conversation loads without scanning the card. A recording appears in the conversation as soon as the child presses Send, marked as waiting until Telegram has it.
- **Bin:** deleted recordings, and ones left on review, go to a hidden bin, named with the date, time and contact. Anything older than 30 days is permanently removed. Recordings binned before the clock was ever set are kept, because their real age is unknown.
- **Limits:** up to 30 contacts and 10 admins per device.
- **Keeping messages:** messages older than a set number of days (default 60, 0 means keep forever) are removed from the device. They stay in Telegram on family members' phones. (Ticket 1.9.)
  - Messages the child hasn't heard yet, and recordings still waiting to send, are kept however old they are.
  - Like the bin, messages dated before the clock was ever set are kept. The bin and old messages are cleared once the clock is set after start-up, then once an hour.
- **Storage alert:** admins get a message when the card is 80% full, saying how to free space with `/keepmessages`. It's sent once, and only comes again after the card has dropped below 75%. (Ticket 1.9.)
- **Offline alert:** when the device reconnects after more than 24 hours offline, admins get a message such as: "[Child]'s box was offline from Friday 18:00 to Sunday 10:00. Voice notes sent before Saturday 10:00 may not have arrived. Ask family to resend if needed." (Ticket 1.9.)
  - Being switched off counts as offline. The box saves when it was last online every 5 minutes, so the start time can be up to 5 minutes early.
  - Times are in the box's timezone (UTC, and saying so, if it isn't set). If it was offline for more than a week, the dates are included as well as the days.
  - It needs the clock to be set, so it waits until then. There's no alert the very first time the box goes online.

## 8. Time

- The clock is set from the internet. Daylight saving is handled automatically.
- **Device timezone:** during setup, the device guesses its location from its internet connection and asks the admin to confirm with buttons ("Looks like you're in [country]. Is that right? [Yes] [Change]"). Change shows a list of countries, then cities if that country has more than one timezone. Nobody ever types a timezone name.
- **Moving country:** whenever the box joins a different Wi-Fi network from last time, it checks its location again. If the country doesn't match its timezone, it asks the admins with buttons ("Looks like the box is now in [country]. Switch to [country] time? [Yes] [No]"). If they say no, it doesn't ask again for that country. Admins can also change the timezone in `/settings` at any time.
  - Every admin gets the question. The first to answer decides, and everyone's copy changes to say who decided, the same as approvals.
  - If the country has more than one timezone and the location service didn't say which, Yes leads to the city list.
  - It only starts checking once the box's timezone has been set during setup. If the location check fails (offline, service down), it tries again the next time it joins a network.
  - If the box moves again, or goes back to the country it's set to, before anyone answers, the old question is changed to say it no longer applies.
- **Contacts:** each contact has their own timezone and sleep hours, used for the asleep indicator.
- **Overnight hours:** quiet hours and sleep hours can cross midnight (19:00 to 07:00). They start on the minute given and end just before the end time. The same start and end time means there are none, so admins can turn quiet hours off by setting them to 00:00 to 00:00.
- **When the time isn't known:** until the clock has been set from the internet and the box's timezone confirmed, the box is never in quiet hours and nobody shows as asleep. Being awake by mistake is better than going dark by mistake.
- **Where the box is:** the setup guess comes from a free location service that looks up the box's internet address (ipinfo.io, with ipapi.co as a backup). Only the country and timezone are kept; the address and town in the reply are thrown away.
- **Timezone list:** the box carries its own list of countries and timezones, made from the IANA time zone database (see `docs/time.md`). Big countries list one city per set of clock rules (the US has eight, not 29). When a country changes its clocks, the list is updated with new firmware.

## 9. Who can do what

| Role | Can do |
| --- | --- |
| Admin | Everything in /settings, approve new people, run updates, get alerts, choose their own copies of voice notes |
| Contact | Send and receive voice notes, change their own name, timezone, sleep hours and photo |
| Anyone else | Nothing. Ignored completely unless they use a valid invite link (or were a contact until an admin removed them, see below) |

- Every admin action is checked against the admin list before it runs.
- When an admin is added or removed, all admins are told.
- A contact's name or photo change only goes through once an admin approves it. Admins see what it's changing from and to (see section 10). Admins who are also contacts are the exception: their own changes save straight away.
- The last admin can't be removed.

### Talking to the bot

- The bot only talks in one-to-one chats. Group chats and messages from other bots are ignored.
- **Possessive names:** wherever a name is made possessive, on the box or in bot messages (the child's name or a contact's), a name ending in s or S gets just an apostrophe: "Dennis' voice box", not "Dennis's". Other names get 's as usual: "Granny's". The rule is in one helper (`possessive` in `lib/app/src/app/Names.h`), and everything uses it. Examples in this document are written "[Child]'s" for short. (Ticket 2.11.)
- Anyone not on a list gets no reply at all, whatever they send, unless they open a valid invite link. Once they have, they're answered only within their setup conversation until it finishes. The exceptions, all for people who have opened one of the box's own invite links:
  - Someone who stopped their setup with `/cancel` is told to tap their link again, until it runs out.
  - Someone whose setup was forgotten after 7 days is told, once, to ask for a new link. After that they're ignored like anyone else.
  - Someone who has finished setup and is waiting for approval is told so.
  - Someone who taps a link that has already been used by someone else, or has run out, is told to ask for a new one. Made-up links still get no reply.
- One more exception: a contact an admin has removed. If they send the box anything (a voice note, text, a command or an old button), they get "This box isn't taking voice notes from you at the moment." It doesn't say they were removed or by whom. They get it at most once a day; the rest of the time they get no reply. If the clock hasn't been set yet, they get it once and then nothing until it is. The box remembers up to 30 removed contacts (the oldest is forgotten first). If they're invited again and approved as a contact, the box forgets they were removed. If they're turned down, they stay on the removed list. Someone removed as a contact but still an admin is still on the box, so they get the normal admin replies instead.
- `/start` (without an invite code) says hello and lists what that person can do. `/help` lists the commands their roles allow. Someone with several roles sees everything they can do.
- If a known person uses a command their roles don't allow, they get a short reply ("Only admins can use /settings."). An unknown command gets "I don't know /x. Send /help to see what I can do."
- Multi-step conversations (setup, `/me`, menus) carry on after a restart or power cut. Each person has at most one at a time.
- `/cancel` stops the conversation they're in. Sending another command also ends it and runs the new command.
- Buttons from a conversation that has finished pop up "This has finished." and do nothing.
- A conversation left with no reply for 7 days is forgotten. If the clock hasn't been set yet, conversations don't time out. If it was invite setup, the person is told to ask for a new link when they next message (see above).
- If someone loses a role partway through a conversation that needs it (an admin is removed during `/settings`), the conversation is dropped.

## 10. Invite and setup flows

### Adding a contact

1. An admin sends `/addcontact`. The bot replies with an invite link (a `t.me/<bot>?start=<code>` deep link) that works once and expires after 48 hours. It comes as a separate message ("You're invited to send voice notes to [Child]. Tap this link to get started: ...") so the admin can forward it as it is.
2. The admin sends the link to the person however they like.
   - The link belongs to the first person who opens it. Anyone else who taps it afterwards is told it has been used.
   - Someone who stops partway through can tap the same link again to start over, until it runs out.
   - Someone who's already a contact can't use a contact link (the link stays free for the person it was meant for).
   - If the clock hasn't been set yet when the link is made, it doesn't run out by time.
3. The person taps the link. Telegram opens the bot and presses Start for them.
4. The bot takes them through setup, using tap buttons wherever possible:
   - What [child] calls you (e.g. Granny). Typed. Up to 14 characters, which is what fits at full size on the box's screen (tried on the device in ticket 2.5), and not the same as another contact's name.
   - Your country and timezone. The box's own country and other contacts' countries are offered as buttons first, then "Another country" leads to an A to Z list. Typing the country's name also works. Countries with more than one timezone then ask for the nearest city.
   - Your sleep hours (default 9pm to 9am). [Keep these] or [Change], which shows hour buttons for bedtime and then waking time.
   - Your photo: use your Telegram profile picture or send a different one. Photos sent as files are turned down with a prompt to send them as a normal photo. Download the size closest to 320px wide. The photo is required, because the child can't read and tells people apart by their photos. There's no way to skip it.
   - A notice: "[Child]'s parents can hear voice notes to and from you." [I understand]. It's the same whatever the admins have chosen for their copies (section 11), so it doesn't need changing when an admin changes theirs.
5. All admins get "Granny has finished setting up. Approve? [Yes] [No]", sent as the photo they picked, with everything they entered underneath: what [child] calls them, their Telegram name and @username (so admins can check it's the right person), timezone and sleep hours.
   - The first admin to answer decides. Every admin's message then changes to say who approved or turned them down, so nobody answers twice.
   - The photo is downloaded to the box when setup finishes, so admins see the photo the box will show. It's kept apart from the approved contacts' photos until an admin answers. If the download fails, the approval message is sent as text instead, and if they're approved the approving admin is told the person can send a photo again with `/me`.
   - If turned down, the person gets "Sorry, [Child]'s parents didn't approve this." and is treated as a stranger again. Their photo and everything else stored for them is deleted from the box.
   - If nobody answers, see "Reminders and running out" below.
6. Once approved, Granny appears on the device and gets "You're all set. Send [Child] a voice note any time."

Contacts can send `/me` at any time to change their name, timezone, sleep hours or photo. It shows their current details and a button menu.

**Approving name and photo changes:** when a contact changes their name or photo with `/me`, the change doesn't show on the device until an admin approves it.

- All admins get a message showing what it's changing from and to, with buttons. For a name: "Granny wants to change their name from Granny to Nana. Approve? [Yes] [No]". For a photo: the old photo and the new one, labelled before and after, with the same question.
- The first admin to answer decides. The other admins are told what was decided and by whom, and their buttons stop working.
- Until then, the box keeps showing the old name and photo.
- The contact is told the outcome either way: "[Child]'s parents have approved your new name" (or photo), or "[Child]'s parents didn't approve your change." No reason is given. It's family and close friends, so they can ask the parents directly.
- If the contact sends a new change to the same thing before anyone has answered, it replaces the one that's waiting. The admins' messages about the old one change to say it was replaced, and their buttons stop working. A name change and a photo change can wait at the same time, and are answered separately.
- The new name or photo is kept separately until an admin answers: the box keeps showing the old ones. Both photos stay on the card until the decision. If it's approved, the new photo takes the old one's place. If it's turned down, the new photo is deleted and the old name and photo stay.
- `/me` shows a change that's waiting, for example "Name: Granny (Nana is waiting for approval)".
- Changes to timezone or sleep hours still save straight away, with no approval.

**Reminders and running out:** a new contact, a new admin, and a name or photo change, all wait up to 7 days for an answer.

- After 6 days with no answer, every admin gets a reminder ("Reminder: nobody has answered this yet. If nobody does by tomorrow, it runs out.") with the same message, photos and Yes and No buttons. It's sent once.
- After 7 days, every admin's messages about it (the reminder too) change to say nobody answered and it ran out, and their buttons stop working. Anything new is deleted from the box.
- The person is told. A new contact: "[Child]'s parents didn't approve or turn down your request within a week, so it has run out. If you'd still like to send voice notes to [Child], ask the family for a new invite link." They're then a stranger again. A new admin: the same, but "If you'd still like to help look after [Child]'s box, ask the family for a new invite link." An existing contact: "[Child]'s parents didn't approve your new name (or photo), so it hasn't changed. You can try again with /me."
- Nothing runs out until the box's clock has been set. Something sent before then counts from when the clock is first known.
- If the box was off when the reminder was due and comes back after 7 days, it just runs out, without a reminder.

### Admins as contacts

- An admin can also be a contact, so the child can send them voice notes.
- When an admin sends `/addcontact` (or taps "Add a contact" in the Contacts menu), the bot asks: "Add yourself, or invite someone else? [Me] [Someone else]". Me goes straight into the same setup questions a new contact gets, with no invite link. An admin who's already a contact isn't asked, and gets an invite link straight away.
- No approval is needed, and they don't see the notice that parents can hear voice notes (they're a parent). Once they finish, they appear on the box straight away. The other admins are told ("Parent added themselves to [Child]'s box as Mum."), with their photo and no buttons.
- They can use `/me` like any other contact. Their name and photo changes save straight away, with no approval. The other admins are told, with no buttons.

### Adding an admin

- `/addadmin` gives an invite link, then a short setup, then approval by an existing admin. Requests run out like contacts' (see "Reminders and running out" above).
- They're told what admins can do, including choosing to get copies of voice notes, and tap [Join] or [No thanks].
- After Join, they choose which of the child's voice notes they'd like copies of: [Off] [Sent only] [Received only] [All]. There's no default, and nothing is sent to the other admins until they've chosen. Typing instead of tapping gets "Tap one of the buttons above, or send /cancel to stop."
- Their name on the box is their Telegram first name.
- When a new admin is approved, every admin's approval message changes to "[Name] is now an admin, approved by [Admin]." The new admin's welcome message says what they chose for copies, and that `/copies` changes it.
- An existing contact can accept an admin invite and be both.
- There's no `/addmonitor`. Monitor invite links and requests saved by older versions are dropped: a monitor link that someone taps gets no reply, like a made-up link.

### Removing people

- Through `/settings`, with a confirmation. Removing a contact removes them and their messages from the device. Their Telegram chat history isn't affected.
- Removed contacts aren't messaged when they're removed. If they later send the box anything, they're told "This box isn't taking voice notes from you at the moment.", at most once a day (see "Talking to the bot" in section 9).
- Removed admins are told (see section 12), and stop getting copies.

## 11. Copies of voice notes (BCC)

- Only admins can get copies. Each admin chooses their own setting: Off, Sent only (the ones the child sends), Received only (the ones the child receives), or All. (Decided 29 Nov 2026; before then there was a separate monitor role and one setting for the whole box.)
- There's no default. Each admin chooses:
  - New admins choose during invite setup, after Join (section 10).
  - Admins who never went through invite setup (the first admin from the setup file, and admins already on the box from before this change) are asked once in Telegram, as soon as the box is connected: "Admins of [Child]'s box can get copies of [Child]'s voice notes. You won't get any until you choose." with the four choices as buttons. If the message can't be sent (the box is offline), it tries again later. It's asked once, whether or not they answer.
  - Until an admin chooses, they get no copies. "My copies" shows "Not chosen yet", with nothing ticked.
- An admin sets it with `/copies off`, `/copies sent`, `/copies received` or `/copies all`, which changes it for the admin who sends it, or with "My copies" in `/settings`, which shows their own setting with a tick. Nobody can change another admin's setting.
- Each copy is labelled with who it's from and to, e.g. "[Child] to Granny, 14:32".
  - The time is when the voice note was sent, in the box's own timezone. It's left off until the clock is set and the timezone confirmed.
  - An admin who is also the contact in that conversation doesn't get a copy: they already have the voice note. They still get copies of the child's conversations with other contacts, if their setting includes them.
  - Copies wait and retry like everything else if the box is offline. A copy waiting for someone who has since stopped being an admin, or has turned their copies off, isn't sent. (Ticket 1.7.)
- Copies reuse Telegram's stored copy of the audio (`file_id`), so nothing is uploaded twice.
- Contacts are told during setup that the child's parents can hear voice notes to and from them (section 10), whatever the admins have chosen.
- Anything saved by older versions: monitors who weren't admins are dropped, and the old box-wide setting is deleted when the box starts. Admins who were also monitors stay admins, and are asked to choose like any other admin who hasn't. An admin request that was already waiting for approval has no choice saved, so that admin is asked once they're approved.

## 12. Admin settings

Admins send `/settings` to get a menu of buttons. The direct commands also work for anyone who prefers typing: `/contacts`, `/admins`, `/copies` (or `/copies off`, `sent`, `received`, `all`, for the admin who sends it), `/quiethours 19:00 07:00` (or `off`), `/timezone France`, `/volume 70`, `/alertvolume 50`, `/maxrecording 360`, `/idledim 90` (seconds, or for example `/idledim 2 min`), `/keepmessages 60`, `/childname Sam`, `/status` and `/trash getlast`. Sent without a value, each opens that part of the menu. To keep `/help` short, it only lists `/settings`, `/status` and `/trash`; the others are shortcuts for admins who know them.

- Removing anyone asks for confirmation first. When an admin is removed, the other admins and the person removed are told. Removed contacts aren't messaged at the time (a removed contact who gets in touch later is told the box isn't taking their voice notes, see section 9).
- Voice volume can be set from 10% to 100%, so it can't be turned down to silent by mistake. It goes in steps of 10, to match the ten bars on the box: `/volume 75` saves 80% and says so. Alert volume can be anything from 0% to 100%; 0% means no chimes.
- The child's name can be up to 30 characters. (It's only used in bot messages, not on the box's screen, so it doesn't need the 14-character limit contact names have.)

| Setting | What it does | Default |
| --- | --- | --- |
| Contacts | List, add (invite), remove | |
| My copies | Which voice notes this admin gets a copy of: Off, Sent only, Received only or All. Each admin has their own (section 11) | None: each admin chooses |
| Admins | List, add (invite), remove | First admin from setup file |
| Quiet hours | Child's do not disturb hours | 19:00 to 07:00 |
| Timezone | Confirm or change the device's timezone | Guessed at setup |
| Voice volume | Resets the child's playback volume | 70% |
| Alert volume | Chimes and alerts. Child can't change it | 50% |
| Max recording | Longest single voice note (10 to 900 seconds) | 360 seconds |
| Screen dim (`/idledim`) | How long the box's screen waits with no taps or presses before it dims (30 seconds to 10 minutes). See "Idle dim" in section 4 | 1 minute |
| Keep messages | Days before messages are removed from the device (0 to 3650, 0 means forever) | 60 |
| Child's name | Used in bot messages | From setup file |
| Swipes | On or off. Off means the screens work by buttons and taps only, for a child who finds swiping hard. Everything a swipe does must also be possible without one. (`/swipes on` or `off`) | On |
| Status (`/status`) | Battery and charging, Wi-Fi strength, storage used (MB and %), firmware version, messages waiting to send | |
| Last deleted (`/trash getlast`) | Sends the admin the most recent recording from the bin | |
| Update (`/update`, or the Update button) | See section 13 | |

## 13. Software updates

- New firmware is published as a GitHub Release on this repo. The device only ever checks that one location, which is built into the firmware. It never installs from a link someone sends it.
- Once a day, at 6pm in the box's time zone, the device checks for a new version. If the box is off or offline at 6pm it checks later that evening, but not after 10pm. If there is one, admins get a message: "Version 1.3 is available. Send /update to install."
- `/update`: the bot replies "Version 1.3 is available: [short note on what's new]. Install? [Yes] [No]", or "Already up to date".
- On Yes, it downloads over HTTPS, checks the file is intact (checksum), installs, restarts and reports "Updated to 1.3".
- **Rollback:** a new version only counts as good once it has started properly and reached Telegram. If it keeps crashing or restarting first (more than 3 starts), or it has Wi-Fi for 5 minutes in total without reaching Telegram, the device goes back to the previous version by itself. It never goes back just because there's no Wi-Fi: time offline doesn't count, so it waits until it's online to decide. Afterwards every admin is told: "The update to version 1.3 didn't work (it kept restarting), so the box went back to version 1.2 by itself. Everything else is as it was. Version 1.3 won't be offered again; a newer version will be, when there is one." `/update` then says that version didn't work on this box, rather than offering it. (Ticket 2.7; how it works is in `docs/updates.md`.)
- Each family's admins update their own devices. The maintainer, as an admin on all devices, can also update any of them.
- **How it works (ticket 1.10):** each release carries the firmware and a small `firmware.json` (version, note on what's new, size and SHA-256 checksum). Releases are published from the Actions tab, by hand, after bumping the version in `lib/app/src/app/Version.h`. Each new version is announced to admins once, not every day. `/update` and the Update button don't count as the day's 6pm check, but the 6pm check won't announce a version an admin has already been offered. The note on what's new is cut to 300 characters. After an update, the admin who said yes gets "Updated to 1.3" and the other admins are told who updated it. `/update` isn't listed in `/help`; it's in the `/settings` menu as the Update button, and the daily message tells admins about it. Details, and how to try it on the laptop, are in `docs/updates.md`.

## 14. Technical approach

- PlatformIO, Arduino framework, C++.
- **Two builds from the same code:** the device build, and a desktop build that runs on a laptop. All hardware is reached through small interfaces (audio, screen, SD card, internal memory, network, clock, LEDs, power, buttons and touch, logging), so all the logic can be run and tested on a laptop.
- **The desktop build is a working box:** it talks to real Telegram, uses a folder as its SD card, shows the screen in a 320×240 window, and uses the laptop's mic and speakers. The window, keyboard, mouse and sound use SDL2; ffmpeg reads voice notes and writes MP3 recordings. Neither is used on the device.
- **Libraries:** M5Unified, ArduinoJson, Shine for MP3 recording (kept in `lib/shine`), libopus (arduino-libopus) for incoming voice notes, and minimp3 (kept in `lib/minimp3`) for playing the box's own recordings back. LVGL still to be decided in ticket 2.5. Confirmed on the device in ticket 2.2: voice notes are decoded at 24 kHz, recordings are 16 kHz mono MP3 at 32 kbit/s.
- **Memory:** secure connections (TLS) keep their buffers in PSRAM, not the ESP32's internal memory, which is too small for two connections alongside the screens and sound.
- **Telegram client:** a small client of our own (`lib/telegram`) built on the network interface, not UniversalTelegramBot, so it runs and is tested on the desktop build. Decided in ticket 1.3; reasons in `docs/telegram.md`.
- **Performance:** audio runs on one processor core, and screen and network on the other. The screen and SD card share an SPI bus, so access must be locked. Audio is buffered in PSRAM and written to the card in chunks. Screen and LED updates are limited to 15 to 20 per second while recording.
- **Telegram:** long polling (`getUpdates`, 25 second timeout) with the connection kept open. Sending (the outbox, downloads, 👀 reactions, copies for admins and notices) uses a second connection of its own, so it never waits behind the long poll. Work waiting to be done is kept on the SD card (`/outbox` and `/jobs`), so it survives a restart. (Ticket 1.7.) The box saves how far through Telegram's messages it has got after handling each one, so nothing is handled twice after a restart. If the box restarts twice while handling the same message, that message is skipped, so one bad message can't keep restarting it. A new bot token starts again from that bot's first message.
- **Storage:** settings, secrets and people lists in the ESP32's internal memory (NVS). Messages, photos and indexes on the SD card. The layout is described at the top of `lib/app/src/app/storage/Paths.h`.

## 15. Risks to prove early

1. **Playing Telegram voice notes (Opus) smoothly on the Core2.** This is the biggest technical risk. Test it first when the device arrives. If it can't be done well, the plan needs rethinking.
2. Recording MP3 while the screen updates and files are written to the card, without glitches.
3. Battery life on battery.
4. Measured loudness against the hearing safety cap. (Ticket 2.6 adds the test sound for measuring it.)
