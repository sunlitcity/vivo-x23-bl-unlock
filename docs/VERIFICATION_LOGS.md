# Real-device Verification Logs (Serial Redacted)

BL Unlock contributor: `kimik3.2flash`. Logs were captured from the real vivo X23 (`PD1809`/`V1809A`); serial `REDACTED_SERIAL` replaces the device serial number.

## stageB_final_verification.log

```text
$ <YOUR_TOOLKIT_DIR>\tools\platform-tools\adb.exe -s REDACTED_SERIAL reboot bootloader
[rc=0]
[stdout]
[stderr]

$ <YOUR_TOOLKIT_DIR>\tools\platform-tools\fastboot.exe -s REDACTED_SERIAL getvar unlocked
[rc=0]
[stdout]
[stderr]
unlocked: yes

Finished. Total time: 0.001s


$ <YOUR_TOOLKIT_DIR>\tools\platform-tools\fastboot.exe -s REDACTED_SERIAL oem device-info
[rc=0]
[stdout]
[stderr]
(bootloader) Verity mode: true

(bootloader) Device unlocked: true

(bootloader) Device critical unlocked: true

(bootloader) Charger screen enabled: true

OKAY [  0.001s]

Finished. Total time: 0.001s


$ <YOUR_TOOLKIT_DIR>\tools\platform-tools\fastboot.exe -s REDACTED_SERIAL getvar secure
[rc=0]
[stdout]
[stderr]
secure: yes

Finished. Total time: 0.001s


$ <YOUR_TOOLKIT_DIR>\tools\platform-tools\fastboot.exe -s REDACTED_SERIAL reboot
[rc=0]
[stdout]
[stderr]
Rebooting                                          OKAY [  0.000s]

Finished. Total time: 0.000s


$ <YOUR_TOOLKIT_DIR>\tools\platform-tools\adb.exe -s REDACTED_SERIAL shell getprop ro.boot.flash.locked; getprop ro.boot.vbmeta.device_state; getprop ro.boot.verifiedbootstate; getprop ro.boot.flash.locked
[rc=1]
[stdout]
[stderr]
adb.exe: device 'REDACTED_SERIAL' not found


$ <YOUR_TOOLKIT_DIR>\tools\platform-tools\adb.exe -s REDACTED_SERIAL reboot
[rc=1]
[stdout]
[stderr]
error: device 'REDACTED_SERIAL' not found


$ <YOUR_TOOLKIT_DIR>\tools\platform-tools\adb.exe -s REDACTED_SERIAL shell getprop ro.boot.flash.locked; getprop ro.boot.vbmeta.device_state; getprop ro.boot.verifiedbootstate
[rc=1]
[stdout]
[stderr]
adb.exe: device 'REDACTED_SERIAL' not found


$ <YOUR_TOOLKIT_DIR>\tools\platform-tools\adb.exe -s REDACTED_SERIAL reboot bootloader
[rc=1]
[stdout]
[stderr]
error: device 'REDACTED_SERIAL' not found



```

## verify_after_factory_reset.log

