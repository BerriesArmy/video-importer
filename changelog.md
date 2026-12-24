# v0.2.0

Added video. MP4, M4V and MOV files with H.264 video can now be imported, decoded inside the mod, and turned into the same frame by frame pixel art as GIFs. Frames are sampled at the frame rate from the settings, long videos stop at the maximum frame count, and the import window shows reading progress. The file picker lists videos first. Videos with other codecs give a clear message, and portrait phone videos may come in sideways for now.

Built against Geode 6.1.0, which changed the memory layout of some cocos2d-x types, so it needs Geode 6.1.0 or newer. The MP4 box ids have an explicit unsigned type so the Windows build compiles. Each import step is written to the Geode log so a crash report shows where it stopped. The import window now counts placed objects instead of chunks. Imports respect the editor's 40000 object limit, subtract objects already in the level, and no longer tell the game to skip its own limit check. Placement now adapts the number of objects per call to how slow the editor is, keeps each call to a few milliseconds, spends only a small and shrinking share of each frame, has an Import speed setting and a time left estimate, optionally hides the editor view while objects go in, and the Geode log records call time, frame time, the editor's object count and memory every 500 objects. The two buttons in the import window no longer overlap.

# v0.1.2

Updated for Geometry Dash 2.2091 and Geode 6.0.0. The file picker now uses Geode's new path type, and the mod targets the new game version on Windows, macOS and Android.

# v0.1.1

Moved the Video button so it no longer covers Ignore Damage. Single pictures now use a shared color palette and a larger grid, so they come out much sharper, and they hold for a set number of seconds instead of ending right away. The window after import shows the length and object count. Imports respect the editor object limit and are cut short with a warning when they would go over. Added hide ground, disable controls and a black background that also hides the ground, using the real Options trigger properties. Loop and end level now switch each other off. The end trigger is also placed at the end of the video, and the default video size is smaller.

# v0.1.0

First release. Imports GIFs, single images and folders of PNG, JPG or BMP frames. Builds a pixel grid with one color channel per block and plays it frame by frame with spawn triggers that only change blocks that differ. Adds a Video button to the editor pause menu and an options window for hiding the player, keeping the video on screen, looping, ending the level and a black background.