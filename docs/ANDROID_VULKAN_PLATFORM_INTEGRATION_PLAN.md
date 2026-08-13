# Leisure Engine Android（Vulkan）平台接入方案

> 状态：Proposed<br>
> 日期：2026-08-12<br>
> 范围：方案设计，不包含本轮代码实现

## 1. 结论摘要

Android 接入采用“原生宿主 + NDK C++ 主体 + Vulkan 唯一图形后端”的路线。首版使用 `NativeActivity` 与 NDK 自带的 `android_native_app_glue` 驱动应用生命周期和输入队列，不依赖 GLFW，也不在 APK 中引入 D3D12、Metal、桌面 ImGui 后端或 Slang 编译器。

核心决策如下：

| 主题 | 决策 |
| --- | --- |
| Android 宿主 | 首版使用 `NativeActivity` + `android_native_app_glue`；平台层保留以后迁移到 GameActivity 的边界 |
| 图形后端 | 只编译 Vulkan，Android 构建不出现其他 RHI 后端 |
| 首版 ABI | `arm64-v8a` |
| Android 基线 | 建议 `minSdk 33`，运行时要求 Vulkan 1.3 和引擎实际使用的完整特性集合 |
| SDK/NDK | 只安装在开发者机器或 CI 工具缓存中，绝不提交到 Git；仓库只保存版本声明、检查和安装脚本 |
| 资源 | APK assets 中保存版本化资源包；首次运行按清单原子解包到应用内部目录，以兼容现有文件系统加载器 |
| Shader | 开发机上离线产出 SPIR-V 和反射元数据；Android 运行时不编译 Slang、不链接 Slang 编译器运行时 |
| 窗口与生命周期 | `ANativeWindow` 可反复 attach/detach；丢失 surface 时暂停呈现，但不销毁整个 Engine/World |
| 输入 | 新增 Touch 设备和平台无关的 Gesture Recognizer，接入现有 Input Action/Context/Capture 流程 |
| 手势 | Tap、Double Tap、Long Press、Drag、Swipe、Pinch、Rotate；支持多指、取消和 UI 指针捕获 |
| UI | Retained Runtime UI/Overlay UI 支持触控；Android 首版禁用 ToolUI/ImGui GLFW 路径 |
| 帧节奏 | 首版使用 Vulkan FIFO；稳定后评估 Android Frame Pacing/Swappy，单独管理其依赖 |

这条路线尽量复用现有引擎的公开抽象，同时把 Android 特有类型限制在平台私有实现中。公开 API 不暴露 `ANativeWindow*`、`VkSurfaceKHR`、`AInputEvent*` 等平台或后端原生类型。

## 2. 目标与非目标

### 2.1 目标

1. 从干净仓库开始，开发者安装本地 Android 工具链后，可以构建、安装和运行 Android 示例。
2. SDK、NDK、JDK、CMake 二进制、Gradle 缓存和签名材料均不进入 Git。
3. Android 包只包含 Vulkan 渲染路径，并能正确处理旋转、前后台切换、surface 重建和窗口尺寸变化。
4. 点击、双击、长按、拖拽、滑动、双指缩放和旋转手势进入现有 Input System，而不是形成独立的 Android 输入旁路。
5. Runtime UI 与 Gameplay Input 使用同一套触控数据、捕获规则和坐标约定。
6. Shader 和资源在无运行时编译器、无任意 APK 文件路径的条件下可加载。
7. 方案可被自动化测试，并明确物理设备的兼容性门槛。

### 2.2 非目标

- 不支持 OpenGL ES。
- 不在 Android 构建中支持 D3D12 或 Metal。
- 首版不支持 `x86_64` 模拟器作为正式交付 ABI；模拟器只可用于非 GPU 主路径调试。
- 首版不提供 Android 原生 Java/Kotlin UI、编辑器和桌面 ToolUI。
- 首版不承诺 Vulkan 1.0/1.1 旧设备或任意低端 GPU。
- 首版不提供 Android 端 Shader 热重载或 Slang 运行时编译。
- 首版不解决软键盘、IME composition 和复杂文本编辑；保留后续 JNI/GameActivity 扩展点。
- 不把 Android SDK、NDK 或下载后的第三方二进制复制到仓库。

## 3. 当前实现基线与主要缺口

以下判断以当前仓库为准，是后续实施时必须优先处理的真实约束。

### 3.1 构建与平台层

- `cmake/LeisureRHIBackends.cmake` 尚未显式区分 Android；必须在通用 `UNIX` 分支之前增加 Android 分支，并强制只启用 Vulkan。
- `engine/CMakeLists.txt` 当前总是编译桌面 GLFW window，并在 UNIX 上定义桌面平台宏；Android 需要单独的 source set 和依赖集合。
- 当前 ToolUI/ImGui 路径依赖 GLFW backend；Android 首版必须在配置阶段关闭，而不是构建出一个运行时才失败的路径。
- 根构建会配置和链接 Slang。Android 交叉编译必须把“主机上的 Shader 构建工具”和“目标设备运行库”拆开。
- 编辑器、桌面 examples 和桌面测试可执行程序不应进入 Android application 构建图。

### 3.2 Vulkan

