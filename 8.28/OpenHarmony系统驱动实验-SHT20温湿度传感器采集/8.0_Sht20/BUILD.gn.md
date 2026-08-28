# BUILD.gn

OpenHarmony GN 编译脚本。将 `Sht20.c` 与 `src/hal_bsp_sht20.c` 编成静态库 `Sht20`，并指定 LiteOS、CMSIS、WiFi IoT 接口以及本地 `include` 头文件路径。

```gn
static_library("Sht20")
{
    sources =[
        "Sht20.c",
        "src/hal_bsp_sht20.c"
    ]
    include_dirs = [
        "//utils/native/lite/include",
        "//kernel/liteos_m/components/cmsis/2.0",
        "//base/iot_hardware/interfaces/kits/wifiiot_lite",
        "include"
    ]
}
```
