# Windows application icon

Derived from the actual Android release launcher icon rather than the obsolete W mark.

Sources:
- `platforms/android/app/src/main/res/drawable/ic_launcher_background.xml` (blob `add9e9f212bb401819d85fa687720c8a603a9e6b`)
- `platforms/android/app/src/main/res/drawable/ic_launcher_foreground.xml` (blob `f19c061248167a1f0df94c95662fe1aeb23f214f`)

`wanxiang.svg` retains the Android vector paths, foreground group transform and gradient stops. The adaptive icon's central 72dp of 108dp is cropped to a rounded-square Windows mask. `wanxiang.ico` contains 32-bit alpha images at 16, 24, 32, 48, 64, 128 and 256 pixels. `wanxiang.png` is the corresponding 256px PNG for other clients.

The existing Windows RC resources and NSIS installer use `wanxiang.ico`. Chinese/ASCII and maintenance status icons retain their functional meanings. Android artwork is unchanged.
