# P4 性能基线与验收单

先在未优化版本上建档（A），再跑候选版本（B）。分开回答两个问题：本机搬一帧要多少钱？同样的远程工作负载下，真实客户端有没有改善？微基准不包含解码、锁竞争、消息排队、绘制，也不能证明 README 中与 RDCMan 的比较。

## 1. 不连服务器的校准

在仓库根目录运行。无需 Qt、FreeRDP，不加入默认 CTest。Windows 用 x64 VS Developer PowerShell：

```powershell
New-Item -ItemType Directory -Force build/perf | Out-Null
Push-Location build/perf
cl /nologo /EHsc /O2 /std:c++20 /I../../src ../../tests/perf/frame-copy.cpp ../../src/common/rdp/RdpSessionViewBehavior.cpp /Fe:frame-copy.exe
.\frame-copy.exe
Pop-Location
```

Linux/macOS：

```sh
mkdir -p build/perf
c++ -O2 -std=c++20 -Isrc tests/perf/frame-copy.cpp src/common/rdp/RdpSessionViewBehavior.cpp -o build/perf/frame-copy
build/perf/frame-copy > build/perf/calibration.csv
```

每个分辨率预分配两块应用帧，预热 10 帧，测量 100 次整帧 copy + `consumeFrame`，输出每帧字节数、两块 vector 的 capacity 总和、耗时中位数/P95。字节数不含模拟 FreeRDP 源帧及其他进程内存。退出码非零表示校验失败。保留 CSV；共享 CI 不设绝对微秒门槛。这是固定的整帧参照，改成脏区后也不要把它当作产品帧路径的实测值。

## 2. Windows 实机：开测条件

- [ ] A/B 各记 `git rev-parse HEAD`，工作树干净。相同 x64 MSVC、vcpkg/FreeRDP 版本；记录 CPU、RAM、Windows 版本、电源模式、显示器刷新率及 DPI。
- [ ] 在 VS Developer prompt 配好 Ninja、预设指向的 vcpkg。两版各运行 `cmake --preset msvc-debug-test`、`cmake --build --preset msvc-debug-test`、`ctest --preset msvc-debug-test --output-on-failure`；正确性用 Debug，**采样另用 Release**：`cmake --preset msvc-release`、`cmake --build --preset msvc-release`。Qt 改用 `msvc-release-qt` 配置与构建，单独建档，不混算。
- [ ] 固定测试服务器、网络（记录 RTT）、色深/编解码、实际协商桌面尺寸、缩放、可见窗口大小；用无敏感数据的测试账号。准备同一份滚动文档/本地播放素材和定时输入回放，记录版本、节奏、时长。多标签需要互不顶掉的独立会话。
- [ ] 排除后台下载、更新检查和其他负载。每轮重启客户端，连接后先跑相同场景预热 30 s。A/B 交替，**每个组合至少各 5 轮**；实验中断、掉线、分辨率不符或采样不足，标记无效并重跑。

| 场景（两个版本使用相同回放） | 观察重点 |
| --- | --- |
| 1 个 1080p 空闲桌面，关闭时钟动画 | 空闲 CPU、稳态 private bytes |
| 1 个 1080p 文档，固定位置每秒输入 5 字；另跑固定速率滚动 | 小更新 CPU、字符完整、无拖影 |
| 1 个 4K 桌面，全屏循环同一段 30 fps 视频 | 大面积更新 CPU、画面流畅度；不得靠少呈现帧省 CPU |
| 4 个 1080p 标签均播放，1 个可见；随后逐一切回 | 隐藏标签成本、private bytes 峰值、切回首张完整画面 |
| 4K → 1080p → 断线 → 重连 → 关标签，重复 10 次 | 末帧保留、恢复尺寸、全部关闭后回到空窗口的内存走势 |

用第二个 PowerShell 通过 `Get-Process RdpBox*` 确认目标 **PID**。在回放开始采样段时执行（目录须存在，每轮一个新文件）：

```powershell
.\tests\perf\sample-process.ps1 -ProcessId 1234 -Csv build/perf/A-mfc-idle-01.csv
```

默认约每秒一行、共 60 行；长生命周期场景用 `-Samples` 覆盖，记录动作发生秒数。CPU 是进程 CPU 时间增量 / 实际墙钟间隔，**100% = 一个逻辑核**，可超过 100%。`private_bytes` 是私有提交量，`working_set_bytes` 是驻留量；先取每轮 CPU 均值、私有提交量中位数与采样峰值，再取各轮中位数进行 A/B 比较。一秒采样看不到瞬时峰值。空窗口也采一轮作内存参照，不把分配器保留内存直接判为泄漏。

## 3. 判定与交付

- **硬门槛**：相关测试全绿；两端手测连接/重连、断线末帧、调整尺寸、切页、快速输入及关闭无卡死、黑屏、残影、丢键或旧会话帧。CPU 降但帧数或响应变差，不算通过。
- **先约定指标再改代码**：例如 P4-2 主指标为小更新场景 CPU；P4-4 主指标应为请求入队到 worker 应用的 P95 延迟，而非进程 CPU。后者需在 A/B 同位置用单调时钟配对时间戳（不记键值）；帧数需同一回放段统计实际呈现数。以上两项采样脚本不提供，缺少目标证据记「待测」。
- **初始预算（建议，不是已有 SLA）**：先复跑 A/A，取各轮主指标的最大值减最小值为噪声带。目标改善须超过噪声带；非目标场景 CPU 均值、private bytes 峰值若恶化超过 `max(A 的 10%, 对应指标的 A/A 噪声带)`，拒收或明确批准取舍（如 staging 增一帧）。噪声带大于预期收益时不判通过，先稳定环境。关闭后私有量随循环持续上涨则抓堆快照排查。
- **交付记录**（每个前端、场景各一行）：`A/B SHA | 环境/回放 ID | 有效轮数 | 原始 CSV 路径 | 主指标及单位 A→B | A/A 噪声带 | CPU/内存/呈现数 | 功能检查 | 通过/拒收/待测及原因`。保存原始样本，不提交账号、远端地址、键入内容或桌面截图。比较 RDCMan 需另跑同机同场景、相同会话数和相同资源口径，否则不外推。