- `vulkan_rhi_swapchain.cpp` 已有 Android 分支占位，但尚未创建 `VkAndroidSurfaceKHR`。
- `vulkan_rhi_device.cpp` 仍直接依赖 GLFW 来获取 instance extensions，Android 上无法使用。
- 当前 physical device/logical device 的选择发生在 presentation surface 可用之前，无法可靠验证 present queue。Android 需要让设备初始化感知“可呈现 surface”。
- 当前 swapchain 的 out-of-date 结果以普通失败返回，调用端可能把旋转或 surface 变化当成致命帧失败。Android 必须区分“可恢复重建”和“不可恢复错误”。
- 当前 Vulkan 能力要求较高，包括 Vulkan 1.3、dynamic rendering、synchronization2、timeline semaphore、descriptor indexing 和 buffer device address 等。它们必须形成明确的 Android device profile 和启动诊断。
- 当前内置 PBR Shader 的 push constant 数据达到 256 bytes，而 Vulkan 规范只保证较低的最小值。首版可以把 `maxPushConstantsSize >= 256` 设为显式门槛，但广泛设备支持前应将大块瞬态数据迁移到 per-frame uniform/storage buffer。

### 3.3 资源与 Shader

- `RuntimePaths::Discover` 和 ResourcePaths 当前主要基于桌面文件系统。
- Android APK assets 不是普通可枚举、可随机访问的文件系统路径，不能直接把 `engine://`、`game://` 映射到 APK 内的字符串路径。
- Renderer 当前可读取 `.slang`、相邻 `.spv`，并使用 Slang 反射。Android 目标不应为了读取反射而携带完整 Shader 编译器依赖。

### 3.4 Input 与 UI

- `InputDeviceType` 当前只有 Keyboard 和 Mouse。
- Input binding 当前覆盖 key、mouse button、position、delta 和 scroll，没有 touch/gesture binding。
- capture state 只有 keyboard/mouse 语义。
- Retained UI 的指针模型已经具备 `Touch` kind、pointer id 和 Down/Move/Up/Cancel，这是可以复用的基础。
- Overlay 输入适配目前只从 mouse device 构造单指针帧，需要改成同时处理多点触控并保留 pointer id。

## 4. 总体架构

Android 接入分为四层：

```text
Android OS / NativeActivity
  ├─ Lifecycle commands ───────────────┐
  ├─ AInputQueue / MotionEvent ────────┤
  ├─ ANativeWindow / density / insets ─┤
  └─ AAssetManager / app directories ──┤
                                        v
AndroidPlatformHost + AndroidWindow（平台私有）
  ├─ attach/detach presentation surface
  ├─ normalize touch/key events
  ├─ map app files/cache/assets
  └─ decide when Engine::Tick may run
                                        v
Engine 公共抽象
  ├─ IWindow / RHINativeSurface
  ├─ InputSystem / TouchDevice / GestureRecognizer
  ├─ ResourcePaths / packaged asset staging
  └─ Runtime UI pointer routing
                                        v
Vulkan RHI
  ├─ VkInstance + VkAndroidSurfaceKHR
  ├─ physical device + present queue selection
  ├─ swapchain recreation
  └─ SPIR-V + serialized reflection metadata
```

边界规则：

1. `android_main` 和 Android glue 只负责宿主循环与系统事件转发，不承载 gameplay 逻辑。
2. `AndroidWindow` 实现 `IWindow`，但 `ANativeWindow*` 只保存在私有实现或不透明 native handle 中。
3. RHI 获取 backend-neutral 的 native surface 描述；只有 Vulkan backend 将它转换为 `VkAndroidSurfaceCreateInfoKHR`。
4. Touch normalization 属于平台层，手势识别和 action 映射属于 Input System，因此未来接入 iOS 或其他触屏平台可复用。
5. Activity 销毁、surface 销毁、应用暂停和引擎退出是四种不同状态，不能混为一个 `Shutdown`。

## 5. 工具链和仓库边界

### 5.1 建议基线

首版建议基线如下，具体完整版本号在开始实施时写入单一、可跟踪的版本文件，所有脚本和 Gradle 配置从该文件或其生成结果读取：

| 工具/平台 | 建议 |
| --- | --- |
| Host OS | Windows、macOS、Linux 均可；首个落地环境可先完成 Windows |
| JDK | 17 |
| Android Gradle Plugin | 选择实施时已验证的稳定版本并固定，禁止动态版本 |
| Gradle | 使用与所选 AGP 匹配的 wrapper 版本并提交 wrapper 配置 |
| compileSdk / targetSdk | 36；target SDK 是发布策略，需定期随 Google Play 要求复核 |
| minSdk | 33 |
| NDK | r29 stable，`ndkVersion` 固定完整 revision |
| CMake | 固定一个 Android SDK 可安装且不低于项目要求 3.26 的版本 |
| ABI | `arm64-v8a` |
| Vulkan | API 1.3 + Leisure Engine Android device profile |

截至本文日期，Google Play 对 2026-08-31 起的新应用和更新要求 target API 36。此项会随发布规则变化，不应把 target SDK 误当成引擎渲染能力门槛。

`minSdk 33` 是首版的工程取舍：它缩小生命周期和兼容性验证范围，但不表示所有 Android 13 设备都满足 Vulkan 1.3 device profile；manifest 筛选和运行时 feature/limit 检查仍然是硬要求。后续如需降低 minSdk，必须先完成 feature fallback 设计，不能只修改 manifest 数字。

### 5.2 Git 中应保存的内容

- Gradle wrapper scripts、wrapper properties，以及项目认可的 wrapper JAR。
- Android manifest、Gradle/AGP 配置、CMake 接入文件。
- SDK/NDK/CMake/JDK 的版本声明。
- `bootstrap`、`doctor`、`build`、`install`、`log` 等工具脚本。
- Shader/asset 打包规则和确定性 manifest 格式。
- 必要的 Android 原生源代码、图标和应用配置。

