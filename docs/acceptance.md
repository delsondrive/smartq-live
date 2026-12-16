# Smart Q Live acceptance checklist, stages 1 to 4

This is for you, on the laptop you play shows from, with your real audio interface. Tick each line. Each line is one thing to do and what should happen. If something sounds, looks or feels wrong, write it down with the screen's name, what you did and what you saw. A note like "Setlists page, dragged song 3 above song 1, the list jumped back" is exactly what is needed.

Use the Release build (`build\SmartQLive_artefacts\Release\Smart Q Live.exe`). Use a real song of yours with real stems, not only the demo band. Use headphones or in-ears you trust.

Every section here is needed. Stage 1 (sections 1 to 10), stage 2 (sections 11 to 17), stage 3 (sections 18 to 25) and stage 4 (sections 26 to 30, with the title bar in 31) are each accepted when every line in their sections is ticked, or when what is left is written down.

Lines that need your ears are marked **(by ear)**. Lines that need a second computer are marked **(two computers)**. Stage 2 needs at least one MIDI pedalboard (or other MIDI gear that changes patch on a program change) on a USB MIDI port, and one MIDI footswitch. Stage 3 needs a real song of yours with markers for its sections in its MIDI file. Stage 4 needs a phone or two on the same Wi-Fi as the laptop (an iPhone with Safari and an Android phone with Chrome, if you have both).

## What Smart Q Live is at this stage

Smart Q Live plays your backing tracks for a show. It keeps your songs and setlists in a band folder, a normal folder that is best kept in OneDrive. It makes its own click. It has one mix for each output of your audio interface, so each person can have their own mix in their own in-ears. It changes your pedalboards' patches at set points in each song, and can send them MIDI clock. It knows each song's sections, and in Show mode you can choose the next section, loop one, or go on to the next song early; a spoken cue in the in-ears says which section comes next. Songs can follow one another with a gap, a crossfade or no gap at all, and a part or the click can be faded or muted over a section. A level check works out each output's loudest moment in every song without playing it, and says so before the show if one would clip. A phone on the same Wi-Fi can follow the show or run it. In Show mode you run it from the keyboard or from MIDI footswitches.

These are the screens:

- **Song editor**: one song, with its arrangements, its tempo, its count-in, its sections, its cues, a lane of pedal changes for each MIDI device, and its parts with their automation (parts can be added, replaced and removed there). Its mixer, under the tracks, holds the song's levels.
- **Outputs**: the mix of one output, the same in every song.
- **Setlists**: the running order of a show.
- **Setup**: your audio interface, your outputs and your roles on its **Audio & routing** page; your MIDI devices and what each action is triggered by on its **MIDI & controls** page; the section types and their spoken cues on its **Cue voice** page; the phone remote on its **Remote** page.
- **Snapshots**: the button at the top in Edit mode. A copy of every song, setlist and setting, to go back to; it lists what has changed since each one.
- **Show mode**: the same screens, locked, with only the faders live. **Tab** switches to the stage view, made for the drum throne.

The **EDIT** and **SHOW** switch at the top changes between Edit mode and Show mode.

Not built yet, so do not look for them: the pad, timecode output and the backup laptop.

## 1. Starting up

- [ ] Start `Smart Q Live.exe` for the first time. The welcome page says **Open your band folder to get started.**
- [ ] Click **Try the demo band**. The demo band opens with songs in it. A **Smart Q Live demo** folder is now in your Documents.
- [ ] Close the app and start it again. It opens straight into the band folder it had last time.
- [ ] Click **Open another folder…** and choose a folder that is not a band folder. The app says **That folder isn't a band folder. Choose the folder that has band.json in it.** Nothing is changed.
- [ ] Click **Start a new band folder…**. It asks **What is the band called?** and **Where should the band folder go?**
- [ ] Put the new band folder inside your OneDrive folder. It is made and it opens. OneDrive starts to sync it.
- [ ] The first time a band folder is opened on this computer, one page says **This band folder hasn't been used on** this computer **before. Tell it what's plugged in here.** Click **Set up this computer**. The **Audio & routing** page shows.
- [ ] Under **AUDIO INTERFACE**, choose your real interface. Its **SAMPLE RATE** and **BUFFER** show. On the Routing page the interface shows as **Connected · N outputs**, with N the number of outputs it has.
- [ ] Choose the **BUFFER** you play with. It changes with no crash.
- [ ] Change the driver (for example **ASIO**, then back). The list of interfaces changes with it and nothing breaks.
- [ ] Turn on **Test tone**. Hover over it for its tip: **While it is on, click an output's name to hear a tone there.**
- [ ] Click each output's name in turn. A tone plays on that output and no other, on the right socket of your interface. Write down any output that plays on the wrong one.
- [ ] Turn **Test tone** off. The tone stops at once.
- [ ] Click **Done**. You are back where you came from.
- [ ] Quit the app and start it again. It remembers your interface, your sample rate and your buffer.
- [ ] Start it with the interface unplugged. It opens and does not crash, and the red **Audio lost** pill shows at the top, next to **Undo**. Click **SHOW**: the check says **Choose one in Setup, or plug yours in.** and the check blocks the show. Click **Back to Edit**.
- [ ] Start the app with the interface unplugged, then plug it in. It is found within a few seconds (the red pill goes) and nothing plays by itself. Do it again in Show mode (quit during a show, unplug, start again): the red banner shows, and goes once the interface is found.

## 2. Adding a song

Have a real song's stems in a folder: one audio file for each part, and a click file. Give a few of the files odd names that the app cannot guess.

