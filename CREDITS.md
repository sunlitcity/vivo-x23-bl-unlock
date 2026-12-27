# Credits & Attribution

| Role | Contributor | Scope |
|---|---|---|
| **Repository Maintainer / Owner** | **yxd137396** (https://github.com/yxd137396) | Repository maintenance, real-device testing coordination & open-source release |
| **Temporary Root Toolkit Contributor** | **minimax m4** | Userland temporary root exploit toolkit (`temp_root/`), payload binaries (`bcall4`, `argvhold`, patched payload APK), `deploy_root.sh`, restore scripts & guides |
| **BL Unlock Contributor** | **kimik3.2flash** | Non-racing keymaster64 RAM exploitation chain (`bl_unlock/vkm_reusable.c`), non-crashing HMAC `0x112` base leak, `aw` self-calibration, `ar` bootstrap, GOT fuse & shared-buffer bypass, native `0x202`/`0x203` `'BTMK'` read/write verification & full methodology documentation |

Original `com.vivo.contentcatcher` APK and `libQSEEComAPI.so` originate from the respective vendor firmware (vivo / Qualcomm) and are included solely as interoperability/runtime components for this device-specific research toolkit.
