# Modified, unofficial build

This branch is BestClient Light (https://github.com/BestProjectTeam/BestClient-Light,
commit 70441ae) with local changes. It is not the original software and is not
made or supported by the BestClient authors. See license.txt.

Changes: avoid for freeze and death tiles (`tc_avoid*` settings), a touch button,
laser unfreeze
(`tc_unfreeze*` settings), fast input enabled by default,
hidden Android system bars, an arm64 APK workflow.

## Updates

CI signs every build with `scripts/android/mod/bcavoid.jks`, so a new APK of
`org.ddnet.bclavoid2` installs over the previous one. The key is public on
purpose and protects nothing: only install APKs from this repository's own
Actions runs.

## Mod settings

Settings, "Avoid Mod": avoid, laser unfreeze, hold/left/right (`tc_auto`, off
again after any movement key), title box and function list, cubes and
particles, asset packs.
