# What Wyvern changes in mabur-ground's files

The code is mabur's `wyvern/ip` (our fork). One line per file here, in the commit that
changes it. Build with `MABUR_DIR` on our mabur fork: the pinned submodule is upstream's
and does not have that folder.

| File | Change | Why |
|---|---|---|
| `gs/CMakeLists.txt` | `wyvern/ip/ip_tunnel.cpp` in `maburgs`, mabur's root as include folder | IP over the link: SSH and telemetry |
| `gs/src/gs_host.h` | member `ip`, null when there is none (the browser build) | the same |
| `gs/src/gs_core.cpp` | received 0x71 frames to the tunnel; sends its frames in the gaps between pictures | the same |
| `gs/src/aggregator.cpp` | our 0x70, heard by our other card, counts as our own | the loss count stays right |
| `gs/src/main.cpp` | opens the tunnel when `WYVERN_IP` is set | the same |
| `gs/src/{vrx_controller.h,vrx_controller.cpp,vrx_cfg.h,config.h,config.cpp,gs_core.cpp}` | `link.refresh_feedback_ms` (0 = off) | at weak signal the request for a keyframe got lost too, and the next one went 50 ms later |
| `gs/src/{refresh_requester.h,config.h,config.cpp,gs_core.cpp}` | `link.refresh_retry_ms` (300, as before) | a keyframe lost on the way was asked for again only after 300 ms: the picture stood still |
| `gs/src/{ladder_controller,config}.{h,cpp}`, `gs/src/gs_core.cpp` | `link.rate_cap_headroom`, `link.rate_cap_ms` (off by default) | no faster speed than the night or heat bitrate needs |
| `gs/src/{dot11,radio_frontend,config}.{h,cpp}`, `gs/src/main.cpp` | `radio.hw_ack` (off by default), mabur's `mabur/ack_link.h` | the radio chips repeat a lost packet by themselves, as APFPV's do |
| `gs/src/xtal_track.h` (new), `gs/src/{radio_frontend,config}.{h,cpp}`, `gs/src/main.cpp` | `radio.xtal_cap`, `radio.xtal_track` (off by default), several steps at once | this radio's crystal follows the drone's as they warm up: needed at 10 and 5 MHz |
| `gs/src/{ladder_controller,config}.{h,cpp}` | `link.rssi_floor_dbm`, `link.floor_margin_db`, `link.floor_ms` (off by default) | a weak signal takes the speed down at once, before the pictures are lost |
| `gs/src/narrow_ctl.h` (new), `gs/src/{gs_core,vrx_controller,radio_frontend,channel_core,config}.{h,cpp}`, `gs/src/link_card.h` | `[link.narrow]` (off by default), verb `narrow auto\|0\|10\|5` on the config port | the ground's half of the 10 and 5 MHz switch, tested together with the camera's in `tests/test_narrow_ctl.cpp` |