```text
$ <YOUR_TOOLKIT_DIR>\tools\platform-tools\adb.exe devices -l
[rc=0]
List of devices attached

REDACTED_SERIAL               device product:PD1809 model:V1809A device:PD1809 transport_id:2




$ <YOUR_TOOLKIT_DIR>\tools\platform-tools\adb.exe -s REDACTED_SERIAL shell getprop sys.boot_completed; getprop ro.boot.flash.locked; getprop ro.boot.vbmeta.device_state; getprop ro.boot.verifiedbootstate; getprop ro.secure; settings get global adb_enabled; getprop persist.sys.usb.config
[rc=0]
1

0

unlocked

orange

1

1

adb


$ <YOUR_TOOLKIT_DIR>\tools\platform-tools\adb.exe -s REDACTED_SERIAL reboot
[rc=0]

After normal adb reboot -> Android boot_completed = True
$ <YOUR_TOOLKIT_DIR>\tools\platform-tools\adb.exe -s REDACTED_SERIAL shell getprop sys.boot_completed; getprop ro.boot.flash.locked; getprop ro.boot.vbmeta.device_state; getprop ro.boot.verifiedbootstate; getprop ro.secure; settings get global adb_enabled; getprop persist.sys.usb.config
[rc=0]
1

0

unlocked

orange

1

1

adb


$ <YOUR_TOOLKIT_DIR>\tools\platform-tools\adb.exe devices
[rc=0]
List of devices attached

REDACTED_SERIAL	device




$ <YOUR_TOOLKIT_DIR>\tools\platform-tools\adb.exe -s REDACTED_SERIAL reboot bootloader
[rc=0]

$ <YOUR_TOOLKIT_DIR>\tools\platform-tools\fastboot.exe -s REDACTED_SERIAL getvar unlocked
[rc=0]
[stderr] unlocked: yes

Finished. Total time: 0.001s


$ <YOUR_TOOLKIT_DIR>\tools\platform-tools\fastboot.exe -s REDACTED_SERIAL oem device-info
[rc=0]
[stderr] (bootloader) Verity mode: true

(bootloader) Device unlocked: true

(bootloader) Device critical unlocked: true

(bootloader) Charger screen enabled: true

OKAY [  0.001s]

Finished. Total time: 0.001s


$ <YOUR_TOOLKIT_DIR>\tools\platform-tools\fastboot.exe -s REDACTED_SERIAL getvar secure
[rc=0]
[stderr] secure: yes

Finished. Total time: 0.001s


$ <YOUR_TOOLKIT_DIR>\tools\platform-tools\fastboot.exe -s REDACTED_SERIAL reboot
[rc=0]
[stderr] Rebooting                                          OKAY [  0.000s]

Finished. Total time: 0.000s


Final Android boot_completed after fastboot reboot = True
$ <YOUR_TOOLKIT_DIR>\tools\platform-tools\adb.exe devices -l
[rc=0]
List of devices attached

REDACTED_SERIAL               device product:PD1809 model:V1809A device:PD1809 transport_id:4




$ <YOUR_TOOLKIT_DIR>\tools\platform-tools\adb.exe -s REDACTED_SERIAL shell getprop sys.boot_completed; getprop ro.boot.flash.locked; getprop ro.boot.vbmeta.device_state; getprop ro.boot.verifiedbootstate; getprop ro.secure; settings get global adb_enabled; getprop persist.sys.usb.config
[rc=0]
1

0

unlocked

orange

1

1

adb



```

## deep_verify_bl.log

