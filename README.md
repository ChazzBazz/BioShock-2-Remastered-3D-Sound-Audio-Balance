# 3DSoundAndAudioBalance - 3D headphone sound and audio balance for BioShock 2 Remastered

An ASI plugin that adds 3D sound for headphones to BioShock 2 Remastered and evens out the volume of its sounds, in the main
game, Minerva's Den and the Protector Trials.

- **3D sound for headphones:** every sound in the level is heard from where it is, including behind, above and below you.
  Made with [Steam Audio](https://valvesoftware.github.io/steam-audio/) by Valve.
- **More sounds at once:** the Remaster only plays 32 sounds at the same time and drops the rest. The mod raises that to 128.
- **Balance:** enemy voices, explosions, turrets and security bots are louder for clarity and impact, and enemy guns fade with
  distance in a way that feels natural.
- **Minerva's Den included:** it is balanced with the same ini as the main game, so there is no switching of inis anymore.
- **Audio logs and radio calls:** every recording was measured. All logs are equally loud, and so are all radio calls.
- **Weapons:** frag grenades and proximity mines are as heavy as a rocket. The Rivet Gun and the Burst Cell are a bit
  louder for impact. Carries over other weapon improvements from Noenko's adjustments.
- **Alpha Series scream:** the game has a scream for Alphas that are about to charge, but it never plays because of a wrong
  name in the game's files. The 2010 original has the same mistake.
- **No distortion:** very loud moments are turned down for an instant instead of clipping.

Does not replace any game files. Everything is changed in memory while the game runs.

**Code written by Claude, directed/tested by a human**

## Requirements

- BioShock 2 Remastered, now called **BioShock 2: Legacy Edition**, **Steam version**. Tested in English. The GOG and Epic
  versions haven't been tested.
- Not for the original 2010 version of BioShock 2.
- [Ultimate ASI Loader](https://github.com/ThirteenAG/Ultimate-ASI-Loader), the **32-bit (x86)** version, as `dinput8.dll or winmm.dll`.
- [Bioshock 2 Audio Balance Fix](https://community.pcgamingwiki.com/files/file/2783-bioshock-2-audio-balance-fix/)
  **2.0** by Noenko. The mod builds on this ini, and its volumes were set with it installed.

## Install

1. Install Ultimate ASI Loader next to `Bioshock2HD.exe` in `steamapps\common\BioShock 2 Remastered\Build\Final`
2. Put the main `SoundMixStates.ini` of the Audio Balance Fix in
   `steamapps\common\BioShock 2 Remastered\ContentBaked\pc\System`. The separate ini for Minerva's Den is not needed.
3. Download the zip from [Releases](https://github.com/ChazzBazz/BioShock-2-Remastered-3D-Sound-Audio-Balance/releases) and
   put `3DSoundAndAudioBalance.asi`, `3DSoundAndAudioBalance.ini` and `phonon.dll` next to `Bioshock2HD.exe`
4. For the 3D sound, use headphones and set the speakers to stereo, both in Windows and in the game's audio options.
5. Turn off Dolby Atmos, Windows Sonic, DTS and any virtual surround of your headset.

If you play on speakers, set `Surround=0` in the mod's ini. Everything else still works.

Uninstall: delete those three files. To get the game's own volumes back too, also delete `SoundMixStates.ini`.

## Settings

In `3DSoundAndAudioBalance.ini`. Restart the game after changing something.

| Setting | Default | What it does |
| --- | --- | --- |
| `Surround` | 1 | 1 = built in 3D sound for headphones. 2 = the game sends 7.1 to Dolby Atmos for Headphones, Windows Sonic or DTS. 0 = off, for speakers. |
| `MaxSounds` | 128 | How many sounds can play at once, 32 to 128. 32 is the game's normal value. |
| `MixTweaks` | 1 | Louder explosions, enemy voices, turrets and bots, and equally loud logs and radio calls. |
| `SoundFixes` | 1 | Fixes single sounds that are too loud, too quiet or don't fade right with distance. |
| `SoftPeaks` | 1 | Turns very loud moments down a little so they don't distort. |
| `AlphaScream` | 1 | Alphas scream before they charge. |

## Good to know

- With `Surround=1`, the 3D sound stays off if Atmos, Windows Sonic or DTS is on, or if Windows is set to more than two
  speakers.
- Evening out the logs and radio calls only works with the English voices. The mod compares the length of each recording, and
  if it's a different one, it gets a normal set level instead.
- If a game update changes something the mod relies on, the affected part does nothing. There is no message when that happens.

## Compatibility

Recommended together with this mod:

- [Visual Fixes for BioShock 2 Remastered](https://www.nexusmods.com/bioshock2/mods/34) by PhantomThief06, with its Extended
  Fixes. They fix the game's reverb, which can get far too loud or stay off for a long time. This mod doesn't change the
  reverb, so the two work well together.

## Building from source

You only need this if you want to build `3DSoundAndAudioBalance.asi` yourself instead of using the release.

1. Click the green **Code** button on this page, then **Download ZIP**, and unzip it.
2. Install [Visual Studio Community](https://visualstudio.microsoft.com/vs/community/) (free) and tick the
   **Desktop development with C++** workload in the installer.
3. Double-click `build_3dsoundandaudiobalance.bat`. It finds Visual Studio and builds the 32-bit `3DSoundAndAudioBalance.asi`
   in the same folder.
4. Take `phonon.dll` from the release, or from Valve's Steam Audio 4.8.1 (`lib/windows-x86`). It is the same file.

Your build will not have the same SHA-256 as the release file (builds embed small details such as a timestamp),
but it is built from the same source.

## What it does (for anyone who wants to check)

- The game uses FMOD for its sound. The mod puts its own functions in front of some FMOD functions and one Windows function
  (`CreateFileW`, to see which level is opened), by changing entries in the import tables in memory. No code of the game is
  changed.
- **3D sound:** when a sound that has a place in the level starts, the mod takes it out of FMOD's left/right step and puts it
  back in through Steam Audio, with the direction seen from the player. FMOD still does the distance, the volume and the reverb.
- **Balance:** the volumes that the game has loaded from `SoundMixStates.ini` are adjusted in memory, and some sounds get
  another volume or distance right before they start. The file itself is not changed.
- **Alpha scream:** one wrong name in the game's list of voices is replaced in memory each time a level starts.
- It does not read your keyboard or mouse.
- It never touches the network or the registry. It only reads its own ini and loads `phonon.dll`. It does not write any files.

## Credits

- Code written by Claude, directed/tested by a human
- Noenko for the [Bioshock 2 Audio Balance Fix](https://community.pcgamingwiki.com/files/file/2783-bioshock-2-audio-balance-fix/)
  that this mod builds on
- Draugrath, whose Skyrim mod [BinauralX](https://www.nexusmods.com/skyrimspecialedition/mods/202095) was the inspiration for
  the 3D sound
- PhantomThief06 for the reverb fix in
  [Visual Fixes for BioShock 2 Remastered](https://www.nexusmods.com/bioshock2/mods/34)
- Valve for [Steam Audio](https://valvesoftware.github.io/steam-audio/)
- ThirteenAG for [Ultimate ASI Loader](https://github.com/ThirteenAG/Ultimate-ASI-Loader)

## Antivirus

A few heuristic scanners flag the `.asi` on VirusTotal
([scan of the 1.0.0 release, 3/70](https://www.virustotal.com/gui/file/00c6ef40519badb800af89a2ed60db8e280b1ba845e699e48f8cdceebb5bd366)).
This is expected for this kind of plugin: it hooks functions in the game's memory while it runs, which is also something
malware can do. The full source is in this repository so you can read it or build the file yourself.

SHA-256 of `3DSoundAndAudioBalance.asi` 1.0.0:

```
00c6ef40519badb800af89a2ed60db8e280b1ba845e699e48f8cdceebb5bd366
```

SHA-256 of `phonon.dll` (Valve's original file):

```
3e7264b8ae3186b676df95ba107681745e779bdb830335a95a48bdcc6e2bd0a2
```

## Licence

MIT, see [LICENSE](LICENSE). `phonon.dll` in the release is Steam Audio by Valve, under the Apache License 2.0, see
[SteamAudio_License.txt](SteamAudio_License.txt).

BioShock is a trademark of its owners. This project is not affiliated with or endorsed by them, and contains no game
files or game code.