### 5.3 Git 中禁止保存的内容

- Android SDK、NDK、platform-tools、Build Tools、CMake 和 JDK 安装目录。
- `local.properties`、用户级 Gradle 配置和机器绝对路径。
- `.gradle/`、`.cxx/`、Android Studio 本地状态、APK/AAB 和中间构建目录。
- 下载缓存、解压缓存、设备日志和符号上传临时目录。
- keystore、签名密码、service account、上传证书和任何发布凭据。

实施时应更新 `.gitignore` 覆盖这些路径；本方案阶段不修改它。

### 5.4 手动安装流程

文档应给开发者两种入口：Android Studio 和 command-line tools。

Android Studio 路线：

1. 安装 Android Studio，并使用其 bundled JBR 17 或受支持的外部 JDK 17。
2. 在 SDK Manager 安装固定的 SDK Platform、Build Tools、Platform Tools、NDK side-by-side 和 CMake。
3. 在未跟踪的 `android/local.properties` 中设置 `sdk.dir`，或设置 `ANDROID_HOME`。
4. NDK 由 Gradle `ndkVersion` 选择，不依赖已废弃的 `ndk.dir`。
5. 运行 `tools/android/doctor` 检查版本、许可证、Vulkan 工具和 host Slang 工具。

命令行路线：

1. 安装 Google Android command-line tools。
2. 使用 `sdkmanager --list` 确认版本声明中的 package 可用。
3. 使用 `sdkmanager` 安装脚本列出的精确 packages。
4. 显式查看并接受 Android licenses。
5. 运行相同的 doctor 和构建命令。

### 5.5 一键安装工具设计

后续提供：

```text
tools/android/
  bootstrap.ps1
  bootstrap.sh
  doctor.py
  build.ps1 / build.sh
  deploy.ps1 / deploy.sh
```

`bootstrap` 的行为约束：

1. 默认优先发现 Android Studio 已安装的 SDK、JBR 和 `sdkmanager`。
2. 支持 `--sdk-root <outside-workspace-path>`；默认建议放在用户应用数据目录，而不是仓库中。
3. 可选 `--download-commandline-tools` 从 Google 官方地址下载固定版本并校验 SHA-256；下载目标也必须在仓库外。
4. 按版本清单安装固定 package，不使用 `latest`、`+` 或未固定 preview。
5. 默认不静默接受 licenses；`--accept-licenses` 必须是开发者显式选择，并显示许可交互。
6. 幂等执行：已安装且 checksum/版本正确的组件不重复下载。
7. 生成或更新未跟踪的 `android/local.properties`，不默认修改全局环境变量。
8. 支持 corporate proxy、已有离线 SDK 和 `--offline` 检查模式。
9. 完成后运行 `doctor`，输出每个组件的发现路径、实际版本、期望版本和修复命令。

首次 Gradle 构建可能下载 wrapper/AGP 插件。bootstrap 可提供 cache prewarm，使之后的 `--offline` 构建可复现。NativeActivity 路线避免为了 GameActivity 在运行时额外引入 Maven/Prefab 依赖。

## 6. Android 应用与构建组织

建议新增独立 application shell，而不是把桌面 example 强行改造成 APK：

```text
android/
  settings.gradle(.kts)
  build.gradle(.kts)
  gradle.properties
  gradle/wrapper/...
  toolchain.versions.toml       # 或同等的单一版本声明
  app/
    build.gradle(.kts)
    proguard-rules.pro
    src/main/AndroidManifest.xml
    src/main/cpp/...
    src/main/assets/...         # 构建时生成/同步，不手工维护副本
engine/src/core/platform/android/
tools/android/
```

名称只是建议，实施时可结合现有目录规范调整，但依赖方向不变。

### 6.1 CMake source set

当 `ANDROID` 为真时：

- 定义 `LEISURE_PLATFORM_ANDROID=1`。
- 只定义 `LEISURE_RHI_VULKAN=1`，并在配置阶段拒绝其他 backend。
- 编译 Android platform host/window/input/resource bridge。
- 不编译或链接 GLFW window、ImGui GLFW backend、D3D12、Metal、Editor。
- 链接 Android 系统库：`android`、`log`、系统 Vulkan loader，以及所需的 NDK glue。
- 生成应用 native shared library，由 NativeActivity 加载；engine 可按现有策略作为其静态依赖。
- 默认只设置 `arm64-v8a`，ABI 扩展需单独完成测试矩阵。
- 依赖逐个声明 Android 支持状态；不允许因桌面 convenience library 让 Android target 隐式拉入 GLFW/X11/Win32。

当前第三方依赖需要一次 Android 编译审计。渲染核心所需的 VMA、GLM、KTX、日志等优先打通；Physics、Audio 等系统如果尚未通过移动端构建，应提供显式 feature option，而不是用未定义行为勉强链接。

### 6.2 Manifest

Manifest 至少声明：

- NativeActivity 和要加载的 native library。
- `android.hardware.vulkan.version` 为 Vulkan 1.3，并标记 required。
- 合理的屏幕尺寸、旋转、cutout 和 configuration change 策略。
- 不声明不使用的摄像头、网络或存储权限。

不要把 manifest feature 当成唯一检查。启动时仍需验证 engine device profile，并将缺失 feature/limit 按名称完整记录到 log。

### 6.3 16 KB page size

Android 交付必须从一开始支持 16 KB page size：