- [ ] Click **+ New song**. A window opens with the page dimmed behind it. It says **Drop the song's files here, or** (a link to choose files).
- [ ] Drag the folder of stems in from Explorer. Every audio file shows as a part, with a role beside it.
- [ ] The roles were guessed from the file names. Check that the guesses are right.
- [ ] A role the app is not sure of shows in amber, with **Choose a role…**. A file with no role at all is in amber too, and the window says how many **files need a role**.
- [ ] While any role is missing, you cannot create the song. Choose the roles, and you can.
- [ ] The dimmed background stays over the page the whole time the window is open. It does not flicker or go away.
- [ ] Drop more files on the window. They are added to the list.
- [ ] Choose **Leave out** on the click file. The song uses the app's own click instead (**The app makes its own click**).
- [ ] Drop a file that is not audio (a text file, say). It is added as a row that says **This file couldn't be read as audio.** It needs no role, and **Create song** still works if the rest is fine.
- [ ] Type a **Song title** and click **Create song**. The song is made and shows in the song list.
- [ ] Open the band folder in Explorer. The song has its own folder, with its audio inside, converted. Every part you kept is there. The click file you left out is not.
- [ ] Open **+ New song** again. Drop one folder of stems, then use the **choose files** link to add one more file. It shows as one more row in the list.
- [ ] Drop a folder of stems on the Setlists page itself, not on the window. The same window opens with those files. (Dropped on a song's tracks in the Song editor, files are added to that song instead: see section 34.)

## 3. The Song editor

- [ ] Choose your real song. Its parts show with their names and colours. Its length shows under **LENGTH**.
- [ ] Type a tempo in the **BPM** box, for example 128. The bars move to the new tempo, and the BPM chip under the title shows it.
- [ ] Click **Tap** in time with the song, eight times or more. The tempo is set to what you tapped, and it is near the song's real tempo.
- [ ] Set **Bar 1 starts at** so that bar 1 is on the song's first downbeat. You can use **Set to the cursor** with the cursor on the downbeat. The bar numbers match the music.
- [ ] Change the time signature (for example 4/4 to 6/8 and back). The bar lines change with it.
- [ ] Try each choice under **Subdivision** (**None**, **8ths**, **Triplets**, **16ths**). **Triplets** ticks in threes.
- [ ] Choose each **Click** sound (**Wood block**, **Beep** and **Rim**). Each sounds different. **Accent the first beat** changes the first tick of each bar.
- [ ] Set **COUNT-IN** to 1 bar, then 2 bars, then none. The chip under the title reads **Count-in 1 bar**, then the new count, then **Count-in none**.
- [ ] Put the cursor in the middle of the song and press Space. It plays from the cursor, with the count-in first. Press Space again. It stops.
- [ ] **(by ear)** Play the song from the top. For the first minute the click is in time with the drums.
- [ ] **(by ear)** Play the song to the end, and listen at the last bar. The click is still exactly in time with the stems. If it has drifted, write down the tempo and how far it drifted, and whether the song has a tempo change.
- [ ] **(by ear)** Let the song play to the very end. It ends cleanly, with no click or cut-off.
- [ ] On the Song editor page, click the song's title. A window opens (**Rename the song**). Rename it. The new name shows. Click **Undo**. The old name comes back.
- [ ] Press **Ctrl+Z**. The last change is undone. Press **Ctrl+Y**: it comes back. **Ctrl+Shift+Z** brings it back too. These keys work on every Edit page (Setlists, Song editor, Outputs, Setup), and do nothing in Show mode. Hold the mouse over **Undo**: the tip says **Ctrl+Z undo · Ctrl+Y redo**.
- [ ] Right-click a song in the list on the Setlists page. The menu has **Open in the Song editor** and **Remove from the band…**.
- [ ] Right-click a part. The menu has **Rename…** and the choice of its role. Rename the part (the window is called **Rename the part**). The new name shows in the mixer under the tracks too.
- [ ] Rename one of a song's audio files in Explorer, so it goes missing. The Song editor says **The audio file is missing**, and the Setlists page says **1 file missing**. Rename it back. It works again.

## 4. Setlists

- [ ] Go to the **Setlists** page. Click **+ New setlist**. It asks **What is the setlist called?** Make one called "Club".
- [ ] Make a second setlist from the same songs, called "Festival". A song can be in both.
- [ ] A new setlist is empty. Drag songs in from the list on the right (**ALL SONGS**). Each lands where you drop it, including in the middle of the running order.
- [ ] Drag the rows of the running order to reorder them. A line shows where the row would land, and it lands there.
- [ ] Drop a folder of audio files on the Setlists page. The New song window opens with those files. Create the song. It shows in the song list.
- [ ] Drop a single audio file on the Setlists page. The New song window opens with that one file, as a one-part song.
- [ ] Right-click a song in the running order. A menu has **Remove from the setlist**. Right-click a setlist on the left. A menu has **Rename…** and **Remove**. **Remove** is greyed out when it is the only setlist. Try each one.
- [ ] Rename a setlist (the window is called **Rename the setlist**). Remove one. Click **Undo**. It comes back, with its songs.
- [ ] Remove a song from the band (**Remove from the band…**). The window says it comes out of every setlist and its folder goes to the band folder's trash, and that **Undo brings it back.** Cancel. Nothing changes. Do it, then click **Undo**. The song and its place in the setlists come back.
- [ ] Use **Add this song to** on a song in the list. It is added to the setlist you choose.
- [ ] With **Carry on (continuous)**, click **Gap…** on a song. It asks **How many seconds before the next song starts?** Type 4. The line says **Gap 4 s**. Type 70. It says **A gap is 0 to 60 seconds.**
- [ ] Use the switch **After each song**: **Carry on (continuous)** or **Stop (song by song)**. With song by song, every row says **Stop**.
- [ ] With **Carry on (continuous)**, each row gets a choice of **Stop**, **Gap…** or **Seamless**. Set the first song to stop, the second to a gap and the third to seamless. Each row says what happens after it (for example **Gap 4 s**).
- [ ] The number of songs and the length of the set show, and they are right.

## 5. Routing and mixes

- [ ] Open **Routing** on the Setup page. Each output is a column and each role is a row. The corner says **ROLE ↓   OUTPUT MIX →**.
- [ ] Your rig has an in-ear output for each band member, labelled **In-ears**, and one for the PA.
- [ ] Click **+ Add an output**. A new output shows. Rename it (**Rename the output**) and give it a label.
- [ ] Click **+ Add a role** and add "Percussion". **Rename the role** works.
- [ ] Each cell is a checkbox. Tick one to send a role to an output: it goes at 0 dB. Untick it: the output no longer gets that role. There is no level in the grid and no **Overall level** row: levels are set on the **Outputs** tab.
- [ ] Tick the click for the drummer's output, then raise it 3 dB on the **Outputs** tab. Back in Setup, the box is still ticked, and the click is still 3 dB up.
- [ ] Try to tick the click for a PA output. It is refused. The box is only a faint outline, and the page says **Click can only go to in-ear outputs.**
- [ ] Change an in-ear output that has the click to the label **PA**. The click goes from it, and the page tells you. Click **Undo**. The label and the click come back.
- [ ] Choose **One output per role**. It asks **One output per role?** and says **This replaces the outputs of** the rig. It says what it will make: one in-ear output for each role, stereo for each part, then mono for the click. Cancel. Nothing changes.
- [ ] Do it. The outputs and roles are as it said. Click **Undo**. The old routing comes back.
- [ ] If your interface has too few outputs, the page says **One output per role needs** more outputs, and does not do it.
- [ ] Click **Duplicate rig**. Open the **⋯** menu and try **New rig…**, **Rename…** and **Remove**. Make a second rig, for example "Rehearsal room". Renaming works (the window is called **Rename the rig**).
- [ ] Open the same band folder with each rig. The songs and setlists are the same. Only the outputs differ.
- [ ] **(by ear)** Put your in-ears on the drummer's output and play a song. You hear the click and the parts sent to it. Another output has its own mix, not yours.
- [ ] **(by ear)** On the PA output you hear every backing part and no click.

## 6. The mixer

- [ ] Open a song in the **Song editor**. The mixer under the tracks says **MIXER · THIS SONG**: these are the song's levels, for everyone.
- [ ] Play the song and move a fader. You hear the change as you move it.
- [ ] **(by ear)** Drag a fader up and down quickly during playback. There is no click, no pop and no zipper noise. The level follows your hand smoothly.
- [ ] **(by ear)** Mute a part and unmute it. There is no click.
- [ ] Click a fader's number and type a level, for example -6 or +3. A wrong value shows **Type a level in dB, like -6 or +3.** A good value is used.
- [ ] Go to the **Outputs** tab. It shows the rig's first output; **Levels for** switches to another, for example the drummer's. The line beside it says the output's label, its channels and **This mix is the same in every song.**, and the faders are that output's mix. There is no panel on the right: the strips take the width.
- [ ] Raise the click on that output. Play another song. The click is still louder on that output there.
- [ ] A part that is too quiet in one song: fix it in that song's mixer in the Song editor. It is fixed in that song only.
- [ ] Remove every output in Setup, then open **Outputs**: it says **No outputs yet. Add one in Setup.** Undo brings the outputs back.

## 7. A show

- [ ] Choose a setlist and click **SHOW**. The check **Ready for the show?** opens, with the setlist and rig on the right.
- [ ] With the interface plugged in and every audio file on this laptop, every line is ticked and **Go to Show mode** works.
- [ ] Click **Back to Edit**. You are back in Edit mode.
- [ ] Unplug the interface and click **SHOW**. The check shows **✕** for the interface and says **Choose one in Setup, or plug yours in.** **Go to Show mode** cannot be pressed.
- [ ] Plug the interface in again. The check is fine and you can go on.
- [ ] Run the laptop on battery. The check shows **Running on battery** with **!** and says **Plug the laptop in.** You can still go on, because it is your call.
- [ ] Put a song file in the folder that OneDrive has not downloaded ("free up space"). The check says **OneDrive hasn't downloaded** it and offers **Download now**. Click it. The file comes.
- [ ] Go to Show mode. The window fills the screen and the title bar is gone. Leave Show mode. The normal title bar comes back. Do it several times. It is never stuck either way.
- [ ] Go in and out of Show mode several times. The amber **Keyboard elsewhere** pill at the top does not flash and does not stay on, and no amber banner shows.
- [ ] Choose a song. It does not play by itself. The main view says **Press Space to start**.
- [ ] Press Space. The song starts and says **NOW PLAYING**. On the right it says **NEXT SONG · ✓ READY** when the next song is loaded. After the song stops, the next one shows as **UP NEXT**.
- [ ] While it plays, tap Space once, quickly. The song does not stop.
- [ ] Hold Space. The ▶ ring in the main view fills up, and after 1 second the song stops. If you let go before that, it keeps playing. In the stage view it says **Keep holding to stop** while you hold. (Hover over the play button for its tip, **Hold to stop**.)
- [ ] Press Esc once. Nothing stops. Press Esc twice within a second. The song stops. Press Esc twice with a long pause between. Nothing stops.
- [ ] With the song stopped, press ← and →. The song that Space will start changes. Press Space. That song starts.
- [ ] Press Tab. The stage view shows. Sit at the drum throne and look at it from there. Everything you need is big enough to read. Press Tab again. The main view comes back.
- [ ] After a song set to **Stop**, the screen says **Press Space to start**. Nothing starts by itself.
- [ ] After a song with a gap, the next song starts after the gap. After a seamless song, it carries on with no gap.
- [ ] **(by ear)** On a seamless pair, listen across the join. There is no gap and no click, and the click does not jump.
- [ ] A song that is still loading shows **LOADING** and a percentage, and **Space will work as soon as this says Ready.** Press Space meanwhile. Nothing starts. When it says Ready, Space works.
- [ ] Choose a song that cannot play (its audio is missing). It shows **CAN'T PLAY** and **<song> can't be played** with the reason. Space does nothing. The arrows do not skip it.
- [ ] Play a whole setlist song by song, pressing Space for each. It ends at **END OF THE SET**, and the last song says **That was the last song.**
- [ ] Play a whole setlist continuously. It goes from song to song by itself and ends at **END OF THE SET**.
- [ ] In Show mode, open the mixer's **Levels for** choice. While the menu is open, press Space. Write down whether the show still gets the Space.
- [ ] In Show mode everything is locked except the faders. Try the other buttons. They do nothing.
- [ ] Click **EDIT** while a song plays. It says **Stop the song before leaving Show mode.** and you stay.
- [ ] Stop the song and click **EDIT**. It asks **Leave Show mode?** with **Leave** and **Stay in Show**. **Stay in Show** keeps you there.

## 8. Tonight's levels

Show mode never changes the band folder. A fader you move in a show is for tonight only.

- [ ] In Show mode, open the Mixer. It says **LEVELS ARE LIVE · AMBER = CHANGED TONIGHT**.
- [ ] Change the click's level. The fader and its number turn amber.
- [ ] Look at the band folder on disk. The click's level there is still the old one.
- [ ] Leave Show mode. It asks **Keep tonight's level changes?** and says **1 level was changed during the show.** Click **Keep them**. The new level is saved in the band folder and is no longer amber.
- [ ] Do it again, changing two levels. It says **2 levels were changed during the show.** Click **Drop them**. The levels go back to the band folder's, and the amber goes.
- [ ] Change two levels, leave Show mode and click **Keep them**. Click **Undo**. Both levels go back together in one step, and they are not amber again.
- [ ] Change a level, then close the app with the song stopped and start it again. In Edit mode the question about tonight's changes is still there. Answer it.
- [ ] Change nothing and leave Show mode. It does not ask.

## 9. Things going wrong

Do each of these on purpose, to see that the app does the safe thing.

**The audio interface**

- [ ] Play a song in Show mode. Unplug the interface during the song. The song stops. A red banner shows **⚠ Audio interface disconnected** and **Paused at bar** and the bar, then **Waiting for it to come back.**
- [ ] The box **WHEN IT COMES BACK** shows too. It says **Space restarts the song from the top · ← → choose another song.** and **Nothing starts by itself.**
- [ ] Plug the interface back in at the same sample rate. The banner goes. Nothing plays by itself. Press Space. The song plays from the top.
- [ ] Unplug the interface between songs, with nothing playing. The red banner says **No song was playing. Waiting for it to come back.** Plug it back in. The banner goes and nothing starts.
- [ ] Press Space right before you unplug the interface. When it comes back, nothing plays by itself. The red banner and the **WHEN IT COMES BACK** box show in Show mode.
- [ ] Change the sample rate or the buffer size in the interface's own control panel, with a song loaded. The app copes. If it cannot use the new setting, it tells you and does not crash. After it comes back, songs play at the right speed and pitch. **(by ear)**
- [ ] Unplug the interface and plug it back in at a different sample rate. Songs play at the right speed and pitch. **(by ear)**
- [ ] Unplug the interface and leave it out, so Windows moves to its default device (the laptop's speakers). The app does not play through that device. It stays on the red banner, and nothing plays until your interface is back.
- [ ] In Edit mode, unplug the interface during a song. There is no banner. The song stops, and the red **Audio lost** pill shows at the top, next to **Undo**. Plug it back in: the pill goes, and nothing plays by itself.

**The window and the keyboard**

- [ ] In Show mode, during a song, click another window (your browser, say). The song keeps playing. The pill at the top turns amber (**Keyboard elsewhere**), and an amber banner may show: **⌨ The keyboard isn't reaching Smart Q Live. Another window has it. Click anywhere here to take it back. The song keeps playing; pedals and phones still work.** Click the banner or anywhere in the app. The banner and the pill go, and Space works again.
- [ ] Close the app during a song with its close button. It says **Stop the song before closing Smart Q Live.** and the song keeps playing.
- [ ] Press Alt+F4 during a song. It refuses in the same way.
- [ ] Restart Windows during a song. The app says **Stop the song before closing Smart Q Live.** and the song keeps playing. Windows may show its own screen saying an app is preventing the restart. Cancel the restart.
- [ ] Stop the song and close the app. Start it again. It opens into the same band folder, with no message about a bad shutdown.

**The band folder**

- [ ] Open a band folder where OneDrive has not downloaded some song audio. The Setlists page warns **N files still in the cloud**. Let OneDrive download them (there is no download button in Edit mode). The songs play. In the pre-show check, the same files show **OneDrive hasn't downloaded** them, with **Download now**.
- [ ] Open a song whose audio file is missing. The app says **The audio file is missing** and does not crash.
- [ ] Put a damaged audio file in a song. The app says **The audio file couldn't be read** and does not crash.

**Two computers (two computers)**

- [ ] Open the same band folder on two computers, both on OneDrive. On the second, change a song (rename it, change its tempo). Wait for OneDrive to sync.
- [ ] On the first, a banner says **<song title> changed on another computer.** with **Load the changes** and **Keep mine**. Click **Load the changes**. The change shows.
- [ ] Change the same song on both computers before either has synced. On the first, the Song editor says **Waiting for your answer** where it normally says **Saved ✓**, and the same banner is offered.
- [ ] Click **Load the changes**. The other computer's version comes in and your own edit is dropped. Do it again, and click **Keep mine** this time. Your version is written over theirs.
- [ ] If a **Check files** pill shows at the top, click it. Each conflict is titled **<song> was changed on two computers**, with two files, each with a time and **Keep this one**. Keep one. The other goes to the band folder's `trash` folder.
- [ ] Change the same song on both computers again. Close the app on the first computer while the question is still open. It keeps its edit as a conflict copy (a file named with the song and this computer's name). Start it again. The **Check files** pill shows, and offers the conflict copy. Settle it.

## 10. The look

Make a picture of every screen with `"Smart Q Live.exe" --screenshots <folder>`. It prints the folder when it has finished. If it prints a problem instead, write it down (it also ends with exit code 1). Put each picture next to the same screen in `docs/mockups/smart-q-live-mockups.html`.

- [ ] The welcome page and the new-computer page look like their mockups.
- [ ] The Song editor, the new song window, Setlists, Outputs, Routing and Setup look like their mockups.
- [ ] The Show mode screens (the main view, the stage view and the loading song) and the red and amber banners look like their mockups.
- [ ] The pictures of stage 2 look like their mockups: the main view's pedal lanes (screen 1), the stage view between songs (screen 3), the new song window with a MIDI file (screen 8), the Song editor with its pedal lanes and a change selected (screen 9), **MIDI & controls** (screen 12) and **Snapshots** (screen 15). In these pictures the pedalboards are on made-up ports called **USB MIDI Port A** and **USB MIDI Port B**.
- [ ] Open the app at its smallest window (1100 × 680). Nothing is cut off on any screen. The Setup page keeps its row on one line.
- [ ] Open it at 1280 × 760 and at 1920 × 1080. Everything fits, with nothing cut off and nothing tiny.
- [ ] Look at each screen from stage distance. Write down any text too small or too dim to read in low light.
- [ ] Write down anything that looks off, with the screen's name, the window size and what is wrong.

## 11. MIDI devices

Plug your pedalboard into the laptop by USB (or through a USB MIDI interface) before you start.

- [ ] Delete or rename the **Smart Q Live demo** folder in your Documents, then click **Try the demo band** on the welcome page. On Setup's **MIDI & controls** page, **MIDI DEVICES** lists **Guitar 1** and **Guitar 2**, and each demo song has their changes in the Song editor. **Undo** cannot take them away.
- [ ] Open your own band folder. Go to **Setup** and click **MIDI & controls**. Click **+ Add a device**. It asks **Add a device**. Type the pedalboard's name and click **Add**. A row shows with the name, a colour bar, **Choose a port…** in amber under **PORT**, and **No port** under **STATUS**.
- [ ] Under **PORT**, choose the pedalboard's port. **STATUS** says **● Connected**.
- [ ] Under **CH**, choose the channel the pedalboard listens on.
- [ ] Hover over **Test**: the tip says **Sends** the device's **first patch**. Click **Test**. The pedal changes to its first patch.
- [ ] Under **PATCHES**, click **Name them**. A window **Patches ·** and the device's name opens, with **Paste a list, or type one patch per line.** Paste the patch list from the pedal's editor (one patch per line, like **12 Crunch**) and click **Save**. The button now says how many are named (**24 named**, say).
- [ ] Open the list again and type a line with no name after its number. It says **Line** and its number **needs a name after its program number, like “12 Crunch”.** and nothing is saved.
- [ ] Right-click the device's name. The menu has **Rename…**, **Colour** and **Remove**. Rename it (the window is called **Rename the device**) and pick another colour. Its lane in the Song editor takes the new name and colour.
- [ ] Unplug the pedal's USB. **STATUS** says **● Not found**, and **Test** is greyed out, with the tip that the device **isn't connected**. Plug it back in.

## 12. Pedal changes

- [ ] Open a song in the Song editor. Under **Tempo** there is a lane for each MIDI device, with its colour dot and name.
- [ ] Choose **Draw** and click on the pedalboard's lane at bar 1. A change appears with the device's first patch. Choose **Select**, and double-click the lane at a later bar. Another change appears.
- [ ] Click a change. On the right, **SELECTED ·** the device's name **CHANGE** shows its place (**At**, **Bar** and **beat**), its **Patch** (like **12 · Crunch**) and its **Label**. Choose another patch. The change's chip shows the new name.
- [ ] Drag a change to another bar. Hold **Ctrl** while you drag another: a copy is made and the first stays. Press **Delete** with a change selected. It goes. **Undo** brings it back.
- [ ] Under **ALSO SEND**, click **+ Add a message** and add a control change for the pedal's volume, say. It is listed with its channel.
- [ ] Click **▶ Send now**. The pedal changes to that change's patch at once.
- [ ] Put changes at several bars. Put the cursor in the middle of the song and press Space. The pedal is put on the patch it should have at the cursor before the song plays, then follows each change as it comes. Press Space to stop.
- [ ] Put a change on bar 1 of a song with a count-in. Start the song in Show mode. The pedal changes when you press Space, before the count-in, not on bar 1.
- [ ] **(by ear)** Play a song with a change on a downbeat where the sound must switch. Listen to where the switch lands. If it is late, drag the device's **TIMING** to the left (or down), towards **early**, a few milliseconds at a time (a double-click sets **on time**), until the change lands on the beat. Write down the value that works for each pedal (for example **20 ms early**). The lane in the Song editor shows it under the device's name.
- [ ] **(by ear)** Then check MIDI timing with the app minimised: start a song in Show mode, minimise the app, and listen to the changes. They must still land on the beat (Windows 11 can slow timers for a minimised app). Write down any that land late.

## 13. MIDI clock

- [ ] Set a delay on the pedalboard to follow MIDI clock (tempo-synced). On **MIDI & controls**, turn on the device's **CLOCK**. Its lane in the Song editor says **clock on**.
- [ ] **(by ear)** Play a song with a tempo change (a song made from a MIDI file with one, as in section 14). The delay's repeats follow the song's tempo, and follow it again after the change.
- [ ] Stop the song. The clock stops with it (a tempo light on the pedal stops blinking): it only runs while a song plays.
- [ ] Leave **START/STOP** off and play a song: a looper or drum machine on that device does not start by itself. Turn **START/STOP** on and play again: it starts with the song and stops when the song stops.

## 14. From a MIDI file

- [ ] In your DAW, export the song's MIDI file with a tempo change, markers for its sections, and a track of program changes for a pedalboard (name the track after the device, for example "Gtr 1 FX").
- [ ] Click **+ New song** and drop the stems and the MIDI file together. The window says **Drop more files here, or browse. WAV, AIFF or FLAC, plus one MIDI file.** On the right, **FROM “**the file's name**”** shows its **Tempo**, **Bar 1 starts at**, **Length**, **Sections** (**from the markers**, with their names) and **Pedal changes** with how many tracks.
- [ ] Each track's row says its name and channel and an arrow, then the device it goes to, with the device's colour dot. A track named after a device has that device already chosen. Choose **Leave out** on one: it says **Choose a device, or it is left out**.
- [ ] Click **Create song**. Open it in the Song editor. The tempo lane has the tempo change, and the device's lane has the track's changes, at the right bars.
- [ ] **(by ear)** Play the song and listen at the last bar. The click is still exactly in time with the audio.
- [ ] Open a song that is already there. In the Song editor, click the song's title. The menu has **Import a MIDI file…**. Choose the MIDI file. A window **Import a MIDI file** opens with ticks for **Tempo**, **Sections** and **Pedal changes**, and **Cancel** and **Import**. Untick **Tempo** and click **Import**. The pedal changes come in and the tempo stays as it was. **Undo** takes the whole import back in one step.

## 15. Pedals as controls

Set a latching footswitch to momentary on the footswitch itself before you learn it. A pedal that sends the same value when pressed and when let go counts as two taps: set it to momentary, 127 when pressed and 0 when let go.

- [ ] On **MIDI & controls**, under **CONTROLS**, click **Learn** on **Start the song**. It says **Press a pedal…** and pulses, and the row says **Set a latching switch to momentary.** Press the footswitch. Its control shows under **PEDAL OR PAD** (like **CC 64, ch 10**), with **✕** to forget it (its tip says **Forget this pedal**).
- [ ] Learn another footswitch for **Stop**. It shows with **· tap twice**. Hover over it: the tip says **A pedal stops the song when tapped twice, 150 ms to 1 s apart. Only a key can be held to stop.**
- [ ] In Show mode, press the Start footswitch. The song starts. Hold the Start footswitch down during the song: nothing stops.
- [ ] Tap the Stop footswitch once. Nothing stops. Hold it down. Nothing stops. Tap it twice, quickly (a little apart, within a second). The song stops.
- [ ] Start the song again and hold Space. The song stops after 1 second, as before.
- [ ] Learn a footswitch for **Next song: later** and one for **Next song: earlier**. With the song stopped, each press moves the song that Space will start by one, later or earlier.
- [ ] Click a row's **KEY** and press Esc. It stops waiting, and Esc is not learned (Esc is kept for stopping the song).
- [ ] If you have an expression pedal, learn it by mistake for **Next song: later** (move it from heel to toe while the row says **Press a pedal…**). If it is learned, then in Show mode, with the song stopped, sweep it from heel to toe once: the next song moves by one, not by several. Forget it with **✕**.
- [ ] Click another window during a song, so the keyboard isn't reaching the app. The footswitches still start and stop songs.

## 16. Things going wrong

- [ ] With two devices connected, the top bar in Show mode shows **MIDI 2**. The pre-show check says **Pedalboards · 2 connected**.
- [ ] Play a song in Show mode and unplug one pedalboard's USB mid-song. The song keeps playing. The pill at the top turns amber and says **MIDI:**, the device's name and **missing**. In Edit mode with the window at its smallest (1100 × 680), the pill is shortened to **MIDI missing**.
- [ ] While it is unplugged, the device's lane in the Song editor says **not connected**, and **▶ Send now** is greyed out, with the tip that it **isn't connected**.
- [ ] Plug it back in during the song. Within a couple of seconds the pill says **MIDI 2** again, and the pedal is put on the patch the song is at now, without waiting for the next change.
- [ ] During a song, pull the pedalboard's USB out and push it back in within a second. The next change in the song still reaches the pedal, and the pedal is put on the patch the song is at now.
- [ ] Stop the song, unplug the pedalboard and click **SHOW**. The check says the device **isn't connected**, with **!** and **its MIDI port wasn't found. Plug it in, or go on without it.** You can still go on, because it is your call.
- [ ] Unplug the audio interface mid-song (as in section 9). The box **WHEN IT COMES BACK** also says **The pedalboards are sent their patches again.** Plug it back in and press Space: the pedals go to the song's first patches before it starts.

## 17. Snapshots

- [ ] In Edit mode, click **Snapshots**. The window **Snapshots** lists **Opened the folder · automatic**, made when the band folder was opened.
- [ ] Click **+ Save a snapshot now**. It asks **Name this snapshot**. Type "Before soundcheck" and click **Save**. It is at the top of the list, **selected**, with **Today** and the time.
- [ ] Close the window. Change several things: rename a song, move a pedal change, change a level, remove a song from a setlist.
- [ ] Open **Snapshots**, choose **Before soundcheck** and read the footer: **Your current state is saved as a snapshot before going back.** Click **Go back to this snapshot**. The window closes and every change you made is gone.
- [ ] Open **Snapshots** again. A snapshot **Before going back** is at the top.
- [ ] Hover over **Undo**: the tip says **Undo: go back to a snapshot**. Click **Undo**. Every change you made comes back.
- [ ] Right-click **Before soundcheck**. The menu has **Rename…** and **Remove**. Rename it (the window is called **Rename the snapshot**). Remove it: it asks **Remove the snapshot “**its name**”?** and says **It can't be brought back.**
- [ ] Go to Show mode. **Snapshots** is not in the top bar. Play a song, leave Show mode and open **Snapshots**: nothing was saved during the show.
- [ ] Look in the band folder in Explorer. The snapshots are in its **snapshots** folder, and the audio files were never copied there.

## 18. Sections

- [ ] **Sections:** import a song with markers, check the types and colours, add and move a section by hand.

## 19. Live arrangement

- [ ] **Live arrangement:** during a real song choose a later section, an earlier one, cancel, loop a section for a few rounds and leave it; listen at each bar line for a click or a cut that sounds wrong (note the song and bar); try "the next bar" timing; play an arrangement that ends before the song does and listen to its last bar fade.

## 20. The cue voice

- [ ] **The cue voice:** make the voice, hear each cue in the in-ears and nowhere else, the announcement following a late change, the lead set to 2 beats and to 2 bars, a cue of your own recording.

## 21. Pedalboards across a jump

- [ ] **Pedalboards across a jump:** jump to a section with a different patch and back; loop a section and check the pedal doesn't glitch; with a pedalboard's MIDI Thru on, check its echo of the app's own messages chooses nothing.

## 22. Arrangements

- [ ] **Arrangements:** make a long ending, choose it in the setlist, play it.

## 23. Between songs

- [ ] **Between songs:** a 4 s crossfade, a seamless change, hold → to go early with each kind, hold → with nothing next; tap a "go to the next song now" pedal once (nothing happens) and twice (it goes).

## 24. Automation

- [ ] **Automation:** fade a part in over a section, mute the click through a section, grab the fader mid-fade in Show mode.

## 25. Starting from a section

- [ ] **Starting from a section:** stopped, press a number, hear one bar of click, then that section, with the right patch.

## 26. Levels before the show

- [ ] **Levels before the show:** in the Song editor's mixer, raise a few parts until an output clips. Open the pre-show check (click **SHOW**): its Levels line warns "1 output would clip" (or how many). Lower the parts and the warning goes by itself, without pressing anything.
- [ ] **(by ear)** Levels, heard: play the bar the warning names, from that song, with the output that clips in your ears (low volume first), and hear it distort or crackle. Lower the named part by the dB the panel says and play the same bar again: it is clean, and the panel no longer says "clips".

## 27. Snapshot changes

- [ ] **Snapshot changes:** click **Snapshots** and save one. Then change a pedal change's bar, a level and a cue, and open Snapshots again: each change is listed in plain words under the snapshot, with the song's name. Rename a part in a song you haven't touched: that song is listed as "changed". Make more than 12 changes: the list stops at 12 and says "and n more changes".

## 28. Phone remote, getting in

- [ ] **Turn it on:** on Setup's **Remote** page, switch **Phone remote** on. A QR code, an address and a four-digit PIN appear. If the laptop has more than one network address (a VPN, WSL or Hyper-V adds some), the address is a choice, set to the first 192.168… one: pick the Wi-Fi's and the QR code changes with it. Windows may ask whether to allow Smart Q Live on the network the first time: allow it on private networks. The top bar shows a "Remote 0" pill (the number is how many phones are connected). If the remote could not start (for instance, every port is taken), the top bar says "Remote off" instead and Setup's Remote page says why.
- [ ] **Scan and join (a real phone):** scan the code with a phone on the same Wi-Fi, or type the address. Type a wrong PIN: the phone says "That PIN isn't right." Type the right PIN: the phone says "Waiting to be let in" and the laptop lists it as "waiting"; the top bar's Remote pill turns to a warning. Do this on both an iPhone (Safari) and an Android phone (Chrome).
- [ ] **Let it in:** let the phone in as **View only**: it shows the show and says "This phone can watch but not change anything." Change it to **Full control**: its buttons appear without reloading.
- [ ] **More phones:** join a second phone. **Refuse** one, **Forget** another, and join again with the PIN. Try **New PIN**: phones already let in carry on.
- [ ] **Edit mode only:** in Show mode, join with a new phone: it still joins and says "Waiting to be let in", and nothing on the laptop lets it in (Setup isn't open in Show mode, and the top bar's Remote pill stays plain, not a warning, during the show). Leave Show mode and open Setup's **Remote** page: the phone is listed as "waiting", the pill turns to a warning, and **Full control** or **View only** lets it in now.

## 29. Phone remote, in a show

- [ ] **Following:** on a view-only phone, play a song: the phone shows the song, the section playing and the bar, and keeps up. Do this on both an iPhone (Safari) and an Android phone (Chrome).
- [ ] **Controlling:** from a full-control phone choose the next song, start, choose a section, loop it, and hold the middle button for a second to stop (the hint says "Hold ▶ for a second to stop"). A single tap on the stop button must do nothing. Check it on both an iPhone (Safari) and an Android phone (Chrome): a long press must not select text or open a menu.
- [ ] **Real touch:** the buttons are big enough to hit on a dark stage with a thumb, and nothing moves under your finger.
- [ ] **A new phone in a show:** try to join with a new phone during the show: it waits and cannot do anything until it is let in after the show.

## 30. Phone remote, things going wrong

- [ ] **Wi-Fi off and on:** turn the phone's Wi-Fi off and on mid-song. The music does not change. The phone dims and says "Reconnecting…", then catches up on its own.
- [ ] **Out of range and back:** walk out of Wi-Fi range mid-song and back. The phone shows "Reconnecting…", then the right bar and the right song, and the laptop never paused or changed anything.
- [ ] **Lock and unlock:** lock the phone and unlock it: the page comes back with the right song, without joining again.
- [ ] **Turning it off:** switch the remote off on the laptop while a phone is connected. The phone dims and says "Reconnecting…"; the music does not change. Turn it on again and the phone comes back.

## 31. The title bar (Windows)

On Windows 11, then again on Windows 10 if one is to hand. The main window has no light title strip: the dark top bar is the title bar.

- [ ] **Move and snap:** in Edit mode, drag an empty part of the top bar (after the tabs, or between Snapshots and EDIT/SHOW): the window moves. Drag it to the left or right screen edge, and to the top: it snaps to half the screen, and maximises. Shake it: other windows minimise (Aero shake, if turned on). Click the empty bar once without dragging, then move the mouse: the window stays put.
- [ ] **Nothing else drags:** press on a tab, Undo, Snapshots, a pill, the logo and the EDIT/SHOW switch, and drag: the window never moves, and each still does its own thing on a click.
- [ ] **Win+arrows:** Win+Up maximises, Win+Down restores and then minimises, Win+Left and Win+Right snap.
- [ ] **Double-click:** double-click the empty bar: the window maximises; again: it restores. Double-clicking a tab or the switch never does.
- [ ] **Snap layouts:** rest the mouse on the maximise button: Windows 11 shows its snap layouts; choose one and the window takes it. Win+Z shows them too.
- [ ] **Buttons:** the three buttons light faintly under the mouse (close turns red), and the light stays while the mouse rests on a button and goes when it leaves. Press one, slide off and let go: nothing happens. Minimise, then restore from the taskbar. Maximise: the middle button turns to "restore"; restore.
- [ ] **Resize:** drag every edge and corner, and the top edge (a thin band at the very top of a restored window). The window stops at 1100 x 680.
- [ ] **Maximised:** maximise: the whole top bar shows, nothing cut off at the top or the sides, and the taskbar stays visible. Do it on a second screen too, if there is one.
- [ ] **Auto-hide taskbar:** set the taskbar to hide on its own (Settings, Personalisation, Taskbar, Taskbar behaviours), maximise the window in Edit mode, and push the mouse against the screen edge where the taskbar is: it still slides up. Set the taskbar back as it was.
- [ ] **Close:** close with the X: the app closes. In Show mode with a song playing, press Alt+F4: it says "Stop the song before closing Smart Q Live." and the app stays. Stop the song and press Alt+F4: the app closes straight away, with no flash of a light title strip.
- [ ] **Show mode:** go to Show mode: the window takes the whole screen and the bar has no window buttons; nothing in the bar moves the window. Leave Show mode: the window comes back where it was, at its size, with the merged bar and its buttons.
- [ ] **Display scaling:** set the display to 125 %, then 150 % (Settings, Display, Scale), with the app open and again after restarting it: the buttons answer exactly where they are drawn, the caption drags from the empty bar, and the top edge still resizes. Drag the window between two screens with different scaling, if there are two.
- [ ] **Taskbar and Alt+Tab:** the band's name is the window's title in both.
- [ ] **Welcome window:** open the Welcome window (no band, or About, **Open another band folder…**): its title strip is dark (Windows 11: the app's near-black; Windows 10: dark grey).

## 32. The mixer

At the PC, with real audio and headphones on (low volume first). Use a song with several parts, in Edit mode unless a line says Show mode.

- [ ] **Meters move with the music:** open a song in the Song editor and play. Each part's meter moves with that part, the left bar and the right bar separately (a part with more on one side shows it). Stop: the bars fall and settle to empty. The scale beside the fader (+6 to −∞) and the meter line up with the fader's travel.
- [ ] **Clip light and peak box:** raise a loud part's fader until its meter goes past 0 dB: the clip light above its bars turns red and stays red for about 2 seconds after the last loud moment, and its peak box turns red (dark text) and shows a number above 0. Click the peak box: it goes back to −∞. Play again over the same loud bit: the peak box fills again. Stop, start the song again: every peak box begins at −∞. Move to another page and back (or hide the editor's mixer and show it again): the bars, the hold lines and the clip lights start from nothing (no old level shows); the peak boxes keep their numbers until a song starts or you click them.
- [ ] **An output's meters:** choose an output in "Levels for": each role's meter shows what that role puts into that output (it changes when you move that output's level for the role). The output's own strip, the last one, shows the output's total, left and right, and its fader is the output's overall level; the side panel no longer repeats them.
- [ ] **(by ear)** Song pan: in "This song", drag one part's pan bar to L 100 while it plays, with headphones on: it comes only from the left ear. R 100: only the right. Double-click the bar: back to the middle (`C`). At L 40 it is mostly left but not silent on the right. A stereo part keeps its stereo width when panned a little.
- [ ] **(by ear)** Centre sounds as before: put every pan at `C` and play a song you know: it sounds exactly as it did before the mixer came (no change in level or width).
- [ ] **(by ear)** Output pan, linked: choose an output (headphones). Each role's pan shows `Follow` in a dashed outline. Pan a part in "This song" to L 100: on that output the part is in the left ear too, because it follows the song.
- [ ] **(by ear)** Output pan, unlinked: click the link button beside `Follow` on a role: it becomes its own pan, starting at `C` (a click on the word `Follow` itself opens a box to type a pan). Drag it to R 100: that role is now only in the right ear on this output, in every song, whatever the song's pan says. Click the link button again: it follows the song's pan again. Drag a `Follow` pan sideways: it unlinks and moves in one go. Press and release a `Follow` pan without moving: nothing changes.
- [ ] **(by ear)** Click and Cues: in "This song" they have no pan bar (the space is empty). On an output they have one (linked, centre): unlink and pan Cues hard left: the spoken cues come from the left ear only on that output.
- [ ] **(by ear)** Mono output: on an output set to mono, panning a part (or a role on it) changes nothing you hear; it sounds as before.
- [ ] **(by ear)** Solo: in "This song", click S on one part: only that part plays (the others show a hollow red M, empty meters and a dimmed fader). The click and the spoken cues keep playing. Solo two or three parts at once: all of them play, the rest are silent. Un-solo them: everything plays again. S is not on output views.
- [ ] **Solo belongs to the song:** solo a part, then play another song: it plays in full. Go back to the first song: its solo is still lit and heard. Set a solo while another song plays: you hear nothing change until that song plays.
- [ ] **Solo and Show mode:** with a solo set, click SHOW and go to Show mode: every solo is cleared, no S button is shown on any strip, and pressing S does nothing. Leave Show mode: nothing is soloed.
- [ ] **Keys, level:** click a strip to select it (mint outline). ↑ / ↓ move the level by 0.5 dB, with Shift by 0.1 dB. On a not-sent output strip, ↑ starts at −60. Tab goes to the next strip, Shift+Tab to the previous one. M mutes (on an output: sends or doesn't send). S solos (part strips in "This song" only). Esc clears the selection. Space still plays and Ctrl+Z / Ctrl+Y still work while a strip is selected.
- [ ] **Keys, pan:** with a strip selected, ← / → move the pan by 5, with Shift by 1. On a `Follow` pan on an output, ← or → unlinks it and moves it.
- [ ] **Typing a level:** press Enter (or click the level box) and type `-4.5` then Enter: the level is −4.5. Try `−4.5` (the real minus sign), `+2`, `2` and `0`. On an output, `off` (or `-inf`) turns it to not sent; on a part, `off` is refused. Type `abc` or `4..5` and press Enter: the box flashes red once and the level stays as it was. Type `20`: it stops at +6. Type `-4.56`: it shows −4.6. Esc cancels and leaves the level. Type a value and click somewhere else (another strip, the page): the typed value is set.
- [ ] **Typing a pan:** press Shift+Enter (or click the pan text) and type `L30`, then Enter: `L 30`. Try `L 30`, `R 100`, `C` and `-20`. A bad value flashes red and changes nothing. Esc cancels. Click elsewhere with a value typed: it is set.
- [ ] **Undo:** each drag of a fader or a pan is one undo step (the Undo button says "Undo: pan Keys" for a pan, "Undo: pan Keys on Headphones" on an output; for a level "Undo: change a part" in "This song", "Undo: change the routing" on an output; a run of arrows that moved both says "Undo: level and pan Keys"). Each typed value is one step. A run of arrow presses on one strip is one step; wait a second, or select another strip, and the next press starts a new step. Link and unlink are one step each ("Undo: link Keys on Headphones"). Undo and Redo bring back the exact level and pan.
- [ ] **Wheel:** the mouse wheel over a fader moves the level as it did; over a pan bar it moves the pan by 1 a notch.
- [ ] **The Song editor's mixer:** open a song in the Song editor. A mixer sits under the tracks, headed `MIXER · THIS SONG`, and holds the song's levels, pans and solos (the Outputs tab holds the outputs' mixes). Drag the line between the tracks and the mixer up and down: the mixer resizes, the tracks scroll above it under the ruler. Click `▾ Hide`: it folds to a line, and `▴ Mixer` brings it back. Close and restart the app: the height and the folded state are as you left them.
- [ ] **Smallest window:** make the window as small as it goes (1100 x 680) and drag the mixer as tall as it goes: at least two tracks stay visible, and the mixer never gets shorter than a strip can be drawn (pan, M and S, the boxes, a fader of at least 120 px, the name).
- [ ] **Linked selection:** click a track's name in the editor: the strip of that part gets the mint outline and the mixer scrolls to it. Click a strip: its track is selected and the tracks scroll to it. Keys go to the mixer after a strip is clicked and go back to the tracks after a track or the timeline is clicked.
- [ ] **Track name menu:** right-click a track's name (or click it a second time): Rename, Role and Remove are offered, and each still works.
- [ ] **Solo in the status line:** solo a part in the editor's mixer: the bottom line says `Solo: ` and the part's name (several names when several are soloed) in amber. Un-solo it: the words go.
- [ ] **Show mode: no keys, no S:** in Show mode, the mixer's strips are compact (no number boxes, no S). Press ↑ ↓ ← → : they choose songs and sections, and never move a level or a pan. Click a strip, then press the arrows: still the show's. Space, 1–9 and L still do their show things.
- [ ] **Show mode: tonight's changes:** in Show mode drag a level and a pan with the mouse (a pan on `Follow` too: it becomes its own pan). Each is amber (the fader's centre line and outline, the footer `+2 dB tonight`, the pan marker). Nothing in the band folder changes (a song or rig file's date stays the same). Quit and restart the app, go to Show mode: they are still there, still amber. Leave Show mode and use **Keep**: the changes become the band's (the amber goes, a level and a pan are in the song or rig, an unlinked pan on an output stays unlinked). A press and release on a pan without a move changes nothing.

If anything is wrong, see "What to write down" below: for the mixer, also write down the song, the output, the part, whether it was Edit or Show mode, and the keys pressed.

## 33. Effects

At the PC, with real audio and headphones on (low volume first). Use a song with several parts that has some effects on, and a rig with a main (FOH) output. Edit mode unless a line says Show mode.

- [ ] **Each effect on a part:** on one part at a time, add an EQ, then a Dynamic, a De-Ess, a Width and a Transient from its effects box on the mixer strip (or from the effects window). A part's add menu has no Limit: a Limit goes on an output. Play the song: each does what its name says, on that part only, on every output the part goes to. Switch its power dot off and on: the sound changes and changes back, with no click.
- [ ] **(by ear)** The same in Show mode: with each part's effect on, go to Show mode (let "Ready for the show?" finish preparing first) and play the song from the start: every part sounds the same as it did in Edit mode, with the same loudness.
- [ ] **(by ear)** A stem with an effect from the song's start: put an effect on a stem, play the song from bar 1 in Edit mode, then in Show mode: you hear the same thing from the first beat in both, and the effect's tail does not start late or cut in.
- [ ] **(by ear)** Hold to hear without effects: hold the effects window's **Hold** button while a part with a strong effect plays: you hear the part without its effects, at the same loudness (no jump up or down in level other than what the effects did). Let go: the effects come back with no click. Closing the window while holding lets go too.
- [ ] **(by ear)** A Limit on FOH: add a Limit to the FOH output with its ceiling at −3 dB and play a loud song: the output never goes above −3 dB (its meter stops there), and the music is not distorted at normal levels. Raise the part levels until the Limit works hard.
- [ ] **A Limit working hard:** with the Limit still working hard, open the pre-show check ("Ready for the show?"): the level check names the Limit as working hard, as a warning to turn the levels down, not as a reason the show can't start.
- [ ] **(by ear)** Switching the Limit off and on: while a song plays, switch the FOH Limit's power dot off and on a few times: there is no click, and the MIDI pedal changes stay exactly on the beat (no shift).
- [ ] **Output delay not heard:** a Limit on an output delays every output a little, together, so that they stay in time. Play a song with the click in your ears and the band on FOH: click and music stay together. The footer of the effects window says how late the outputs leave. Switch the Limit's power dot off: the outputs stay just as late (the footer says a Limit switched off still delays them), so nothing jumps in time; only taking the Limit out of the chain takes the delay away.
- [ ] **MIDI pedals on the beat:** with effects on parts and a Limit on an output, play a song with MIDI changes on a pedalboard: each change arrives on its beat, as it did without any effect (check with the pedalboard's own display, or record the MIDI and the click together).
- [ ] **Preparing, then ready:** change an effect's setting on a part, and wait: the effects window's footer reads `Changed` and then, after a couple of seconds without changes, `Preparing effects`, then `Prepared`. The pre-show check does not let the show start while a song is still preparing: it says so, and **Prepare now** makes every setlist song ready, then the show can start. In Show mode nothing is prepared; no effect can be edited.
- [ ] **Clear and prepared again:** on Setup, **Audio & routing**, the line under the grid says `Prepared audio on this computer: ` and how much (for example `350 MB of 20 GB`, or `nothing yet (up to 20 GB)` when it is empty). Click **Clear**: it asks first; **Cancel** leaves everything. **Clear** empties it (the line says nothing yet) and the songs with effects are prepared again by themselves within a moment (the line grows again; the cards say `Preparing effects`, then `Prepared`). Nothing was lost: the songs sound the same. In Show mode the Clear button is dim and does nothing.
- [ ] **A disk that can't take the prepared audio:** (optional, on a spare user account or a nearly full disk) when the prepared audio can't be saved, the pre-show check says `Prepared audio couldn't be saved on this computer` as a warning with **Try again**, and the show can still start: those songs are prepared as they load. A setlist whose prepared audio is bigger than the limit (20 GB) is kept whole, and the check says how big it is, as a warning.
- [ ] **Nothing in the band folder grows:** look at the band folder (OneDrive) before and after preparing: no new files and no bigger files. The prepared audio is only in this computer's own folder (`Prepared audio`, next to the settings file).

If anything is wrong, see "What to write down" below: for effects, also write down the song, the part or output, the effect, whether it was Edit or Show mode, and what the footer said.

## 34. A song's parts

At the PC, with real audio and headphones on (low volume first). Use a song with several parts, and have a few more stems for it in a folder: two new ones (one named so the app can guess its role, like `Shaker.wav`, one it can't, like `Pad.wav`), a click file, and a new take of one of the song's parts that runs a few seconds longer than the song. Edit mode unless a line says Show mode.

- [ ] **The add row:** open the song in the Song editor. Under the tracks, just above the mixer, is a dashed mint row: **+ Add parts** Drop audio files here, or click to choose them. Each one starts with the song. Make the window as small as it goes and as large as it goes, and scroll the tracks up and down: the row is always in sight, never cut off, and never moves with the tracks (at the smallest window, with the mixer open, it is a single line).
- [ ] **Add by dropping:** drag the two new stems and the click file from Explorer over the tracks: the tracks dim and the add row lights up in place as a drop zone (it does not grow, and the tracks do not scroll), **Drop to add 3 parts to** and the song's name, then **You choose their roles before anything is added.** Drop them: **Add parts to “**the song**”** opens.
- [ ] **Held still:** hold one stem still over the ruler or the Sections lane for a few seconds, then over a part's track: what lights up stays the same while the mouse does not move (no flicker between the add row and the track), and the tracks do not scroll. Drop it on the add row itself: it is added, not used as a replacement.
- [ ] **Roles:** in the window, Shaker has its role guessed (Perc); Pad shows **Choose a role** in amber and the footer says **Pad needs a role.**; the click file is switched off with a note that it looks like a click. **Add 2 parts** can't be clicked until Pad has a role. Choose one: the button works.
- [ ] **Added:** click **Add 2 parts**: a progress bar, then the window closes. Two new tracks are under the others, each with its waveform starting at bar 1, and the status line says **Added 2 parts.** with **Undo**. The click file was not added. Each new part has a strip in the mixer under the tracks.
- [ ] **Add with the row:** click **+ Add parts**: a file chooser opens for audio files. Choose one or more: the same window opens with them.
- [ ] **Undo an add:** click the status line's **Undo** (or Ctrl+Z): the parts added in one go all go, in one step. Ctrl+Y brings them back.
- [ ] **Replace by dropping:** drag one audio file over a part's track: the other tracks dim, that track lights up mint with **Drop to replace** the part's **audio with “**the file**”**, and the add row says **Or drop it here to add it as a new part.** Drop it: **Replacing** the part's **audio…** shows with a progress bar, then the status line says the part **now plays “**the file**”. Its level, pan, effects and automation stay.** The track says **NEW AUDIO**. Its level, pan, effects and automation are as they were.
- [ ] **Replace with the menu:** select a part's track: its **PART** card shows the file's name, Stereo or Mono, its length and rate. Click **Replace audio…** (or right-click the track and choose **Replace audio…**) and choose a file: the same happens.
- [ ] **A longer replacement:** replace a part with the take that runs longer than the song: the status line and the Part card say how many seconds longer it is and that the song now ends that much later. The timeline reaches the new end.
- [ ] **Undo a replace:** click the status line's **Undo** (or Ctrl+Z): the part plays its old file again, **NEW AUDIO** goes, and a longer song is back to its old length. Ctrl+Y replaces it again.
- [ ] **Remove:** select a part's track and press **Del**: it asks **Remove** the part **from** the song**?** with **Undo brings it back.** **Cancel** keeps it. **Remove** takes the track and its mixer strip away. Ctrl+Z brings it back with its level, pan, effects and automation. The card's **Remove** and the track menu's **Remove part…** ask the same.
- [ ] **Not audio:** drag a MIDI file, a text file, or a folder holding only those, over the tracks: nothing lights up and a drop does nothing. A MIDI file dropped together with stems is left out of **Add parts**, with a note saying why.
- [ ] **Too many channels:** drop a 5.1 (six-channel) file on a part's track: the status line says **This file has 6 channels; a part can be mono or stereo.** and nothing changes.
- [ ] **Show mode:** go to Show mode: the add row is gone, the Part card has no buttons, Del does nothing, and files dragged over the tracks light nothing up and are not taken.
- [ ] **(by ear)** A replaced stem in time: play the song with the replaced part from bar 1 to the end in Edit mode: it plays in time with the other parts all the way through, with no gap or jump where it starts. Go to Show mode (let "Ready for the show?" finish preparing) and play it again from bar 1 to the end: it is in time there too, and sounds the same.
- [ ] **(by ear)** An added stem in time: play the song with the parts you added, in Edit mode and then in Show mode: each one starts with the song and stays in time with the others to the end.

If anything is wrong, see "What to write down" below: for a song's parts, also write down the song, the part, the file (its name, format, channels and length), and whether it was dropped or chosen.

## 35. Live mics and autotune

With the singer, at the PC, on the interface's **ASIO** driver at a buffer of **128**, with in-ears or closed headphones (low volume first). Live mics need your interface's ASIO driver: with another driver, Setup's Mic inputs box says so and offers nothing. Turn off your interface's direct monitoring for these inputs, or singers hear themselves twice. Edit mode unless a line says Show mode. The screenshots `mics-strips`, `autotune`, `mics-setup`, `show-mics` and `stage-mics` (`--screenshots`) show what each screen should look like.

- [ ] **Setting up:** on Setup's **Audio & routing**, the **MIC INPUTS** box sits under the rig row and above the routing grid. Click **+ Add mic**, then **New mic…**, name it `Lead vox`: a row with its colour, **Input 1**, the gain with its meter, and an empty Effects row. Sing: the meter moves; too loud and the clip light turns red. Under the rows, **Mic to ears** says how late the voice reaches the ears (about 10 ms at 128), with its parts, and the direct monitoring sentence in amber at the right. The routing grid has a **MICS** heading with Lead vox's row: tick only the singer's in-ears.
- [ ] **(by ear)** Delay not heard as an echo at 128: the singer sings and talks into his mic with autotune on (Mid voice, the default settings) and direct monitoring off: he hears one voice, not his voice and then an echo of it. Try Low voice as well (its delay is a little longer).
- [ ] **(by ear)** Each control heard doing what it says: on the autotune page (click **Autotune** on Lead vox's strip in the Song editor's mixer), the singer holds a note a little off and then moves around: **Key** and **Scale** pull to that key's notes (Chromatic: every note; Custom: only the lit note buttons); **Speed** 0 snaps (robotic), 200 ms and more glides slowly; **Humanize** lets long notes settle more gently; **Tolerance** at 50 ¢ leaves notes that are close alone; **Vibrato** 0 flattens his vibrato, 100 keeps it; **Voice** Low / Mid / High matches his range with no octave jumps; **Formant** off makes the voice sound thinner on big moves. The pitch graph's sung line (ember) and corrected line (violet) follow him, and the big readout says the note and how far off it was. Hold **Hold to hear without effects**: the dry voice, same loudness; let go: tuned again, with no click.
- [ ] **(by ear)** Talking between songs sounds natural: with autotune on, stop the song and talk, laugh and breathe into the mic, and say a few words with "s" sounds: no warble, no robot voice, no clicks; the drums' bleed into the mic is not warbled either.
- [ ] **(by ear)** "Autotune off" on a pedal mid-song: on Setup's **MIDI & controls**, learn a footswitch for **Autotune off: Lead vox**. In Show mode, mid-song while he sings, press it: the voice goes dry within a moment, with no click or gap; Lead vox's compact strip shows **TUNE OFF** in amber, the top bar `Lead vox: autotune off tonight`, and the stage view (Tab) the amber line `Lead vox: autotune off tonight`. Press again: tuned again, **TUNE** in mint. Back in Edit mode and in Show mode again: autotune is on (it was for tonight only).
- [ ] **(by ear)** Four mics with autotune and a full song at 128 with no dropout, the load meter below amber: add four mics (Lead vox, BV 1, BV 2, BV 3), each with a Gate, an EQ, a Dynamic and a De-Ess, and autotune on all four in a song. In Show mode, play the whole song with four people singing: no dropout or click in any voice; the top bar's `Audio load` pill stays mint (at or below 60 %) and says `0 dropouts` at the end. Write down the highest load it showed.
- [ ] **(by ear)** The backup split at the desk tested once: each mic also goes to the venue desk by its own plain split, muted there. Once, at a rehearsal or soundcheck, unplug the laptop's interface (or quit the app) while he sings: the desk unmutes the split and the voice is back on the PA within a few seconds. Plug it back in and check that the app's voice returns.
- [ ] **The pre-show check:** with a mic on an input the interface doesn't have (choose Input 9 on an 8-input interface), open **Ready for the show?**: it says `<mic> heard nothing` and that the input isn't on this interface. With a mic that gets no signal during the check (unplug it), it says `<mic> heard nothing` with its level: plug it back, sing, and run the check again: the warning is gone. At a buffer of 256, with the mic sent to an in-ears output, it says `Lead vox reaches the in-ears <n> ms late`. On a driver other than ASIO it says `Live mics need your interface's ASIO driver` and the show can't start until you choose ASIO or take the mics off the rig.
- [ ] **Show mode never saves:** in Show mode move a mic's fader and press **TUNE** twice: the band folder's files don't change (check their dates and times). Autotune can't be added or changed in Show mode (the effects window doesn't open from a compact strip).

By eye (could not be settled from the screenshots, which have no real device):

- [ ] **Mic to ears on a real device:** on Setup with the ASIO device open, **Mic to ears** and its parts include the interface's own input and output delays (what each says beyond its buffer: the driver counts the buffer in its latency, and **buffers** shows the two buffers once; in the screenshot, with no device, they read `input 0.0 · output 0.0`), and the number matches the effects window's footer (`Autotune delay <n> ms · mic to ears <n> ms`) within 0.1 ms. Without autotune or output effects on the mic, the number is about the interface's input plus output latency as its own control panel (or Cubase's Studio Setup) reports it, not two buffers more.
- [ ] **The load pill:** in Show mode on the real device, `Audio load <n> % · <n> dropouts` changes as songs play, turns amber above 60 % and red above 80 % (the mockup also draws a small bar in it; the app shows the words only).
- [ ] **The compact Tune button:** in Show mode's main view, each mic's **TUNE** sits in the pan's row above **M** (the mockup draws it under M at the strip's foot; in the app the compact strips have M above the fader, so the pan row keeps every strip's rows and faders lined up). It never covers M or the fader at any window size; press it with the mouse: it switches as the pedal does.
- [ ] **A long mic name:** rename a mic to something long (`Backing vocal 2`): on its strip in the Song editor's mixer the name is cut with `…` and the input line (`in`, its bar and the dB) stays whole under it.
- [ ] **A scoop into a note:** in the autotune page's graph, when the singer slides up into a note, the corrected line can overshoot the note for a moment before it settles (seen in the made-up voice of the `autotune` screenshot). Listen for it: if it is heard as a blip at the start of scooped notes, write it down.

If anything is wrong, see "What to write down" below: for live mics, also write down the interface, the buffer size, the mic, the song and its autotune settings, and whether it was Edit or Show mode.

## What to write down

For every problem: the screen's name, the window size, what you did, what you expected and what you saw. For a problem with sound: the song, the output, the buffer size and the sample rate. For a problem with how a screen looks: a picture made with `--screenshots`.
