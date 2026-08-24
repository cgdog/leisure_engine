# 上帝模拟 / 宇宙模拟市场与 Leisure Engine 可行性调研

> 调研日期：2026-08-24  
> 平台范围：Steam、Windows 10/11  
> 目标：判断上帝模拟、生态/演化模拟、宇宙模拟中哪些方向适合用 Leisure Engine 开发，以及是否值得与 Windows 桌面背景玩法结合。

## 1. 结论摘要

### 1.1 决策结论

**值得做，但只建议做经过强力收敛的“可观察微型世界”，不建议从完整文明模拟或科学宇宙模拟起步。**

最推荐的产品方向是：

> **“桌面创世盆景”——一颗可观察、可干预、会持续演化的小型生态星球。**

它应当同时拥有两种模式：

- **正常游戏窗口**：玩家观察数据、放置物种、改变气候、使用神力、加速时间、完成生态实验。
- **Windows 桌面背景**：世界以低干扰、低功耗方式继续缓慢变化；默认点击穿透、无 UI、无声音，用户从托盘返回完整游戏。

桌面背景应该是产品的**差异化观察模式**，而不是完整游戏的主操作界面。上帝模拟需要选择工具、查看因果和处理信息，桌面背景则要求不抢焦点、不遮挡、不惩罚离开；强行把两者放在同一交互层会同时损害游戏性和桌面体验。

### 1.2 为什么不是完整 WorldBox / The Universim / Universe Sandbox