- 使用满足要求的现代 NDK，避免假设 `PAGE_SIZE == 4096`。
- 所有自有和第三方 native library 都需以正确 ELF alignment 打包。
- CI 检查 APK/AAB native library alignment。
- 在 16 KB page size 的 emulator/device 上完成启动和核心场景测试。

## 7. Android 宿主和生命周期

### 7.1 为什么首版选择 NativeActivity

Google 对新游戏推荐 GameActivity，但 GameActivity 以 AndroidX AAR/Prefab 形式交付，会增加 Gradle/Maven 依赖和包装层。Leisure Engine 首版目标是最小宿主、纯 NDK 输入和可离线复现，因此选择 SDK/NDK 自带的 NativeActivity。

平台接口必须保持宿主无关：以后迁移 GameActivity 时，只替换 Android host/event adapter，不改变 Vulkan RHI、TouchDevice、GestureRecognizer 或 gameplay API。

### 7.2 运行循环

`android_main` 使用 `android_native_app_glue`：

```text
Poll Android looper
  -> process lifecycle commands
  -> drain input events
  -> if resumed + focused + surface attached + drawable size > 0
       Engine::Tick()
     else
       block in looper, do not busy-render
```

系统 callback 不执行长时间 GPU wait、资源加载或场景逻辑。glue 的应用线程只把命令转换成明确的状态迁移，在安全边界完成重建。

### 7.3 状态迁移

| Android 事件 | 引擎行为 |
| --- | --- |
| `APP_CMD_INIT_WINDOW` | acquire `ANativeWindow`；attach presentation surface；读取像素尺寸、density、insets；创建/重建 surface 与 swapchain |
| `APP_CMD_TERM_WINDOW` | 立即停止 acquire/present；取消所有 active touches；等待必要的 in-flight GPU 工作；销毁 swapchain/surface；保留 Device、World 和资源 |
| `APP_CMD_GAINED_FOCUS` | 恢复输入；在其他条件满足时恢复 Tick/Audio |
| `APP_CMD_LOST_FOCUS` | 发出所有输入的 Cancel/Release；暂停 gameplay 输入和 Audio；停止呈现 |
| `APP_CMD_RESUME` | 标记 resumed；满足 surface/focus 条件后继续 Tick |
| `APP_CMD_PAUSE` / `STOP` | 停止 Tick，阻塞等待事件；不把暂停时间计入下一帧 delta |
| window resized / content rect changed | 更新 framebuffer、逻辑尺寸、density、safe area；在帧边界请求 swapchain recreate |
| configuration changed | 重新读取 rotation、density、insets 和 locale；触发相关平台事件 |
| low memory | 发布内存压力事件，释放可重建缓存；不立即销毁不可恢复的场景状态 |
| `destroyRequested` | `RequestShutdown`；依序销毁 scene、renderer、surface、device 和 platform host |

必须为 Engine/RHI 增加明确的 presentation attach/detach/suspend/resume 能力。不能在每次 `TERM_WINDOW` 时完整 shutdown 并重新初始化 Engine。

## 8. Vulkan 后端接入

### 8.1 初始化顺序

推荐调整为：

1. Android host 获得有效 `ANativeWindow`。
2. Vulkan 创建 instance，启用 `VK_KHR_surface` 和 `VK_KHR_android_surface`。
3. 根据 backend-neutral native surface 创建 `VkSurfaceKHR`。
4. 枚举 physical devices，同时检查 graphics queue、present support、extensions、features、limits 和 surface formats。
5. 选择 queue families 并创建 logical device。
6. 创建 swapchain 和 per-frame resources。

当前“先创建 device、之后才有 surface”的流程需要重构。可采用 device 内部拥有 presentation context，或让初始化参数携带可选 native surface；无论选哪种，公开层都不出现 Vulkan 类型。

### 8.2 Android device profile

首版 device profile 至少包含：

- Vulkan API 1.3。
- `VK_KHR_swapchain`。
- graphics + present queue；允许同一 queue 或不同 family。
- dynamic rendering、synchronization2、timeline semaphore。
- 引擎实际使用到的 descriptor indexing 子特性。
- buffer device address。
- 必需的 color/depth formats、sample counts 和 image usage。
- `maxPushConstantsSize >= 256`，直到 Shader 数据布局完成移动端化。

实施 M0 阶段必须从实际 Shader、pipeline 和资源代码反推最小 feature 集，删除“仅因为桌面设备普遍支持”而要求、但引擎未使用的 feature。例如 wireframe 所需的 `fillModeNonSolid` 应成为可选能力，不能无理由淘汰移动 GPU。

启动失败信息示例应类似：

```text
Android Vulkan device rejected: Mali-Gxx
  missing feature: descriptorBindingSampledImageUpdateAfterBind
  limit too small: maxPushConstantsSize=128, required=256
  unsupported surface format: VK_FORMAT_R8G8B8A8_SRGB
```

### 8.3 Surface 与 swapchain

- 使用 `vkCreateAndroidSurfaceKHR`，surface 生命周期不得超过对应 `ANativeWindow`。
- `ANativeWindow_acquire/release` 必须成对，所有权在一个 Android platform 对象内集中管理。
- extent 取自 surface capabilities/current window，不能假设和 logical UI size 相同。
- 首版保持引擎 canonical sRGB 输出；如果设备没有支持的 sRGB swapchain format，应清晰拒绝，而不是静默改用导致 gamma 错误的 UNORM。
- present mode 首选 FIFO，避免无意义的桌面 mailbox 假设。
- resize、rotation、surface replace、`VK_ERROR_OUT_OF_DATE_KHR` 和 `VK_SUBOPTIMAL_KHR` 都进入统一的 recreate 状态机。
- `VK_ERROR_SURFACE_LOST_KHR` 触发 surface detach，等待新的 window，而不是终止应用。
- recreate 只等待涉及旧 swapchain 的工作，不在普通 resize 路径滥用全局 `vkDeviceWaitIdle`。

