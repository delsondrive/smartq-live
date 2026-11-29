# The Outputs tab (2026-11-28)

The user chose to rename the Mixer tab to **Outputs**, take "This song" off it, and remove its side panel. This song's mix
is the Song editor's mixer, under the tracks.

- **What the Outputs tab shows:** "Levels for" with the rig's outputs only, and beside it the output's line (label pill,
  channels, sentence). Below it, the output's mix at the page's whole width, then the output's own strip. With no output
  in the rig, it says "No outputs yet. Add one in Setup." Nothing on it depends on a song, so it has no song dropdown.
- **What went with the side panel:**
  - "What each output gets · loudest moment" and its note. The pre-show check still warns when an output would clip.
  - The effects cards ("Effects · this song", "In a slot", "For the show", "The output's own effects", the Limit's ceiling).
    Whether a song is prepared for the show still shows in the pre-show check.
  - The keys box. The Song editor's mixer has its own key hints.
- **The level check measures the setlist only.** `LevelChecker::alsoMeasure` measured the song open on the Mixer page when
  it wasn't in the setlist. Nothing showed that measurement once the box went, so it was removed. Cost if wrong: put it back
  if a loudest-moment readout comes back for songs outside the setlist.
- **Code names kept:** the page is still `MixerPage` (its files too); the tab's enum is now `Page::Outputs`. Cost if wrong:
  a rename later, with no change in behaviour.
- **Screenshots:** `mixer-song` and `mixer-output` became one, `outputs`. The part effects boxes are no longer checked in a
  screenshot test; the Song editor's mixer tests still check them.

## The routing grid's checkboxes (2026-11-28)

The user chose checkboxes for Setup's routing grid: levels are the Outputs tab's.

- **A cell is a checkbox.** Ticked: the output gets the role. A tick sends it at 0 dB; a level set later on the Outputs tab
  stays while the box is ticked. Unticking removes the role from the output's mix, so ticking it again starts at 0 dB, as
  the M button on the Outputs tab does. A role an output can't take is a faint outline, and a click says why.
- **No level editing in the grid:** no drag, no typed level, no "Overall level" row and no meter beside it. The Outputs
  tab's faders, and each output's own strip, do all of that. `OutputMeter` (the grid's only meter) was removed.
- **Unticked roles stay on the Outputs tab,** shown as "not sent" (M lit, "off"), so a role can be added to a mix there
  during a soundcheck. Cost if wrong: hide them on the Outputs tab instead.
