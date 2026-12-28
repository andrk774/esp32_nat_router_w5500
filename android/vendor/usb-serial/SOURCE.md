Official upstream source: https://github.com/mik3y/usb-serial-for-android

Tag `3.12.0`, commit `4cb9e82cdcfa095eb2fe0b0bea9605f50bd8e2f2`.
`java/` is the unchanged upstream `usbSerialForAndroid/src/main/java/` tree.
MIT license is included in `android/assets/usb-serial-license.txt` and packaged into the APK.
The manual build generates the library's `BuildConfig.DEBUG=false`, as the Android release plugin normally does.
AndroidX annotation 1.10.0 is fetched from Google's Maven repository with a pinned SHA-256, for compile-time IntDef only; it is not bundled in the APK.

RouterBox adds its own optional receive-only screen. It neither sends serial data nor flashes firmware.
Opening a serial port may reset some boards; stop connected loads first. Device compatibility remains a hardware test.