建议把 acquire/present 的 bool 结果升级成 backend-neutral 状态，例如：

```text
Success / Suboptimal / OutOfDate / SurfaceLost / Suspended / Fatal
```

其中前五类都不应被 Engine 当成致命帧错误。

### 8.4 旋转、viewport 与输入

正确性优先阶段可以请求 identity pre-transform（若 surface 支持），由 compositor 处理旋转。性能稳定阶段应实现 Vulkan pre-rotation，以避免额外 compositor rotation 成本。

Pre-rotation 必须集中处理：

- render extent 和 projection/view transform；
- viewport/scissor；
- UI clipping；
- safe-area insets；
- 屏幕触控坐标的逆变换。

禁止在某个 Shader 中单独“修正 Android 旋转”，否则 3D、UI、拾取和输入会使用不同坐标系。

### 8.5 Validation 与诊断

- Debug 构建支持把 Khronos validation layer 作为可选调试资产打包；Release 不携带。
- Vulkan debug messenger 和 Android logcat 使用统一 log category。
- 每次启动记录设备名、driver、API version、extensions、关键 features/limits、surface format、present mode 和 swapchain extent。
- 捕获 validation error 的 Android smoke test；有 error 时 CI/测试失败。

## 9. Shader 和资源打包

### 9.1 Shader 两阶段构建

Android 采用 host-build/target-runtime 分离：

```text
.slang source
  -> host slangc / Leisure shader build tool
  -> Vulkan SPIR-V
  -> normalized reflection metadata
  -> shader artifact manifest with hashes
  -> packaged Android assets

Android runtime
  -> validate manifest/version/backend
  -> load SPIR-V + reflection metadata
  -> create Vulkan pipeline
```

要求：

1. 反射元数据序列化为引擎自有、版本化、后端中立的格式，不在目标端调用 Slang reflection API。
2. manifest 记录源 hash、编译参数、entry point、stage、backend、artifact hash 和 schema version。
3. Android 配置阶段如果发现缺少 artifact，应在构建时失败，不允许在设备上临时编译。
4. Debug Android 可支持从主机重新打包/adb push 开发资产，但仍不把编译器放进 APK。
5. Shader artifact 生成必须确定性执行，并复用现有 Shader manifest 设计，而不是创建第二套规则。

### 9.2 APK assets 到运行时路径

首版推荐“版本化解包”策略：

1. Gradle 在构建时把 engine/game runtime resources 和 shader artifacts 汇总到生成的 assets 目录。
2. 包内包含 asset manifest：logical path、size、hash、pack version。
3. 首次启动或 pack version 变化时，native asset staging 使用 `AAssetManager` 读取资产。
4. 写入应用内部 files 目录的临时版本目录，校验 hash 后原子切换 current marker。
5. 将 `engine://`、`game://` 映射到 staging 后的只读目录。
6. 将 `user://` 映射到应用内部 files 目录，将 cache 映射到 Android cache 目录。

优点是现有基于路径的 KTX、模型和 Shader loader 可以先保持不变；代价是首次启动和磁盘占用增加。未来可引入 `IAssetReader`/virtual filesystem，让可流式读取的资产直接来自 APK 或 Play Asset Delivery，但不应阻塞首版。

解包要求：

- 不请求外部存储权限。
- 不写 APK 安装目录。
- 防止 `..` 和绝对路径逃逸。
- 失败时保留上一份完整版本。
- 大资源支持分块复制和进度日志。
- 清理由 manifest 管理，只删除已知旧版本目录。

## 10. Touch 与 Gesture 接入 Input System

### 10.1 设计原则

1. 平台层只产生标准化 raw touch；不识别 gameplay 手势。
2. Gesture Recognizer 是平台无关的 Input System 组件，并可进行 host unit test。
3. Gesture 通过 Input Context/Action/Binding 表达，与 keyboard/mouse 使用同一套 action phase 和 capture 规则。
4. Input System 核心不默认把 touch 合成 mouse；需要兼容时由应用显式启用映射。
5. UI 对 pointer 的捕获从 Down 持续到 Up/Cancel，gameplay 不会收到半截手势。

### 10.2 原始触控模型

建议扩展：

```text
InputDeviceType::Touch

TouchEvent
  pointer_id       Android pointer id，生命周期内稳定
  phase            Down / Move / Up / Cancel
  position         内容区逻辑坐标
  delta            自上一次样本起的逻辑坐标变化
  pressure         可选，归一化
  contact_size     可选，逻辑单位
  timestamp        单调时钟时间
  is_primary
```

并提供 `ITouchDevice` 查询 active pointers、某 pointer 当前状态以及本帧事件。Android adapter 必须正确处理：

- `ACTION_DOWN` / `ACTION_POINTER_DOWN`；
- `ACTION_MOVE` 中所有 active pointer，而不是只处理 action index；
- `ACTION_UP` / `ACTION_POINTER_UP`；
- `ACTION_CANCEL`；
- pointer index 重排但 pointer id 保持稳定；
- focus/window 丢失时为所有 active pointer 合成 Cancel。

