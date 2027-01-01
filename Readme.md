# platctl

通用的 Windows 硬件平台命令行工具（`platctl.exe`）与跨平台公共 IOCTL 头文件（`include/`）。

## 支持的设备接口

- `include/plat_rtc_ioctl.h` — `GUID_DEVINTERFACE_PLAT_RTC`（硬件 RTC 状态、读写时间与温度，如 `rx8900`）
- `include/plat_sfc_ioctl.h` — `GUID_DEVINTERFACE_PLAT_SFC`（SPI NOR Flash 信息与只读读取，如 `hisi0343`）
- `include/plat_scmi_ioctl.h` — `GUID_DEVINTERFACE_PLAT_SCMI`（ARM SCMI v2 邮箱信息、传感器与原始命令，如 `hisi0351`）
- `include/plat_i2c_ioctl.h` — `GUID_DEVINTERFACE_PLAT_I2C`（I2C 控制器信息、总线扫描与原始读写传输）
- `include/plat_spi_ioctl.h` — `GUID_DEVINTERFACE_PLAT_SPI`（SPI 控制器信息、片选探测与全双工传输）

驱动仓（如 `hi1620-plat`、`rx8900`）编译时会直接引用同级目录 `platctl/include/` 下的头文件。

## 权限模型（`asInvoker` 最小权限分离）

`platctl.manifest` 使用 `asInvoker`，不会在启动时强制弹出 UAC 提权，而是由底层驱动的设备 ACL 与 IOCTL 访问掩码控制权限：

- **普通已认证用户（无需管理员权限）**：
  - `platctl info`（枚举设备并查询只读 RTC / SCMI 信息；SFC / I2C / SPI 诊断接口仅限管理员，非管理员下会友好提示需要管理员权限）
  - `platctl rtc status`、`platctl rtc get`
  - `platctl scmi info`、`platctl scmi sensors`、`platctl scmi read <sensorId>`
- **需要管理员权限（在提升后的终端中运行）**：
  - `platctl rtc set <YYYY-MM-DD> <HH:MM:SS>`
  - `platctl scmi raw <protoHex> <msgHex> [txHex...]`
  - `platctl sfc info`、`platctl sfc read <offset> <length> [out.bin]`
  - `platctl i2c info [-i N]`
  - `platctl i2c scan [-i N | --all] [--speed HZ] [--range START-END]`
  - `platctl i2c xfer [-i N] <addrHex> <rxLen> [txHex...] [--speed HZ]`
  - `platctl spi info [-i N]`
  - `platctl spi scan [-i N | --all] [--speed HZ] [--mode 0..3] [--cs START-END]`
  - `platctl spi xfer [-i N] <cs> <txHex...> [--speed HZ] [--mode 0..3]`
  - `platctl spd [-i N] [--addr HEX] [--dump FILE] [--speed HZ]`
  - `platctl sfp [-i N] [--addr HEX] [--dump FILE] [--speed HZ]`
  - `platctl ec [info] [-i N] [--addr HEX] [--speed HZ]`（严格只读的华为擎云 W510 兼容 EC 状态探测，默认地址 `0x38`、速率 `100000` Hz；注：W510 EC 1.22 在 `ExitBootServices` 后会以 `errFlag=0x40` 锁定部分 BIOS 专用字段，工具会区分并标注 `OS-locked`）

若普通用户执行需要管理员权限的命令，遇到 `ERROR_ACCESS_DENIED (5)` 时会输出明确的提权提示。

## Quick Start

```cmd
platctl info
platctl rtc status
platctl rtc get
platctl scmi info
platctl scmi sensors
platctl scmi read 0
```

管理员终端下可执行写操作、原始 SCMI、SPI Flash 读取与 I2C / SPI 诊断命令：

```cmd
platctl rtc set 2026-01-01 12:00:00
platctl sfc info
platctl sfc read 0x0 256
platctl sfc read 0x0 0x10000 dump.bin
platctl scmi raw 0x10 0x00
platctl i2c info
platctl i2c scan --all
platctl i2c scan -i 0 --range 0x03-0x77 --speed 100000
platctl i2c xfer -i 0 0x32 4 0x00
platctl spi info
platctl spi scan --all
platctl spi scan -i 0 --cs 0-3 --mode 0 --speed 1000000
platctl spi xfer -i 0 0 9F 00 00 00
platctl spd
platctl spd -i 2 --addr 0x52 --dump dimm0.spd
platctl sfp
platctl sfp -i 3 --dump sfp0.bin
platctl ec
platctl ec info -i 3 --addr 0x38 --speed 100000
```

有多台同类设备时，用 `--index N`（或 `-i N`）指定序号（默认 `0`）。

## 编译

仅需 VS 2022/2026 + Windows SDK（不需要 WDK）：

```powershell
msbuild platctl.sln /p:Configuration=Release /p:Platform=ARM64
```

## 离线单元测试（`tests/`）

`tests/test_platctl.c` 对所有共享 IOCTL 头文件布局（含多头文件联合编译与静态尺寸/偏移断言）、`platctl_parse.h` 中的纯 C 解析/CRC-32/定点格式化逻辑、`platctl_spd.h` 中的 DDR4 (EE1004) / DDR3 SPD CRC-16 与解码逻辑、`platctl_sfp.h` 中的 SFF-8472 / SFF-8636 SFP/QSFP 校验与 DDM 解码逻辑，以及 `platctl_ec.h` 中的只读 EC 帧封装、SMBus CRC-8 PEC 校验与响应解码逻辑进行离线验证。

Linux（x86_64 原生 + ARM64 QEMU user-mode）：

```bash
make -C tests test
make -C tests test-arm64
make -C tests clean
```

Windows（MSVC 开发者命令行，`/std:c11 /W4 /WX`）：

```cmd
cd tests
nmake /f Makefile.nmake test
nmake /f Makefile.nmake clean
```

## 开源协议

`MIT`，详见 [LICENSE](LICENSE)。