```text
================ STEP 0: 当前正常 Android 系统状态 ================
$ <YOUR_TOOLKIT_DIR>\tools\platform-tools\adb.exe devices -l
[exit code = 0]
--- stdout ---
List of devices attached

REDACTED_SERIAL               device product:PD1809 model:V1809A device:PD1809 transport_id:5



--- stderr ---


--- USB PnP (Android adb mode) ---

Status Class     FriendlyName InstanceId
------ -----     ------------ ----------
OK     USBDevice V1809A       USB\VID_2D95&PID_6001\REDACTED_SERIAL




$ <YOUR_TOOLKIT_DIR>\tools\platform-tools\adb.exe -s REDACTED_SERIAL shell getprop ro.boot.flash.locked; getprop ro.boot.vbmeta.device_state; getprop ro.boot.verifiedbootstate
[exit code = 0]
--- stdout ---
0

unlocked

orange

--- stderr ---


================ STEP 1: 通过 adb reboot bootloader 进入底层 fastboot ================
$ <YOUR_TOOLKIT_DIR>\tools\platform-tools\adb.exe -s REDACTED_SERIAL reboot bootloader
[exit code = 0]
--- stdout ---
--- stderr ---


fastboot device online = True
--- USB PnP (fastboot mode USB interface) ---

Status Class                 FriendlyName                 InstanceId
------ -----                 ------------                 ----------
OK     AndroidUsbDeviceClass Android Bootloader Interface USB\VID_18D1&PID_D00D\REDACTED_SERIAL




================ STEP 2: fastboot 多项只读交叉验证 ================
$ <YOUR_TOOLKIT_DIR>\tools\platform-tools\fastboot.exe devices
[exit code = 0]
--- stdout ---
REDACTED_SERIAL	 fastboot

--- stderr ---


$ <YOUR_TOOLKIT_DIR>\tools\platform-tools\fastboot.exe -s REDACTED_SERIAL getvar is-userspace
[exit code = 0]
--- stdout ---
--- stderr ---
getvar:is-userspace                                FAILED (remote: 'GetVar Variable Not found')

Finished. Total time: 0.001s



$ <YOUR_TOOLKIT_DIR>\tools\platform-tools\fastboot.exe -s REDACTED_SERIAL getvar product
[exit code = 0]
--- stdout ---
--- stderr ---
product: sdm710

Finished. Total time: 0.001s



$ <YOUR_TOOLKIT_DIR>\tools\platform-tools\fastboot.exe -s REDACTED_SERIAL getvar unlocked
[exit code = 0]
--- stdout ---
--- stderr ---
unlocked: yes

Finished. Total time: 0.001s



$ <YOUR_TOOLKIT_DIR>\tools\platform-tools\fastboot.exe -s REDACTED_SERIAL oem device-info
[exit code = 0]
--- stdout ---
--- stderr ---
(bootloader) Verity mode: true

(bootloader) Device unlocked: true

(bootloader) Device critical unlocked: true

(bootloader) Charger screen enabled: true

OKAY [  0.001s]

Finished. Total time: 0.001s



$ <YOUR_TOOLKIT_DIR>\tools\platform-tools\fastboot.exe -s REDACTED_SERIAL getvar secure
[exit code = 0]
--- stdout ---
--- stderr ---
secure: yes

Finished. Total time: 0.001s



$ <YOUR_TOOLKIT_DIR>\tools\platform-tools\fastboot.exe -s REDACTED_SERIAL flashing get_unlock_ability
[exit code = 0]
--- stdout ---
--- stderr ---
(bootloader) get_unlock_ability: 1

OKAY [  0.001s]

Finished. Total time: 0.001s



--- 等待 6 秒后重复查询 unlocked（确认不是一次性缓存返回） ---
$ <YOUR_TOOLKIT_DIR>\tools\platform-tools\fastboot.exe -s REDACTED_SERIAL getvar unlocked
[exit code = 0]
--- stdout ---
--- stderr ---
unlocked: yes

Finished. Total time: 0.001s



--- fastboot getvar all 完整变量列表 ---
$ <YOUR_TOOLKIT_DIR>\tools\platform-tools\fastboot.exe -s REDACTED_SERIAL getvar all
[exit code = 0]
--- stdout ---
--- stderr ---
(bootloader) hw-revision:10001

(bootloader) unlocked:yes

(bootloader) off-mode-charge:1

(bootloader) charger-screen-enabled:1

(bootloader) battery-soc-ok:yes

(bootloader) battery-voltage:4249

(bootloader) version-baseband:

(bootloader) version-bootloader:

(bootloader) erase-block-size: 0x1000

(bootloader) logical-block-size: 0x1000

(bootloader) variant:SDM UFS

(bootloader) partition-type:fsc:raw

(bootloader) partition-size:fsc: 0x20000

(bootloader) partition-type:fsg:raw

(bootloader) partition-size:fsg: 0x200000

(bootloader) partition-type:modemst2:raw

(bootloader) partition-size:modemst2: 0x200000

(bootloader) partition-type:modemst1:raw

(bootloader) partition-size:modemst1: 0x200000

(bootloader) partition-type:ALIGN_TO_128K_2:raw

(b
```