### 10.3 坐标约定

- raw MotionEvent 坐标最初是 surface physical pixels。
- 平台层使用 density 转成 `IWindow` 内容区 logical units。
- 原点为内容区左上角，+X 向右，+Y 向下；delta 与此一致。
- framebuffer/render extent 保持 physical pixels。
- safe-area/cutout 作为独立 insets 传给 UI，不偷偷改变 gameplay 坐标原点。
- 若启用 Vulkan pre-rotation，输入在进入 UI/gameplay 前应用其逆变换。
- 时间戳使用 Android monotonic event time，统一转换成引擎秒值；不使用 wall clock。

### 10.4 手势集合

首版支持：

| 手势 | 识别结果 |
| --- | --- |
| Tap（点击） | position、pointer id、duration |
| Double Tap（双击） | position、两次间隔 |
| Long Press（长按） | position、hold duration |
| Drag（拖拽） | Start/Update/End，position、delta、total delta、velocity |
| Swipe（滑动） | release position、direction、distance、velocity |
| Pinch（双指缩放） | Start/Update/End，center、scale、scale delta |
| Rotate（双指旋转） | Start/Update/End，center、angle、angle delta |

手势阈值统一由 `InputSystemConfig::gestures` 一类配置承载，单位采用 dp 和毫秒。建议初始默认值仅作为调参起点：

- tap 最大时长：250 ms；
- double tap 最大间隔：300 ms；
- long press：500 ms；
- touch slop：8 dp；
- swipe 最小距离：48 dp，并叠加最小速度阈值；
- pinch/rotate 启动 epsilon：使用 dp/角度配置。

默认值不得散落在 Android adapter、UI 和 gameplay 三处。

### 10.5 手势竞争规则

采用确定性的 gesture arena：

1. 单指 Down 同时创建 Tap、DoubleTap 后继、LongPress、Drag 候选。
2. 移动超过 slop：Tap 和 LongPress 失败，Drag 发出 Started。
3. 到达 long-press 时间且未越过 slop：LongPress 识别；是否允许随后转 Drag 由 binding policy 配置，默认不同时触发。
4. 第二指按下：取消尚未确认的单指候选，进入 Pinch/Rotate 的多指 arena。
5. Pinch 与 Rotate 可配置为并行识别；默认允许二者同时更新，以支持相机手势。
6. Drag 释放时根据距离和速度可额外分类为 Swipe。应用可选择 `exclusive`，避免一次操作同时触发 DragEnd 和 Swipe gameplay 动作。
7. 系统 Cancel、丢失焦点或 surface 销毁：所有 active gesture 发出 Canceled，清空内部状态。

### 10.6 Action 和 Binding

建议新增 touch/gesture binding 类型，例如：

```text
TouchPress / TouchPosition / TouchDelta
Tap / DoubleTap / LongPress
Drag / Swipe / Pinch / Rotate
```

Gesture binding 支持 fingers、direction、区域、阈值 override 和 exclusive group 等过滤。具体 API 名可在实现阶段结合当前 `InputBinding` 风格确定，这里约束语义而不锁死命名。

Action phase 映射：

- Tap、DoubleTap、LongPress、Swipe 是 pulse action：识别时产生 Started/Performed，并在下一次 evaluation 回到 Canceled/idle。
- Drag、Pinch、Rotate 在通过阈值时 Started，更新时 Performed，正常抬起或系统中断时 Canceled。
- TouchPress 在 Down 时 Started/Performed，在 Up/Cancel 时 Canceled。

Android 下的目标每帧顺序必须是：`Input BeginFrame -> platform event pump -> UI routing/capture -> action evaluation -> application update`。如果当前 Retained UI 的路由发生在 action evaluation 之后，需要拆分或重排 Input Update，不能让 UI 在 gameplay action 触发后才声明 capture。原始事件可发布给 EventBus 用于诊断或低层监听，但 gameplay 应使用 action layer；capture 必须屏蔽被 UI 占用的 pointer 对 action 的贡献。

### 10.7 Input capture 与 Runtime UI

Capture state 扩展为 keyboard/mouse/touch，或更统一的 keyboard/pointer 语义；实现阶段需保持现有 API 的兼容性。

UI 路由规则：

1. 每个 pointer id 独立 hit-test 和 capture。
2. UI 在 Down 捕获 pointer 后，后续 Move/Up/Cancel 即使离开控件仍发给原控件。
3. 被 UI 捕获的 pointer 不参与 gameplay gesture arena；若捕获发生在 gesture 尚未确认时，Input System 发送 Cancel。
4. 多指中任一指被 UI 捕获时，默认不组成 gameplay pinch/rotate；高级混合行为以后显式设计。
5. Overlay/Retained UI 使用 logical coordinates，并由 renderer 统一乘 density 进入 framebuffer。

Android 首版支持 Runtime UI，不支持 GLFW ImGui ToolUI。若配置请求 `enable_tool_ui=true`，应在构建或初始化阶段给出明确错误，而不是静默无 UI。

## 11. 物理按键、Back 和文本输入

虽然本阶段重点是触控，Android adapter 仍应做到：

- 将硬件键盘 `AKeyEvent` 映射到现有 KeyCode，未覆盖 key 明确记录。
- 将 Back 作为可绑定 action 或平台 navigation request，不在 platform adapter 中直接退出进程。
- 音量、电源等系统保留键不应被引擎默认吞掉。

