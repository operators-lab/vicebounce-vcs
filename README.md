# ViceBounce for VCS 20th Anniversary

Cars and people in GTA Vice City Stories bounce to your own music. Still a beta, so expect some weirdness.

Idea and bounce style come from [ViceBounce](https://github.com/tek-95/ViceBounce) by tek-95. This is a fan project, not connected to Rockstar.

## Install

You need the game on PC and [gtavcs20-plugin-loader](https://github.com/0xcds4r/gtavcs20-plugin-loader).

Grab the zip from Releases and put `vicebounce.dll` in the `plugins` folder.

## Keys

- **F7** pick a song
- **Shift+F7** stop it
- **F4** tap the beat if the BPM is off
- **F5** bounce without music, to test
- **F6** switch what bounces (cars and people, people, everything, off)
- **- and =** BPM down or up
- **, and .** less or more bounce

## Things that don't work yet

- Bikes and boats don't bounce like cars.
- "Everything" mode can look strange.

If something breaks, send me `plugins/vicebounce.log`.

## Building

Install MinGW-w64 and run `make`.
