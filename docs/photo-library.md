# Photo Library withdrawn

Photo Library is no longer included in the production application or published
packages. Its development continues separately from `main`.

Existing originals, catalogues and annotations are not deleted by this change.
Keep `~/.local/share/rummage/photos/` (or the equivalent under `XDG_DATA_HOME`)
if you want to retain your catalogue for future local development builds.
Do not remove your source folders.

Old Photo Library tabs are ignored when restoring a session. Ordinary folder
browsing, image previews, metadata and thumbnails remain available.

Native 0.7.1 packages retire the old `rummage-photos` add-on during installation.
For NixOS, remove the former `programs.rummage.photos.enable` option from your
configuration. The `rummage-with-photos` and `rummage-photos` flake outputs no longer
exist on `main`.
