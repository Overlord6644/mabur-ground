# Wyvern

Our branch of mabur-ground, for the Eachine Sphere Link (RK3566, RTL8812EU).
mabur-ground is gilankpam's; everything of ours is in this folder, and what we
change in the other files is listed in [HOOKS.md](HOOKS.md).

We use `maburgs` only. The picture, the HUD and the menu are kestrel-gnd's
(fpvOS), which reads maburgs' shared memory ring, so `maburplay` is not installed.

- `build.sh test`: mabur-ground's tests on the PC.
- `update.sh`: rebase on upstream, build, run the tests.
