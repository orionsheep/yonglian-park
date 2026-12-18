# 永联旗舰（iPhone 17 Pro Max 旗舰画质版）

**同一份着色器、同一份资产**：iPhone 上跑的就是 Mac 最高画质引擎（`永联实测工坊/engine`）的硬件光追管线，
不是另写的「手机近似版」。Mac 与 iPhone 的画质差别只剩一个可量化的旋钮：光追传感器分辨率（档位）。

| 目录 | 内容 |
|---|---|
| `Upstream/` | `tools/sync_flagship_engine.sh` 从工坊**原样**复制的渲染源码（`src/*.hpp`）与全部着色器（`metal/`），`UPSTREAM.sha` 记录哈希与时间。**不要手改** |
| `Core/FlagshipCore.hpp` | 手机宿主差异：BLAS 分批构建立即压缩、传感器 / 输出分辨率分离、档位、与 Mac `Renderer::draw` 同序的一帧 |
| `Core/flagship.metal` | 读出：与 Mac `sensor` 内核同一条显示链（AgX LUT、测光、机构层、抖动），按输出像素采样，胶片更大时箱式降采样 |
| `Core/Stations.hpp` | 12 个固定验收机位与固定世界时间（Mac / iPhone 共用） |
| `App/` | iPhone 宿主：渲染线程、触控 / 陀螺仪 / 漫游、性能面板、发热降级、验收自动化 |
| `../tools/flagship_capture.mm` | Mac 端：同一 `Core` 同机位出图与计时（对照基准） |
| `../tools/flagship_compare.py` | 同机位并排图 + 局部放大 + SSIM / PSNR |

## 构建与安装

```bash
ios/tools/sync_flagship_engine.sh
```

```bash
ios/tools/build_flagship_assets.sh
```

```bash
cd ios && xcodegen generate --spec Flagship.yml
```

- **正式包** `YonglianFlagship`：资产打进 App（1.8 GB，USB 安装约 6 分钟）。
- **开发包** `YonglianFlagshipLite`：同一 Bundle ID，只带代码（400 KB，6 秒装机）；资产一次性拷进 App 的 `Documents/runtime`，App 优先读它：

```bash
xcrun devicectl device copy to --device <设备> --domain-type appDataContainer --domain-identifier cn.yonglian.flagship --source ios/Build/flagship/runtime --destination Documents/runtime
```

- 需要硬件光追（A17 Pro / M3 起；目标 iPhone 17 Pro Max A19 Pro）。签名带 `com.apple.developer.kernel.increased-memory-limit`。
- 着色器随包附源码、首次启动 `newLibraryWithSource` 编译（之后系统缓存）。

## 档位

| 档位 | 光追传感器 | 引擎质量 | 帧率目标 | 说明 |
|---|---|---|---|---|
| Ultra | 输出 ÷ 2（2× 时域胶片 = 原生输出） | Fine：日照阴影 + 接触遮蔽 + 空气透视 + 玻璃 / 金属 / 湖面光追 | 30 | 原始几何、原样材质、全部光追效果 |
| High | 输出 ÷ 2.5 | Fine | 60 | 同 Ultra 效果，传感器更低 |
| Balanced | 输出 ÷ 3 | Standard（无接触遮蔽、无空气透视） | 60 | 长时间导航控发热 |
| Compatibility | 输出 ÷ 4 | Quick（玻璃 / 金属改环境反射，湖面仍光追） | 60 | 旧设备 |

发热：系统温度 Serious 至少降到 High，Critical 至少降到 Balanced 并锁 30 帧；性能面板标「⚠︎ 发热降级 原档→现档」。
镜头静止 96 帧后 Mac 引擎自动停算、保留已收敛的胶片（只剩测光与读出），手机静止时几乎不耗 GPU。

## 操作

单指拖：转向；双指拖：平移；捏合：前后。底栏：机位（12 个验收机位循环）· 档位 · 漫游（再点高速 30 m/s，再点关闭；任何触摸即接管）· 体感（陀螺仪环顾）· 面板。

## 验收自动化（启动参数，`devicectl device process launch … -- -FLCapture 160` 之类）

| 参数 | 作用 | 输出（App 的 Documents，`devicectl device copy from` 取回） |
|---|---|---|
| `-FLTier 0..3` | 初始档位 | |
| `-FLCapture 帧数` | 逐机位、固定世界时间静止累积截图 | `captures/<档位>/<机位>.png`、`timing.csv` |
| `-FLBench 秒数` | 逐机位镜头小幅摆动（时域累积不停算）计时 | `bench/<档位>.csv`：平均 FPS、1% Low、P95 / P99 帧时间、GPU、CPU、内存、温度 |
| `-FLSoak 分钟` | 持续漫游（每分钟切常速 / 高速），每秒一行 | `bench/soak.csv` |

Mac 端同机位：

```bash
ios/Build/flagship/flagship_capture --data ios/Build/flagship/runtime --shaders ios/Build/flagship/shaders --out <目录> --size 1320x2868 --divisor 1 --quality 3 --frames 200
```

## 新增园区模型的自动同步

建模方在工坊里重建 / 扩园后，工坊的 `build/runtime`（`models.json`、`points.yv`、`indices.yi`、`optics.ym`、`surface.astc`、烘焙光照等）与 `engine/` 同步变化。手机这边：

1. `sync_flagship_engine.sh` —— 引擎源码与着色器跟上（`Item` / `Material` 布局、新材质特征位都随源码走）；
2. `build_flagship_assets.sh` —— 只克隆有变化的文件（`cmp` 比较，APFS 克隆不占空间），写 `runtime.manifest`；
3. 重新打包或 `devicectl device copy to` 覆盖 `Documents/runtime`。

不需要重新减面、重新烘焙或重新调参；园区布局、材质、光照都由工坊产出决定。资产与源码必须同一时刻取（`models.json` 的 `version` 不符时引擎会拒绝载入）。
