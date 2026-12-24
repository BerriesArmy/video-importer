# Video Importer

A Geode mod that turns videos, GIFs, images and folders of frames into animated pixel art in the Geometry Dash level editor. It is made by BerriesArmy.

The code was written with the help of AI. I am not hiding that, and it is the reason this mod is listed on the Vibemodded Index.

## Using it

Open a level in the editor, open the pause menu and press Video. Pick an MP4 video, a GIF or an image, or pick a folder of frames named in order. The mod reads the frames, builds the objects and triggers, and places them in your level. When it finishes, a window asks which extras you want.

Placement and size live in the mod settings. Background puts the video behind normal gameplay, Movie puts it in front. Grid width, frame rate, position, color levels and the change threshold control quality against how many triggers the level ends up with.

## How it works

The video is a grid of square blocks, each on its own color channel. Frame zero sets every block. After that, each frame only changes blocks whose color moved past the change threshold. Every frame has its own group of color triggers and one spawn trigger that fires it after a delay, so playback does not depend on how fast the player moves.

The color channel range and group range are set in the settings, so you can keep them away from ranges your level already uses.

## Video files

MP4, M4V and MOV files with H.264 video are decoded inside the mod. The mod reads frames at the frame rate in the settings, so a 60 fps video is sampled down to 12 fps by default, and it stops reading once the maximum frame count is reached. Importing a long or high resolution video can take a while, and the import window shows the progress.

Things that do not work yet: other codecs such as HEVC or VP9, portrait videos that store their rotation in the file may come in sideways, and sound is not imported.

## Pictures and length

A single picture is drawn with a palette of up to 256 colors shared between blocks, so it can be a lot sharper than a video, which needs one color channel per block. A picture stays up for the number of seconds set in the settings, and the window after import shows how long the video or picture lasts.

The editor object limit is a setting, 40000 by default. Clips that would go over are cut short and you get a warning.

## Extras

Hide player, hide ground, disable controls, loop and end level are all optional. Black background also hides the ground. End level and loop switch each other off. The end trigger sits at the point where a 1x speed level reaches the end of the video, and also fires from the spawn chain.

## If the game closes during an import

Large imports put tens of thousands of objects into the editor, which is heavy on a phone. Lower Object limit in the settings and try again, for example 10000, then raise it until it stops working. The importer places only a few milliseconds of objects per frame and shrinks that when frames get slow, so the game stays responsive. Import speed in the settings chooses how gentle it is: Smooth is the default, Balanced and Fast finish sooner but stutter more. Objects per call is a ceiling on each call. The import window shows an estimate of the time left. Hide the editor while importing stops the editor from redrawing every object on every frame, which is what makes it crawl with tens of thousands of objects, and the editor comes back when the import ends or the window is closed. Every 500 objects the Geode log records the time per call, the time per frame, the object count the editor reports and how much memory the game is using, so the last lines of the log before a crash show how far it got.

## Not fully tested in game yet

Keeping the video on screen uses a Move trigger locked to the camera, so Center X, Center Y and Video width in the settings may need adjusting for your screen. Importing cannot be undone with the editor undo button yet, so save the level first.

## Building

Push to GitHub and the Build workflow makes the .geode files for Windows, macOS and Android. iOS is left out of the workflow for now, because the Geode bindings do not compile for iOS yet. Pushing a tag that starts with v also publishes a release.

## Supported versions

Geometry Dash 2.2091 with Geode 6.1.0 or newer on Windows, macOS and Android. iOS is not supported yet.

## Third party code

The MP4 reader is minimp4, which is public domain. The GIF and image reader is stb_image, which is public domain. The H.264 decoder is OpenH264 from Cisco, downloaded and built from source when the mod is compiled, under the BSD license that is copied in THIRD_PARTY_OPENH264_LICENSE.txt. H.264 is a patented format. Cisco's patent coverage only applies to the binaries Cisco itself distributes, so because this mod builds the decoder from source, check the licensing rules for your situation before distributing it widely.