软键盘、IME composition、clipboard 和 accessibility 是后续工作。实现这些能力时可以增加最小 JNI bridge，或评估迁移 GameActivity；不能为了首版手势把不完整的文本接口暴露成稳定 API。

## 12. 开发、构建和部署体验

目标命令形态：

```text
# 检查本地环境，不修改系统
tools/android/doctor

# 安装固定 SDK/NDK/CMake packages 到指定的仓库外目录
tools/android/bootstrap --sdk-root <path>

# 生成 Shader/asset pack 并构建 Debug APK
tools/android/build --config Debug

# 安装到当前 adb device 并启动
tools/android/deploy --config Debug

# 查看 Leisure tag 日志
tools/android/log
```

脚本需打印其实际调用的 Gradle/CMake 命令，失败时保留可复制命令。构建产物路径固定并在结束时输出。

CI 使用同一版本声明和脚本，但 SDK/NDK 位于 CI cache，不 checkout 到工作树。发布签名由 CI secret 注入，任何本地默认配置只能生成 debug 签名包。

## 13. 分阶段实施计划

### M0：能力与依赖审计

交付物：

- 从真实 pipeline/Shader 得出的 Android Vulkan device profile。
- push constant、descriptor indexing、format 和 texture compression 报告。
- 所有目标第三方库的 Android/arm64 编译矩阵。
- toolchain 版本文件与 Android ADR。

完成门槛：至少在 Adreno、Mali、Pixel/Tensor 各一台候选设备上记录 Vulkan 能力；明确哪些设备因 256-byte push constant 或 descriptor feature 被排除。

### M1：Android 构建壳与工具链

交付物：

- Gradle NativeActivity application。
- Android-only CMake source set。
- manual setup、bootstrap、doctor、build/deploy 工具。
- `.gitignore` 和 CI cache 规则。

完成门槛：干净 clone 不包含 SDK/NDK，开发者完成 bootstrap 后可生成并启动仅打印日志的 arm64 APK；缓存齐全后可离线重建。

### M2：生命周期、Window 和 Vulkan 呈现

交付物：

- AndroidPlatformHost/AndroidWindow。
- Vulkan Android surface、present queue 选择、swapchain 状态机。
- attach/detach/suspend/resume lifecycle。
- rotation、resize、safe area 和 density 基础支持。

完成门槛：三角形/基础场景可渲染；连续前后台、锁屏和旋转不会崩溃、死锁或泄漏 surface。

### M3：Shader 与资源流水线

交付物：

- host SPIR-V + reflection artifact build。
- Android asset pack manifest 和版本化解包。
- Android RuntimePaths 映射。

完成门槛：断网设备可以启动内置 PBR/模型场景；APK 不包含 `.slang` 运行时编译路径和 Slang 编译器动态库。

### M4：Touch、Gesture 和 UI

交付物：

- TouchDevice/raw touch events。
- 平台无关 GestureRecognizer。
- gesture bindings、capture 和 retained UI 多指针路由。
- 可视化 touch/gesture 示例。

完成门槛：Tap、DoubleTap、LongPress、Drag、Swipe、Pinch、Rotate 的单元测试和真机测试通过；UI 捕获不会泄漏 gameplay action。

### M5：兼容性和发布加固

交付物：

- device farm/真机矩阵、16 KB page size、validation、崩溃符号和性能报告。
- release APK/AAB、签名注入和 Play pre-launch 流程。
- 完整开发者文档和故障排查。

完成门槛：满足本文验收标准，且没有已知 Vulkan validation error、生命周期 ANR 或可复现的输入状态卡死。

### M6：性能扩展（首版之后）

- Vulkan pre-rotation。
- Android Frame Pacing/Swappy 评估。
- 降低 push constant/descriptor profile 以扩大设备覆盖。
- Play Asset Delivery 或 virtual asset reader。
- GameActivity/IME/accessibility。
- 更多 ABI 与低版本 Android 评估。

## 14. 测试计划

### 14.1 Host 单元测试

Gesture Recognizer 使用带时间戳的确定性输入序列测试：

- tap、double tap、超时 double tap；
- long press 触发前/后抬起；
- slop 边界内外移动；
- drag start/update/end 和速度；
- swipe 距离/速度边界；
- pinch、rotate 和二者并行；
- pointer index 重排；
- 第三指加入；
- Cancel、focus lost、surface lost；
- UI capture 在 Down 前后发生；
- 同一帧多事件和低/高刷新率采样。

这些测试不依赖 Android SDK，可继续在现有 host test target 中运行。

### 14.2 Android 自动化测试

- Native lifecycle 状态机测试。
- asset staging 的 hash、原子切换、磁盘不足和旧版本恢复。
- Vulkan instance/device/surface conformance。
- Shader manifest schema/version mismatch。
- APK/AAB 中禁止文件和 native library alignment 检查。
- `adb` 启动、前后台、旋转、截图和 logcat smoke test。

### 14.3 物理设备矩阵

至少覆盖：

- Qualcomm Adreno、ARM Mali、Google Tensor/Pixel；
- Android 13、15、16/API 36；
- 60/90/120 Hz；
- 4 KB 和 16 KB page size；
- portrait/landscape、cutout、不同 density；
- 应用切换、锁屏、来电/弹窗式失焦、屏幕旋转；
- surface 连续销毁/创建 100 次；
- memory pressure；
- 多指、快速 pointer id 变化、掌触式 Cancel；
- 物理键盘和 Back。

模拟器不能替代这些 GPU/driver/lifecycle 测试。

### 14.4 场景覆盖

