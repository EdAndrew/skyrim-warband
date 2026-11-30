Skyrim Warband - member portraits
=================================

The profile panel (F1 > Skyrim Warband > Organisation / Roster, select a member)
shows a portrait for each member at 96 x 96 pixels.

File name:   <member id>.png   or   <member id>.svg
             e.g. sofia.png, serana.png, lydia.svg
             The member id is the "id" in
             SKSE/Plugins/SkyrimWarband/presets/default/members.json (lower case).
             If both exist, the .png is used.
Format:      square image; 256 x 256 recommended (it is scaled down to 96 x 96).
             PNG with or without transparency, or SVG.
Location:    Data/Interface/SkyrimWarband/portraits/
             With Mod Organizer 2 you can put the files in any mod that provides
             this folder, e.g. a separate "Skyrim Warband - Portraits" mod.

Without a file the panel draws a framed placeholder with the member's initial
and rank badge.

The folder is checked once per member per game session: after adding or
renaming a file, restart the game to see it.

_spike.png and _spike.svg are test images used by the developer spike page;
do not delete them.
