# linux-op8

OnePlus 8 / OnePlus 8 T-Mobile (SM8250 "instantnoodle" / "instantnoodlep")
mainline kernel tree.

Based on **Linux 7.3.9** upstream (via the Arch Linux ARM packaging tree) with a
device-support layer on top.  Each upstream bump is recorded as a baseline commit
whose tree matches the corresponding `v7.3.x-arch1` tag byte for byte, and the
device-support layer is replayed on top of it.

## Acknowledgements

The OnePlus 8 device-support layer in this tree did not start from scratch — it
was merged from, and is still heavily derived from, the work published in:

- **[Xo666/mainline-instantnoodle](https://github.com/Xo666/mainline-instantnoodle)**
  — mainline OnePlus 8 ("instantnoodle") kernel patches: device tree, EFI
  defconfig, display panel, front-camera sensor, speaker amplifier, charger,
  Type-C and tri-state-key drivers. Thank you, Xo666, for publishing this.

We carry that work forward onto newer upstream kernels, fix what breaks on the
way, and add our own fixes on top (see the commit list below). All original
SPDX copyright headers in the affected files are preserved, and the per-file
origin is recorded in the table further down.

## Layout

- `v7.3.9-arch1` — upstream Linux 7.3.9 (Arch packaging tree, real history)
- `HEAD` — OnePlus 8 support layer (12 commits on top)

## What's included (in the support commit)

| Component | File(s) | Upstream author / origin |
|---|---|---|
| Device tree | `arch/arm64/boot/dts/qcom/sm8250-oneplus-instantnoodle.dts`<br>`arch/arm64/boot/dts/qcom/sm8250-oneplus-instantnoodlep.dts` | Xiaoou `<xo666@postmarketos.org>` (postmarketOS), via [Xo666/mainline-instantnoodle](https://github.com/Xo666/mainline-instantnoodle) |
| Display panel | `drivers/gpu/drm/panel/panel-samsung-amb655x.c`<br>`drivers/gpu/drm/panel/panel-samsung-amb655uv01.c` | Caleb Connolly (postmarketOS) |
| Front camera | `drivers/media/i2c/imx471_op8.c` | Eugene Lepshy, Luca Weiss — via [Xo666/mainline-instantnoodle](https://github.com/Xo666/mainline-instantnoodle) |
| Speaker amplifier | `sound/soc/codecs/tfa9872.c` | Based on tfa9895.c (NXP), via [Xo666/mainline-instantnoodle](https://github.com/Xo666/mainline-instantnoodle) |
| Charger | `drivers/power/supply/qcom_pm8150b_charger.c` | Teguh Sobirin, via [Xo666/mainline-instantnoodle](https://github.com/Xo666/mainline-instantnoodle) |
| Power supply API | `include/linux/power_supply.h` (`POWER_SUPPLY_PROP_CHARGING_ENABLED`) | pmOS |

All original SPDX copyright headers are preserved in the source files.

## Our fixes on top of the imported support layer

- `arch/arm64/boot/dts/qcom/pm8150b.dtsi` — give the `typec@1500` node its
  `vdd-vbus-supply`, so the Type-C port can source VBUS from the charger.
- `arch/arm64/boot/dts/qcom/sm8250-oneplus-instantnoodle.dts` — drop the
  variable-voltage sink PDO (see the USB-PD note below) and reserve the
  firmware-owned `removed_mem` region so the bootloader's memory carve-out is
  not handed to the kernel allocator.
- `drivers/power/supply/power_supply_sysfs.c` — expose `charging_enabled` in
  sysfs so userspace can gate charging without a driver-private interface.
- `drivers/power/supply/qcom_pm8150b_charger.c` — program
  `FAST_CHARGE_CURRENT_CFG` from the battery info constant-charge current
  (1.5 A in the board DTS), rerun AICL after programming the input limit,
  fix the `AICL_ICL_STATUS` register name and use `regmap_update_bits` for
  the input current limit.

## `imx471` vs `imx471_op8`

Upstream gained its own `drivers/media/i2c/imx471.c` in 7.3.x, but that driver is
ACPI/CCI based and only matches Intel platforms — it has no OF match table. The
OnePlus 8 front camera needs the OF-based downstream driver, so it lives in
`drivers/media/i2c/imx471_op8.c` (`CONFIG_VIDEO_IMX471_OP8`) and both can be
built at the same time without fighting over the `sony,imx471` compatible.

## USB-PD note

The sink PDO is limited to 5 V — `PDO_VAR(5000, 5000, 3000)` — instead of
upstream's `PDO_VAR(5000, 12000, 5000)`. On the OnePlus 8 the 12 V request
cannot actually be negotiated and removing the high-voltage request makes
PD charging behave correctly on the device.

## Building (Arch)

```
makepkg -A        # cross-compile from x86_64 using clang/LLVM
```

Produces `linux-oneplus8` and `linux-oneplus8-headers` aarch64 packages.