- 基础图元和深度测试。
- glTF/PBR、纹理和 mipmap。
- Runtime Overlay/Retained UI。
- Touch/Gesture 可视化示例。
- 背景恢复后的资源和 descriptor 有效性。
- 持续运行下的 frame time、内存、功耗和温度趋势。

## 15. 风险与缓解

| 风险 | 影响 | 缓解 |
| --- | --- | --- |
| 256-byte push constant 和严格 descriptor features | 大量 Android GPU 被启动门槛排除 | M0 真机审计；短期明确拒绝，长期迁移大块参数并缩小 profile |
| `ANativeWindow` 频繁替换 | stale surface、崩溃或死锁 | 明确所有权；attach/detach 状态机；surface-lost 测试 |
| out-of-date 被当成 fatal | 旋转/恢复时应用退出 | 用结构化 acquire/present 状态替代 bool |
| Android 目标链接 Slang | 体积、交叉编译和运行时依赖问题 | host artifact pipeline；目标仅加载 SPIR-V + 元数据 |
| APK asset 非文件路径 | 现有 loader 失败 | 首版 manifest + 原子 staging；以后 virtual reader |
| UI 和 gameplay 同时消费触控 | 点击穿透、拖拽状态卡死 | per-pointer capture + gesture Cancel + action masking |
| 坐标/旋转处理分散 | UI、拾取和画面不对齐 | 单一 logical/physical contract；集中 pre-rotation/inverse transform |
| 第三方库隐含桌面依赖 | Android link/configure 失败 | M0 逐库审计；可选系统 feature-gated |
| 工具链漂移 | 新开发者无法复现 | 单一精确版本声明、doctor、checksum、CI cache |
| 16 KB page size | 新设备无法安装/启动 | 现代 NDK、alignment CI、16 KB 运行测试 |

## 16. 验收标准

只有同时满足以下条件，Android 首版才算完成：

1. `git ls-files` 中不存在 SDK/NDK/JDK/CMake 安装目录、`local.properties`、keystore、APK/AAB 或用户缓存。
2. 干净 clone 按文档手动配置，或执行 bootstrap 后，doctor 全部通过。
3. 工具缓存就绪时，断网可重新生成 Shader/asset pack 并构建 Debug APK。
4. 产物只有 `arm64-v8a` 且只有 Vulkan RHI；没有 GLFW、D3D12、Metal、ToolUI GLFW backend 或目标端 Slang 编译器依赖。
5. 支持设备上可以运行核心渲染场景，输出色彩正确且没有 Vulkan validation error。
6. surface 销毁/重建、旋转、前后台、锁屏和失焦不会导致崩溃、ANR、永久黑屏或下一帧 delta 激增。
7. Tap、DoubleTap、LongPress、Drag、Swipe、Pinch、Rotate 在 Input Action 中可绑定，且 phase/Cancel 行为符合文档。
8. Runtime UI 可正确捕获多 pointer，触控不会穿透到 gameplay。
9. APK asset staging 可升级、回滚，不请求外部存储权限。
10. 4 KB/16 KB page size 检查和目标真机矩阵通过。
11. 不支持的设备得到可诊断的 feature/limit 报告，而不是启动后随机崩溃。

## 17. 预计改动范围

以下是后续实施的预计落点，不代表本轮已修改：

- `cmake/LeisureRHIBackends.cmake`：Android 强制 Vulkan backend。
- `engine/CMakeLists.txt` 与根 CMake：Android source/dependency split，host Shader tools 与 target runtime 分离。
- `engine/src/core/platform/android/`：host、window、input、assets 和 lifecycle。
- `engine/include/leisure/core/window.h`：backend-neutral Android native surface kind，以及必要的 attach/detach 能力。
- `engine/include/leisure/rhi/...`：可恢复 presentation status 和 surface-aware device 初始化。
- `engine/src/rhi/vulkan/...`：Android surface、queue selection、swapchain lifecycle。
- `engine/include/leisure/input/...` 与 `engine/src/input/...`：TouchDevice、GestureRecognizer、bindings、capture。
- Runtime UI/Overlay input adapter：多 pointer touch 和 capture。
- ResourcePaths/Shader artifact loader：Android staging root 和无 Slang runtime 的 metadata loader。
- `android/`、`tools/android/`、CI 和 `.gitignore`：应用、环境工具与验证。

实施过程中，如公开 Input/RHI/Window 契约发生变化，需要同步 Leisure Engine skill/reference 文档；本方案阶段没有修改公开契约。

## 18. 参考资料

- [Install and configure the NDK and CMake](https://developer.android.com/studio/projects/install-ndk)
- [sdkmanager](https://developer.android.com/tools/sdkmanager)
- [Native APIs and NativeActivity](https://developer.android.com/ndk/guides/concepts)
- [Get started with Vulkan on Android](https://developer.android.com/ndk/guides/graphics/getting-started)
- [GameActivity overview](https://developer.android.com/games/agdk/game-activity/get-started)
- [Vulkan native engine support](https://developer.android.com/games/develop/vulkan/native-engine-support)
- [Vulkan pre-rotation](https://developer.android.com/games/optimize/vulkan-prerotation)
- [Vulkan validation layers on Android](https://developer.android.com/ndk/guides/graphics/validation-layer)
- [Android Frame Pacing](https://developer.android.com/games/sdk/frame-pacing/)
- [Support 16 KB page sizes](https://developer.android.com/guide/practices/page-sizes)
- [Google Play target API requirements](https://developer.android.com/google/play/requirements/target-sdk)