- 完整 WorldBox 式产品的成本主要在文明 AI、寻路、经济、外交、战争、历史与海量交互规则，不在渲染。
- The Universim 把城市建造、个体需求、科技、生态和跨星球扩张放在一起，公开页面列出 200 多项科技；这是多年内容生产与系统联调规模，不适合作为单人首作的基线。[Steam](https://store.steampowered.com/app/352720/The_Universim/)
- Universe Sandbox 的卖点包括 N-body 引力、碰撞、材料、气候和行星改造；SpaceEngine 还要求 1:1 宇宙尺度、天文目录、程序化行星与无缝尺度切换。二者都需要独立的科学模拟、双精度坐标和专用可视化体系。[Universe Sandbox](https://store.steampowered.com/app/230290/Universe_Sandbox/) · [SpaceEngine](https://store.steampowered.com/app/314650/SpaceEngine/)
- Leisure Engine 已有成熟实时渲染和 Windows 桌面宿主，但并没有上述游戏逻辑系统。若选择这些大方向，真正的核心工作仍几乎全部需要自研。

### 1.3 推荐边界

首个可销售版本建议限制为：

- 1 个小型星球或星球切片；
- 6–10 个生物种类、4–6 种生态资源；
- 网格化、聚合式生态模拟，不做每个生物的完整生命 AI；
- 100–300 个近景“代表个体”，其余种群用数量和实例表现；
- 6–8 种可组合神力；
- 8–12 个有明确目标的实验关卡，加一个自由沙盒；
- 20–40 分钟一局，通过星球档案、物种图鉴和视觉变迁形成长期收集；
- 桌面模式只进行温和、可恢复的演化，不在无人看管时触发不可逆灭绝或文明毁灭。

**不进入首版**：完整城市建造、个体社会关系、陆海空寻路、真实遗传形态生成、真实流体、行星碰撞、银河无缝飞行、Workshop、多人联机。

---

## 2. 调研口径

### 2.1 品类拆分

“上帝模拟 / 宇宙模拟”不是单一市场，本调研按核心满足感拆成五类：

1. **权力沙盒**：创造、毁灭、观察文明涌现，如 WorldBox、Ruinarch。
2. **生态与演化**：搭建食物网、改变环境、培育物种，如 Equilinox、The Sapling、Ecosystem。
3. **文明与行星管理**：从聚落发展到时代跃迁，如 The Universim、Reus 2。
4. **科学或探索型宇宙模拟**：引力、天体、尺度和天文探索，如 Universe Sandbox、SpaceEngine。
5. **抽象银河观察器**：观察帝国兴衰并偶尔干预，如 Galimulator。

Windows 桌面产品另作为相邻市场分析，包括动态壁纸、桌面放置和桌面陪伴。

### 2.2 数据说明

- 评价数、好评率、近期评价和同时在线数据均为 **2026-08-24 前后的快照**，会持续变化。
- 为减少语言结构差异，Steam 表格优先使用页面展示的英文评价；只显示全语言评价的产品则使用全语言数据并注明。
- 评价数是需求与长尾活跃度的代理指标，**不是销量**。
- SteamDB 同时在线数据适合观察驻留和长尾，不等价于玩家在主动操作。桌面软件天然会因长期开启而放大同时在线数。

---

## 3. Steam 市场样本

### 3.1 上帝、生态和宇宙模拟

| 游戏 | 发售 / EA | 核心玩法 | Steam 评价快照 | 对本项目的启示 |
|---|---:|---|---:|---|
| [WorldBox](https://store.steampowered.com/app/1206560/WorldBox__God_Simulator/) | 2021 EA | 画世界、放种族、看王国扩张和战争、用灾害破坏 | 英文 29,422，96%；近 30 天 724，96% | 权力工具简单直接、世界自己讲故事，是品类上限样本 |
| [Universe Sandbox](https://store.steampowered.com/app/230290/Universe_Sandbox/) | 2015 EA | N-body、碰撞、气候、材料、行星改造 | 英文 19,479，96%；近 30 天 257，95% | 科学实验可形成十年以上长尾，但技术护城河极深 |
| [SpaceEngine](https://store.steampowered.com/app/314650/SpaceEngine/) | 2019 EA | 1:1 宇宙探索、天文目录、程序化行星 | 英文 9,471，96%；近 30 天 305，96% | “壮观、可探索、可截图”本身可成为产品；不必有传统胜负 |
| [The Universim](https://store.steampowered.com/app/352720/The_Universim/) | 2018 EA / 2024 | 个体需求、城市、科技、生态、神力、跨行星 | 英文 5,135，79%；近期 21，71% | 大而全会显著提高性能、内容和期望管理风险 |
| [Equilinox](https://store.steampowered.com/app/853550/Equilinox/) | 2018 | 放置物种、满足环境需求、平衡生态、演化解锁 | 英文 2,103，93% | 低多边形、放松、可观看的生态游戏与单人开发高度匹配 |
| [The Sapling](https://store.steampowered.com/app/997380/The_Sapling/) | 2019 EA | 设计动植物、突变、自然选择、生态关卡 | 全语言 1,908，89%；近期 37，75% | 演化有吸引力，但页面直接承认可能卡顿，最低 16 GB、推荐 32 GB，说明性能风险很真实 |
| [Solar 2](https://store.steampowered.com/app/97000/Solar_2/) | 2011 | 从小天体成长为行星/恒星，吸附、战斗、任务 | 全语言 1,568，91% | 抽象规则也能传达宇宙成长，不必追求科学级模拟 |
| [Reus 2](https://store.steampowered.com/app/1875060/Reus_2/) | 2024 | 巨人能力、生态组合、文明目标、单局星球 | 英文 1,460，95%；近期 13，84% | “有边界的星球 + 组合解题 + 多局遗产”比无限沙盒更可控 |
| [Ruinarch](https://store.steampowered.com/app/909320/Ruinarch/) | 2020 EA / 2023 | 操纵关系、疾病、怪物和灾难，制造涌现故事 | 全语言 1,333，62% | 关系网和涌现叙事很诱人，但内容、调试与可读性成本高 |
| [Species: ALRE](https://store.steampowered.com/app/774541/Species_Artificial_Life_Real_Evolution/) | 2018 EA | 突变、选择、谱系、观察或干预 | 全语言 972，73% | 深模拟很容易长期停留 EA；Steam 已提示超过三年未更新 |
| [Ecosystem](https://store.steampowered.com/app/1133120/Ecosystem/) | 2021 EA / 2024 | 身体、神经网络、物理游泳、自然选择、谱系图 | 全语言 598，76% | 技术深度不自动转化为大众满意度；数据解释和游戏目标同样重要 |
| [Galimulator](https://store.steampowered.com/app/808100/Galimulator/) | 2018 | 随机银河中的战争、政治、科研、王朝与观察模式 | 全语言 477，91% | 小规模抽象模拟也能获得高评价，且天然适合“银河水族箱”式桌面观察 |

这些样本显示出明显的幂律分布：WorldBox 是突破性头部；Universe Sandbox 和 SpaceEngine 依靠独特技术形成强长尾；更常见的独立产品落在数百到两千评价。对单人开发者而言，目标不应是复制头部的系统总量，而是找到一个能够被十秒视频解释、能持续产生故事的独特观察对象。

### 3.2 Windows 桌面相邻市场

| 产品 | 定位 | Steam 评价快照 | 关键产品信号 |
|---|---|---:|---|
| [Wallpaper Engine](https://store.steampowered.com/app/431960/Wallpaper_Engine/Site) | 动态壁纸创作、播放与 Workshop | 英文 231,422，97%；近期 8,089，94% | 桌面动态内容需求极大；暂停全屏、性能选项和多显示器已是用户预期 |
| [Rusty's Retirement](https://store.steampowered.com/app/2666510/Rustys_Retirement/) | 屏幕底部的放置农场 | 英文 6,566，97%；近期 65，93% | 被动进度与偶尔管理可以直接成为付费游戏，而不只是壁纸 |
| [Ropuka's Idle Island](https://store.steampowered.com/app/3416070/Ropukas_Idle_Island/) | 可移动缩放的桌面小岛 | 英文 2,339，95%；全语言约 3,977 | 单一角色、单一资源循环和装饰收集也能形成稳定桌面产品 |
| [Desktop Mate](https://store.steampowered.com/app/3301060) | 角色在窗口与鼠标周围活动，免费本体 + 角色 DLC | 英文 5,252，60%；近期 139，80% | 桌面常驻有 IP 和 DLC 潜力，但侵扰、兼容、内容价值会迅速反映在口碑中 |

SteamDB 的快照进一步表明长尾与驻留价值：WorldBox 约 1,667 人在线；Universe Sandbox 约 243；SpaceEngine 约 192；Rusty’s Retirement 约 353；Ropuka 约 426。Wallpaper Engine 约 100,274 人在线，但它是常驻工具，不能与主动游戏直接比较。[WorldBox](https://steamdb.info/app/1206560/charts/) · [Universe Sandbox](https://steamdb.info/app/230290/charts/) · [SpaceEngine](https://steamdb.info/app/314650/charts/) · [Rusty’s Retirement](https://steamdb.info/app/2666510/charts/) · [Ropuka](https://steamdb.info/app/3416070/charts/) · [Wallpaper Engine](https://steamdb.info/app/431960/charts/)

### 3.3 市场判断

1. **市场已被验证，但不是宽容市场。** 玩家愿意购买“观察世界”的产品，也会对卡顿、无目标、不可读的因果和长期 EA 快速失去耐心。
2. **“观察 + 轻干预”比纯观察更稳。** WorldBox、Equilinox、The Sapling、Galimulator 都同时提供旁观与介入；介入给玩家所有权，旁观给系统涌现空间。
3. **可读性比科学深度更接近商业核心。** 这是从样本做出的产品推断，不是因果证明：好评更高的产品往往让变化快速可见、规则能被理解、结果方便分享；深层遗传或物理本身不足以保证口碑。
4. **内容更新与分享会放大长尾。** WorldBox、Universe Sandbox、SpaceEngine 和 Ecosystem 都支持 Workshop 或分享；首版可以不做，但数据格式和稳定 ID 应从第一天为分享留余地。
5. **桌面形态能带来独立卖点。** Rusty 和 Ropuka 证明玩家会为“不打断工作、偶尔照看”的体验付费。它们的低价、低复杂度也说明桌面形态不能替代完整游戏价值。
6. **定价应由主动游戏内容决定。** 如果只是桌面盆景，它会被拿来与 3.99–6.99 美元的桌面放置产品比较；如果拥有完整关卡、沙盒、生态因果与长期档案，则可参考 Equilinox、The Sapling 所处的中低价独立模拟区间。首版建议以 **9.99–14.99 美元**为验证区间，而不是直接对标 29.99 美元科学模拟。

---

## 4. 品类的核心玩法结构

### 4.1 通用核心循环

表现良好的产品大多可以归纳为：

> **观察状态 → 发现不平衡或机会 → 施加有限干预 → 加速/等待 → 读取后果 → 收藏故事或解锁新工具**

其中六个设计支柱最值得复用：

1. **世界先于玩家运转**：玩家不操作时也会生长、竞争、迁徙和衰退。
2. **干预有清晰的一级效果**：降雨增加水分，升温改变生境，放入捕食者压低猎物；二级后果可以涌现，但一级因果必须可读。
3. **时间是工具**：暂停、1×、4×、16×，以及关键事件自动减速。
4. **个体承载故事，种群承载计算**：少量命名个体负责情感，后台种群负责稳定模拟。
5. **世界留下档案**：物种图鉴、灭绝记录、星球时间线、前后对比和可分享种子。
6. **既有目标也有沙盒**：关卡教会因果，沙盒提供表达。只有沙盒容易让新玩家在十分钟内失去方向。

### 4.2 上帝感来自什么

“上帝感”不是工具数量，而是三个反馈同时成立：

- **尺度差**：一次动作影响一个区域、一个种群或一个时代。
- **反应速度**：世界在数秒内给出第一层反馈，而不是等几十分钟才知道是否有效。
- **后果延续**：干预不是一次特效，而会沿食物网、气候或社会结构传播。

因此首版 6 个彼此组合的能力，通常比 30 个互不关联的特效更有价值。例如：雨、热、风、肥力、播种、捕食者，可以组合出旱灾恢复、物种迁徙、藻华、捕食失衡等多种故事。

### 4.3 宇宙感来自什么

宇宙模拟有三条不同路线，不能混为一个功能列表：

- **科学实验**：质量、速度、轨道、碰撞、气候，要求可信数值和稳定积分。
- **尺度探索**：从地表到星系的连续相机、程序生成与天文数据。
- **抽象文明观察**：星点、疆域、战争、王朝和事件，物理只承担表现。

对 Leisure Engine 和单人开发最合适的是第三条；第一、第二条都需要长期专项研发。若产品仍想保留“宇宙”包装，可以让玩家把完成的生态星球放入一张星图，形成多局收藏，而不是模拟整个真实宇宙。

---

## 5. Leisure Engine 能力复核

本节以 2026-08-24 的公开头文件与当前实现为准，不把设计文档中的未来目标当成已完成能力。

### 5.1 已可直接复用

- C++20 应用框架、Windows D3D12 主路径与 Vulkan 后端；
- Scene 层级、组件、相机、PBR 材质、灯光、阴影和后处理；
- CPU 自动实例化、显式实例缓冲和实例绘制；
- RenderGraph、计算管线、读写存储缓冲与 GPU 粒子；
- 高度网格 Terrain、模型/纹理/材质资源、骨骼动画；
- 运行时 UI、输入、本地化、音频；
- 带校验和、备份、异步写入和迁移的版本化存档；
- 性能统计与帧率限制；
- Windows 桌面背景、点击穿透、永不激活、托盘、注意力与电源状态查询。

对应公开接口可见：[window.h](../engine/include/leisure/core/window.h)、[engine.h](../engine/include/leisure/core/engine.h)、[renderer.h](../engine/include/leisure/render/renderer.h)、[render_graph.h](../engine/include/leisure/render/render_graph.h)、[particle_system.h](../engine/include/leisure/render/particle_system.h)、[terrain.h](../engine/include/leisure/terrain/terrain.h)、[save_system.h](../engine/include/leisure/serialization/save_system.h)。

### 5.2 必须新建的核心系统

| 需求 | 当前基础 | 仍需自研 | 难度 |
|---|---|---|---:|
| 网格生态模拟 | 固定帧更新、存档、计算能力 | 气候、资源扩散、食物网、繁殖、死亡、迁徙、稳定性测试 | 中高 |
| 大量生物表现 | 实例缓冲、骨骼动画、粒子 | 数据导向种群、可见个体抽样、LOD、动画状态压缩 | 中 |
| 物种/演化 | UI、序列化 | 基因表示、突变、适应度、谱系、可解释指标 | 高 |
| 文明模拟 | Scene、基础物理 | 寻路、任务、经济、建筑、外交、战争、社会历史 | 极高 |
| 行星生成 | 自定义网格上传、高度 Terrain | 球面网格、球面寻址、海洋/大气/云层、球面笔刷 | 高 |
| N-body | 固定步进框架 | 双精度状态、积分器、自适应时间、碰撞/碎裂、稳定性验证 | 极高 |
| 宇宙尺度渲染 | 相机、PBR | 原点重定位、对数深度、分层单位、星体专用材质与程序生成 | 极高 |
| 数据分析界面 | 保留式 UI | 折线图、食物网、谱系树、时间线、筛选和解释文本 | 中高 |
| Steam 产品能力 | 未发现现成 Steamworks 接入 | 成就、Cloud、Workshop、Overlay、打包与回归 | 中 |

### 5.3 三个关键技术边界

#### 边界一：实例化不等于模拟

引擎可以高效绘制许多相同网格，但每个生物的觅食、感知、路径和繁殖仍消耗 CPU、内存与调试成本。不要为每个种群成员创建完整 SceneNode；应将权威状态放在紧凑的 SoA/网格数据中，只把可见代表转换为实例数据。

#### 边界二：现有物理不是天体物理

公开物理接口提供基础刚体、五种基本形状、速度、冲量、重力和角色控制器；没有面向游戏层公开的射线查询、接触回调、复杂地形或天体积分接口。[physics_world.h](../engine/include/leisure/physics/physics_world.h) · [physics_types.h](../engine/include/leisure/physics/physics_types.h)

N-body 不应硬套刚体后端。它需要独立的双精度模拟核心，渲染层只消费相对坐标快照。

#### 边界三：引擎标准空间是单精度

`Vec3`、`Mat4` 和 `Quat` 是 GLM 的单精度别名。[math.h](../engine/include/leisure/math/math.h)

这足以支撑小型星球盆景，却不适合直接表达天文单位到地表厘米的跨度。完整 SpaceEngine 式无缝宇宙需要双精度世界状态、分层坐标和相机原点重定位，不能只靠调远裁剪面解决。

### 5.4 桌面背景能力不是纸面设计

Leisure Engine 的 Windows 实现会寻找 Explorer 的 `Progman`、`SHELLDLL_DefView` 与 `WorkerW`，将渲染窗口挂到桌面图标之后，并处理 `TaskbarCreated` 以应对 Explorer 重启。[glfw_window.cpp](../engine/src/core/platform/desktop/glfw_window.cpp)

现有 Leisure Aquarium 已经把这些能力组合成实际产品路径：

- 普通 / 无边框 / WorkerW 桌面背景切换；
- 不限帧、60、30、15 FPS；
- 桌面背景默认静音；
- 点击穿透、托盘、自动隐藏 UI；
- 根据全屏、忙碌、演示和电池状态隐藏或降低负载；
- 隐藏或最小化时停止正常模拟、音频与 GPU 提交。

可参见 Aquarium 的 [README](../../leisure_aquarium/README.md) 与 [game_app.cpp](../../leisure_aquarium/src/game_app.cpp)。这意味着新项目不必先证明“能不能成为桌面背景”，而应重点证明“模拟在桌面长期运行时是否足够省电、稳定且不打扰”。

---

## 6. 五个产品方向的可行性比较

评分 1–5，5 为最有利；“单人可控”分数越高表示范围越容易控制。

| 方向 | 市场证据 | 引擎匹配 | 单人可控 | 桌面适配 | 结论 |
|---|---:|---:|---:|---:|---|
| **A. 生态星球 / 创世盆景** | 4 | 4 | 4 | 5 | **首选**。用聚合生态替代真实人工生命 |
| **B. 抽象银河培养皿** | 2.5 | 4 | 4 | 5 | 次选。适合作为后续模式或更小的独立原型 |
| C. Reus 式生态组合解题 | 3.5 | 3.5 | 3 | 2.5 | 可做，但主动决策密度高，桌面背景价值较低 |
| D. WorldBox 式完整文明沙盒 | 5 | 2 | 1 | 3 | 不建议首作；系统和内容乘法失控 |
| E. Universe Sandbox / SpaceEngine 式科学宇宙 | 4 | 1.5 | 1 | 3.5 | 不建议；需要另造一套科学模拟与尺度引擎 |

### 6.1 A：生态星球 / 创世盆景

这是市场、技术和桌面形态交集最大的方向：

- Equilinox 证明放松、低多边形生态游戏可获得高口碑；
- The Sapling 证明单人开发也能卖“演化”，同时暴露真实个体模拟的性能代价；
- Reus 2 证明按单个星球组织关卡和长期遗产，可以给沙盒明确结构；
- Aquarium 已验证 Leisure Engine 的水体、生物表现、长期运行和桌面策略。

关键取舍是：**模拟生态位和种群，不模拟每一个细胞、关节或神经元。**

### 6.2 B：抽象银河培养皿

以 100–500 个星系节点、若干帝国和事件链构成“银河水族箱”：

- 观察疆域扩张、分裂、战争、技术和异常事件；
- 用神力制造虫洞、资源繁荣、太阳风暴、和平条约；
- 桌面上只显示星图与缓慢变化的疆域，正常窗口显示历史和关系。

它比生态星球更容易获得稳定性能，也很适合深色桌面；但 Galimulator 的评价量表明市场更窄，生物和星球的情感连接也更弱。更适合在主产品验证后作为“银河陈列架”，承接已完成星球，而不是首发主循环。

### 6.3 C：生态组合解题

它能通过有限棋盘、回合或卡牌显著控制模拟范围，但玩家必须频繁阅读数值并做选择，与“放在桌面上自己生长”的承诺冲突。可以把关卡设计方法借给 A 方向，不必照搬其高操作密度。

### 6.4 D / E：不建议方向

- 完整文明沙盒的每个系统都会与其他系统相乘：寻路影响经济，经济影响战争，战争影响历史，历史又需要 UI 与叙事解释。
- 科学宇宙的困难不只是算引力，还包括单位、精度、碰撞、时间缩放、稳定性、极端参数、相机与用户教育。
- 二者都很难在 8–12 周内做出能证明商业价值的垂直切片，因此不适合当前单人项目的风险结构。

---

## 7. 推荐方案：“桌面创世盆景”

### 7.1 一句话卖点

> 在一颗会自己呼吸的小星球上播种生命、改变气候、观察物种兴衰；工作时，它会安静地生活在 Windows 桌面图标之后。

### 7.2 玩家循环

1. 选择一个生态实验：让荒芜星球出现稳定食物网、让两个竞争种共存、在周期性旱灾中维持生命等。
2. 旋转/缩放星球，查看温度、水分、肥力、植被、猎物与捕食压力。
3. 使用雨、热、风、肥力、播种、迁徙引导等神力。
4. 加速时间，观察扩散、繁殖、迁徙和连锁反应。
5. 聚焦少量命名代表个体，形成“第一只跨过沙漠的动物”一类微故事。
6. 达成稳定条件后，把星球加入星图档案，解锁新物种、环境与规则变体。
7. 将当前星球设为桌面背景，之后再回来查看变化摘要。

### 7.3 模拟模型

建议使用两层世界：

#### 权威生态层

- 64×32 到 128×64 个球面/立方球面格；
- 每格保存温度、水分、肥力、光照、植被量等连续场；
- 每物种保存分格种群、能量、年龄结构的简化统计；
- 扩散、捕食、繁殖和死亡使用确定性固定步长；
- 个体故事从种群事件中抽样生成，不反过来支配全部计算。

#### 可视表现层

- 500–5,000 个实例化植物或装饰；
- 100–300 个可见动物代表；
- GPU 粒子承担雨、花粉、孢子、火山灰和神力反馈；
- 只在镜头附近创建高细节动画，远处用群落密度、颜色和粒子表达。

这样能让模拟成本大体随“格子 × 物种”增长，而不是随每个个体的感知和寻路增长。

### 7.4 目标与失败

首版不需要传统 Game Over，但需要可判断的实验结果：

- 在规定时代内维持三层食物网；
- 将极端温差降到可居住区间；
- 让濒危种恢复到最小有效种群；
- 在不消灭本地种的情况下引入新物种；
- 让星球跨过旱季而不发生连锁崩溃。

失败要给出因果摘要，例如“水分下降 → 植被减少 → 草食种迁出 → 捕食者灭绝”，而不是只显示红字。

### 7.5 美术策略

- 采用强轮廓、低多边形或模型化自然风格，避免与科学模拟比较写实精度；
- 星球直径小、构图稳定，保证缩到桌面上仍能读出昼夜、云、植被和生物迁徙；
- 物种变化优先通过体型、颜色、角/鳍/叶形等有限模块表现，不做无限程序骨骼；
- 每个生态事件都应有远距离可读的颜色、密度或运动变化。

### 7.6 产品与价格结构

建议首发内容：

- 8–12 个实验星球；
- 1 个自由沙盒；
- 6–10 个基础物种家族；
- 星球档案与物种图鉴；
- 正常窗口和 Windows 桌面背景；
- 简体中文与英文；
- 本地存档、Steam 成就与 Cloud；
- 不承诺 Workshop，先保证稳定种子与导入导出格式。

如果垂直切片能证明主动模式有 3–5 小时明确内容，并且沙盒能持续产生差异，建议验证 9.99–14.99 美元；如果最终只剩被动桌面收集，应按桌面放置游戏重新定价和缩减承诺。

---

## 8. 是否值得与 Windows 桌面背景结合

### 8.1 结论：值得，但必须是可选观察模式

适配度高的原因：

- 生态和银河模拟即使没有输入也会产生可观看变化；
- 球体、云层、昼夜和迁徙具有天然动态壁纸价值；
- 玩家离开完整游戏后仍会对“我的世界现在怎样了”产生回访动机；
- Leisure Engine 已经具备宿主、托盘、点击穿透、注意力/电池策略和实战项目，不需要从零搭系统。

不应把完整游戏直接塞进桌面的原因：

- 桌面图标、拖拽与系统右键必须优先；
- 图标后的窗口不适合复杂点击、悬浮提示和数据图表；
- 神力误触会破坏世界，也会破坏用户对桌面的信任；
- 长时间运行会放大 CPU、GPU、显存、音频和稳定性问题。

### 8.2 两种模式的明确合同

| 项目 | 正常游戏窗口 | 桌面背景 |
|---|---|---|
| 主要目的 | 决策、实验、检查数据 | 观察、陪伴、回访提醒 |
| 输入 | 完整鼠标键盘 | 默认点击穿透；托盘返回游戏 |
| UI | 完整 | 默认无 UI，只允许极简状态角标且可关闭 |
| 渲染 | 60 FPS 目标 | AC 默认 30 FPS，电池默认 15 FPS |
| 模拟 | 4–10 Hz，支持加速 | 1–2 Hz 粗粒度，不追赶渲染帧 |
| 声音 | 用户控制 | 默认静音 |
| 灾难 | 玩家主动触发 | 不自动触发不可逆灾难 |
| 全屏应用 | 继续/暂停由设置决定 | 默认停止渲染和正常模拟 |
| 低电量 | 降级 | 默认暂停或隐藏 |

### 8.3 Windows 平台风险

这里存在一个需要明确接受的工程事实：Microsoft 官方 `IDesktopWallpaper` 接口管理的是壁纸图片、位置、颜色和幻灯片，没有提供把任意实时 HWND 作为动态壁纸的正式方法。[Microsoft Learn](https://learn.microsoft.com/en-us/windows/win32/api/shobjidl_core/nn-shobjidl_core-idesktopwallpaper)

Leisure Engine 采用业界常见的 Explorer `WorkerW` / `Progman` 窗口挂接方式。`SetParent` 本身是正式 Win32 API，但 WorkerW 层级不是公开稳定的动态壁纸合同；Microsoft 还提醒跨 DPI awareness 的父子窗口可能出现失败或意外行为。[SetParent](https://learn.microsoft.com/en-us/windows/win32/api/winuser/nf-winuser-setparent)

因此桌面背景功能应当：

- 明确标为 Windows 可选功能，失败时安全回退普通窗口；
- 不覆盖或永久修改用户原壁纸设置；
- 进入和退出都保存、验证并恢复窗口父级和样式；
- Explorer 重启后重新发现宿主，失败则停止而不是反复抢占；
- 首版只承诺单显示器，再逐步验证多显示器、不同 DPI 与显示热插拔；
- 与 Wallpaper Engine、Lively 等其他动态壁纸宿主并存时提示用户选择，而不是相互争夺；
- 默认使用 D3D12，Vulkan 作为显式兼容路径，不把双后端桌面一致性当作首发卖点。

### 8.4 功耗合同

Microsoft 对后台应用的原则是：不可见、不可听时应避免使用资源、定时唤醒 CPU 或等待垂直同步。[Microsoft Learn](https://learn.microsoft.com/en-ca/windows/apps/performance/power)

对本产品意味着：

- 桌面被全屏应用遮挡时停止 GPU 提交；
- 隐藏、锁屏、睡眠、远程会话和 Explorer 不可用时进入事件等待；
- 生态模拟与渲染解耦，15 FPS 不等于每秒做 15 次全世界模拟；
- 电池节能、低电量和用户忙碌时自动降级；
- 所有策略可由用户关闭，但默认值应保护工作负载和续航；
- 用 ETW/WPA、长时间 soak 和实际笔记本功耗验证，而不是只看单帧 GPU 时间。

### 8.5 无人看管时的公平性

桌面世界不能惩罚正在工作的用户。推荐规则：

- 桌面模式只执行温和生态变化，危险事件冻结到下一次主动打开；
- 离线追赶设置上限，例如最多模拟 2 小时，并使用聚合步长；
- 若某物种将灭绝，进入“濒危冻结”并等待玩家处理；
- 返回游戏时给出 3–5 条因果摘要和时间线，而不是弹出系统通知；
- 任何托盘通知默认关闭，避免把陪伴软件变成干扰源。

---

## 9. 建议架构

### 9.1 数据流

```text
确定性生态核心（CPU / SoA / fixed step）
            │
            ├── 星球格网与种群快照 ──→ 正常窗口表现（60 FPS）
            │
            ├── 降采样观察快照 ─────→ 桌面背景表现（15/30 FPS）
            │
            └── 事件流 ─────────────→ 时间线、图鉴、存档、成就
```

正常窗口和桌面背景应消费同一权威世界，不维护两个分叉存档。渲染只能提交意图，不直接修改生态数组；所有神力进入命令队列，在固定模拟边界执行，以保证存档重放和问题复现。

### 9.2 时间与精度

- 生态核心使用固定步长和确定性随机数；
- 活跃模式按真实时间积累 4–10 次生态步/秒，快进可批量执行；
- 桌面模式 1–2 次生态步/秒，必要时使用更大的聚合时间步；
- 渲染插值独立进行；
- 星球范围内使用引擎单精度坐标即可；
- 若以后加入星图，只把星系位置作为逻辑数据，不尝试在一个浮点世界中同时渲染地表和银河。

### 9.3 首版性能目标（验证门，不是已达保证）

| 场景 | 目标 |
|---|---|
| 1080p 桌面、AC | 默认 30 FPS，GPU P95 ≤ 3 ms，生态步 P95 ≤ 2 ms |
| 笔记本电池 | 默认 15 FPS，低电量/节能时暂停 |
| 被全屏应用遮挡 | 0 次正常渲染提交；仅低频事件轮询 |
| 普通窗口 | 1080p 60 FPS，生态快进不阻塞输入超过 50 ms |
| 桌面 soak | 8 小时无崩溃、无持续内存增长、Explorer 重启可恢复或安全退出模式 |
| 存档 | 任意生态步边界可保存；主文件损坏可回退备份 |

### 9.4 必须建立的测试

- 相同种子、相同命令流得到相同关键种群哈希；
- 食物网在无玩家输入时不会因数值误差必然爆炸或归零；
- 15/30/60 FPS 不改变生态结果；
- 快进和批量离线步进与普通步进在容差内一致；
- Explorer 重启、显示器热插拔、DPI 改变、锁屏/解锁、睡眠/唤醒、全屏应用、RDP、GPU 设备丢失；
- 桌面模式切换前后输入焦点、父窗口、窗口样式和原窗口位置正确恢复；
- Win10/Win11 当前支持构建上的实际多小时 soak。

---

## 10. 原型路线与决策门

### 阶段 0：2–3 周技术验证

只做：

- 一颗可旋转的低模星球；
- 64×32 温度、水分、植被、草食和捕食五层格网；
- 雨和热两种神力；
- 植被颜色与 100 个动物实例随种群变化；
- 正常窗口 ↔ 桌面背景切换；
- 15/30 FPS、全屏暂停、托盘恢复和一次 8 小时 soak。

通过条件：不开 UI 也能在 30 秒视频中看出“下雨 → 植被增长 → 动物聚集”的因果；桌面模式不明显影响普通办公。

### 阶段 1：8–12 周垂直切片

- 3 个生态实验；
- 6 个物种、6 个神力；
- 时间控制、图层、因果摘要、命名代表个体；
- 一套完整昼夜/天气/声音；
- 星球档案和版本化存档；
- 简体中文和英文；
- 可公开试玩的 20–30 分钟体验。

通过条件：至少三类玩家故事能被稳定复现；测试玩家能解释失败原因；桌面模式让人愿意保持开启，而不是立刻关闭以节省资源。

### 阶段 2：商业版本

以单人全职、严格复用资产和不扩文明系统为前提，建议按 **9–15 个月**而不是“几个月”估算首个商业版本。时间主要消耗在生态调参、可解释 UI、内容、美术变体、桌面兼容矩阵和长时间稳定性，而不只是把功能写出来。

### 立即停止或转向的条件

- 原型必须依靠上千个完整个体 AI 才显得有生命；
- 没有数据面板时世界变化不可读，有数据面板时又只像电子表格；
- 8 小时桌面运行存在持续资源增长、明显风扇噪声或 Explorer 不稳定；
- 玩家只喜欢桌面外观，不愿在主动模式做生态决策；
- 为了让关卡有趣，必须加入城市、科技树、外交和战争中的两项以上。

若最后一项发生，应主动转成更纯粹的桌面盆景或抽象银河观察器，而不是继续扩大成 The Universim。

---

## 11. 最终建议

### 建议立项

立项一个**小型、可解释、聚合式生态模拟**，把“正常窗口里的上帝游戏”和“Windows 桌面上的被动观察”设计为同一世界的两种展示合同。

### 建议借鉴

- 从 WorldBox 借“直接、夸张、可组合的神力”和世界故事；
- 从 Equilinox 借放松、可读的生态需求与低成本美术；
- 从 Reus 2 借单局星球、明确目标与多局遗产；
- 从 Galimulator 借观察模式和历史事件摘要；
- 从 Rusty / Ropuka 借低干扰、可缩放、工作时不惩罚玩家的桌面伦理；
- 从 Wallpaper Engine 借全屏暂停、性能档位和多显示器作为长期质量目标。

### 明确不做

- 不复制 WorldBox 的完整文明；
- 不复制 The Universim 的时代、城市和跨星球科技；
- 不复制 Ecosystem 的身体物理与神经网络演化；
- 不复制 Universe Sandbox 的 N-body、碰撞与气候科学；
- 不复制 SpaceEngine 的 1:1 宇宙和无缝尺度。

### 一句话商业判断

**这个方向值得与 Windows 桌面背景结合，因为“持续可观察”正是上帝/生态模拟和桌面常驻产品的共同价值；但项目能否成立，取决于把模拟压缩成可解释的微型生态，而不是把桌面背景当成承担无限系统范围的理由。**

---

## 12. 主要资料

### Steam 产品页

- [WorldBox - God Simulator](https://store.steampowered.com/app/1206560/WorldBox__God_Simulator/)
- [The Universim](https://store.steampowered.com/app/352720/The_Universim/)
- [Reus 2](https://store.steampowered.com/app/1875060/Reus_2/)
- [Ruinarch](https://store.steampowered.com/app/909320/Ruinarch/)
- [Equilinox](https://store.steampowered.com/app/853550/Equilinox/)
- [The Sapling](https://store.steampowered.com/app/997380/The_Sapling/)
- [Ecosystem](https://store.steampowered.com/app/1133120/Ecosystem/)
- [Species: Artificial Life, Real Evolution](https://store.steampowered.com/app/774541/Species_Artificial_Life_Real_Evolution/)
- [Universe Sandbox](https://store.steampowered.com/app/230290/Universe_Sandbox/)
- [SpaceEngine](https://store.steampowered.com/app/314650/SpaceEngine/)
- [Galimulator](https://store.steampowered.com/app/808100/Galimulator/)
- [Solar 2](https://store.steampowered.com/app/97000/Solar_2/)
- [Wallpaper Engine](https://store.steampowered.com/app/431960/Wallpaper_Engine/Site)
- [Rusty's Retirement](https://store.steampowered.com/app/2666510/Rustys_Retirement/)
- [Ropuka's Idle Island](https://store.steampowered.com/app/3416070/Ropukas_Idle_Island/)
- [Desktop Mate](https://store.steampowered.com/app/3301060)

### Windows 文档

- [IDesktopWallpaper interface](https://learn.microsoft.com/en-us/windows/win32/api/shobjidl_core/nn-shobjidl_core-idesktopwallpaper)
- [SetParent function](https://learn.microsoft.com/en-us/windows/win32/api/winuser/nf-winuser-setparent)
- [Improve power consumption and battery life by minimizing background work](https://learn.microsoft.com/en-ca/windows/apps/performance/power)

### 本地实现依据

- [Leisure Engine Window API](../engine/include/leisure/core/window.h)
- [Leisure Engine main loop and frame pacing](../engine/include/leisure/core/engine.h)
- [Leisure Engine Windows desktop integration](../engine/src/core/platform/desktop/glfw_window.cpp)
- [Leisure Engine math aliases](../engine/include/leisure/math/math.h)
- [Leisure Engine physics API](../engine/include/leisure/physics/physics_world.h)
- [Leisure Engine terrain API](../engine/include/leisure/terrain/terrain.h)
- [Leisure Engine GPU particle system](../engine/include/leisure/render/particle_system.h)
- [Leisure Engine save system](../engine/include/leisure/serialization/save_system.h)
- [Leisure Aquarium README](../../leisure_aquarium/README.md)
- [Leisure Aquarium desktop and power policy implementation](../../leisure_aquarium/src/game_app.cpp)
