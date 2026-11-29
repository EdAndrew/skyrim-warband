# MVP（v0.1）系统设计说明书

> 版本：v1.0 ｜ 日期：2026-11-29 ｜ 依据：docs/01 需求 v0.4、docs/02 计划 v1.3、docs/04 P0 验证、docs/05 复盘
> 范围：MVP 需求 ORG-01～05、HR-07（导入）/08/09（显示）/10、RNK-01/02（预设）/08、DLG-01～03/07、META-02/03（最小）、L10N-01～06/08/10

---

## 1. 设计目标与约束

**目标**
1. 在 SMF 面板（F1）里静态展示编制树、名册和档案卡。
2. 职位系统和军衔系统各自独立，只通过“编制军衔区间”只读关联。
3. 一个战团话题：11 名在岗随从说专属台词（docs/01 US-4 的“12 名在岗成员”含统帅本人），其他成员按职务等级说通用台词。艾什的缺员变体、瑟拉娜的未入团台词属于 v0.2。
4. 所有数据来自本地 JSON 文件；游戏内唯一的写操作是保存设置。
5. 英文基准；简体中文由独立的翻译 MOD 提供。

**约束**
| 约束 | 来源 |
|---|---|
| 在 1.6.1170 上开发，同一个 DLL 兼容 1.7.104（CommonLibSSE-NG + 地址库） | docs/03 |
| ESP 只依赖 Skyrim.esm，不依赖任何随从插件 | 需求 6.2，S-3 已验证 |
| 不写 Papyrus 脚本；不使用联合存档（v0.2 才引入） | MVP 范围 |
| 所有游戏对象的读写都在主线程执行，界面线程只读快照 | 需求 6.4 |
| 卸载安全：删除 MOD 后读档不报错 | MVP 完成定义 |

**非目标**：游戏内任免和授衔、联合存档、视觉小说式场景、头像、实时位置以外的运行时玩法。

---

## 2. 总体架构

~~~mermaid
flowchart TB
    subgraph FILES[本地文件]
        PRESET[presets/default/*.json]
        LADDER[rank/ladder.json]
        FORMS[esp_forms.json]
        LANG["lang/{code}/ui.json, data.json"]
        SETTINGS[settings.json]
    end
    subgraph DLL[SkyrimWarband.dll]
        CORE[core：入口、设置、路径、JSON、日志]
        L10N[l10n：本地化]
        LOADER[data：加载器 + 校验器]
        DOMAIN[domain：Roster 快照]
        POST[PostSystem 职位系统]
        RANK[RankSystem 军衔系统]
        RES[game：Resolver 表单解析与运行时状态]
        SYNC[game：FactionSync 阵营同步]
        HEALTH[game：Health 健康检查]
        UI[ui：编制总览、名册、档案、设置、开发者工具]
    end
    ESP[SkyrimWarband.esp + Strings + SEQ]
    SMF[SKSE Menu Framework]
    GAME[Skyrim 引擎]

    PRESET --> LOADER
    LADDER --> LOADER
    LOADER --> DOMAIN
    DOMAIN --> POST
    DOMAIN --> RANK
    RANK -. 只读：成员军衔等级 .-> POST
    FORMS --> RES
    LANG --> L10N
    SETTINGS --> CORE
    DOMAIN --> SYNC
    POST --> SYNC
    RANK --> SYNC
    RES --> SYNC
    SYNC --> GAME
    RES --> GAME
    ESP --> GAME
    POST --> UI
    RANK --> UI
    RES --> UI
    HEALTH --> UI
    L10N --> UI
    UI --> SMF
~~~

### 2.1 分层规则
| 层 | 目录 | 可以依赖 | 不可以依赖 |
|---|---|---|---|
| domain（领域） | src/domain | 标准库 | RE、SKSE、SMF、nlohmann |
| data（数据加载） | src/data | domain、nlohmann、core | RE、SMF |
| game（游戏适配） | src/game | domain、core、CommonLib | SMF |
| l10n / core | src/l10n、src/core | CommonLib（日志、路径） | SMF |
| ui（界面） | src/ui | 以上全部 + SMF 头文件 | 直接修改游戏对象 |

**domain 层不依赖游戏**，因此可以写成独立的单元测试（第 12 节）。职位系统只通过接口 IRankQuery 读取军衔，军衔系统不引用任何职位类型，代码层面保证二者解耦。

### 2.2 源码目录（由当前骨架重构而来）
~~~
src/
├─ core/     Plugin.cpp、Settings、Paths、Json
├─ l10n/     Localization
├─ domain/   Types.h、Roster、Validator、PostSystem、RankSystem
├─ data/     Loader（JSON → domain）
├─ game/     FormRef、EspForms、Resolver、FactionSync、Health、DevTools
└─ ui/       UI（注册）、OrgTreePage、RosterPage、ProfilePanel、SettingsPage、DevToolsPage、Widgets
tests/       domain 单元测试（Catch2，独立目标）
tools/       gen_esp_forms.py、make_strings_copies.py、package.py
esp/         SkyrimWarband.esp、SEQ/、Strings/（英文）——Spriggit 上线前以二进制入库
~~~

---

## 3. 运行时生命周期

~~~mermaid
sequenceDiagram
    participant SKSE
    participant Main as 主线程
    participant UI as 渲染线程（SMF）
    SKSE->>Main: SKSEPluginLoad
    Main->>Main: 设置加载 → 本地化初始化
    Main->>Main: 加载并校验配置 → 发布 Roster 快照
    Main->>UI: 注册 F1 页面
    SKSE->>Main: kDataLoaded
    Main->>Main: 解析 ESP 表单清单（阵营）
    Main->>Main: 解析成员表单（TESNPC）、判断是否安装
    Main->>Main: FactionSync：向成员基础表单注入阵营
    Main->>Main: 静态健康检查 → 发布 Runtime 快照
    SKSE->>Main: kPostLoadGame / kNewGame
    Main->>Main: 刷新运行时状态（是否随行、位置、存活）
    UI->>UI: 每帧读取快照并绘制
    UI->>Main: 面板打开时每 0.5 秒投递一次刷新任务
    Main->>Main: 刷新运行时状态 → 发布新快照
~~~

| 时机 | 做什么 | 失败时 |
|---|---|---|
| 插件加载 | 读设置、本地化、读取并校验全部配置，生成只读 Roster | 配置错误不阻止加载：丢弃坏记录，错误写入校验报告并在面板顶部提示 |
| kDataLoaded | 解析阵营和成员表单；注入阵营；静态健康检查 | ESP 未启用 → 跳过阵营注入，健康检查报错 |
| 读档 / 新游戏 | **重新注入阵营**（读档会覆盖基础表单）；刷新运行时状态 | — |
| 面板打开 | 按 0.5 秒节流刷新运行时状态 | 面板关闭时零开销 |

---

## 4. 领域模型

~~~cpp
namespace SW::Domain
{
    enum class MemberStatus { Active, Designate, Recruiting, NotJoined, Left };       // 配置中的人事状态
    enum class Track { Regular, Smart };                                             // NFF 正规军 / 智能军官
    enum class UnitKind { Command, Council, Department, Regiment, Squad, Detachment };
    enum class PostGrade : std::uint8_t { Unassigned = 0, Soldier, Officer, Squad, Department, Council, Supreme };
    enum class Role { Command, Staff, Melee, Mage, Healer, Ranged, Scout, Clerk, Storekeeper, Other };
    enum class AssignmentMode { Formal, Acting, Concurrent, Designate };              // 任 / 暂 / 兼 / 拟
    enum class RankType { Regular, Brevet, Honorary };                               // 正式 / 临时 / 名誉
    enum class RankCategory { Enlisted, Nco, CompanyOfficer, FieldOfficer, General, Supreme };
    enum class RankFit { Fit, UnderRanked, OverRanked, Unranked };                   // 派生结果，不入存档

    struct FormRef { std::string plugin; std::uint32_t localId{ 0 }; };              // "SofiaFollower.esp|0x0012C4"

    struct Member {
        std::string id, name, title, bio, notes, joined, identityFaction;            // identityFaction 例：SW_ID_Sofia
        std::optional<FormRef> form;
        std::optional<std::uint32_t> nexusId;
        MemberStatus status{ MemberStatus::Active };
        Track track{ Track::Smart };
    };
    struct Unit { std::string id, name, parent, location; UnitKind kind; int order{ 0 }; };
    struct RankRange { int min{ 0 }, max{ 0 }; };                                    // 军衔等级 1..13
    struct Post {
        std::string id, unit, name;
        PostGrade grade; Role role; RankRange range;
        int slots{ 1 }; bool chief{ false }; int order{ 0 };
    };
    struct Assignment { std::string member, post, since; AssignmentMode mode; bool primary{ true }; };
    struct RankDef { std::string code; int level; RankCategory category; };          // R1..R13
    struct RankGrant { std::string member, rank, since; RankType type{ RankType::Regular }; };

    struct Roster {                                                                   // 加载后不可变
        std::vector<Member> members; std::vector<Unit> units; std::vector<Post> posts;
        std::vector<Assignment> assignments; std::vector<RankDef> ladder; std::vector<RankGrant> grants;
        std::unordered_map<std::string, std::size_t> memberIndex, unitIndex, postIndex, rankIndex;
    };
}
~~~

**显示文字**：name、title、bio 等字段存英文基准；界面显示时用 L10n::Data("member.{id}.name", member.name) 叠加翻译。

### 4.1 职位系统（PostSystem，只读）
~~~cpp
class PostSystem {
public:
    PostSystem(const Roster& a_roster, const IRankQuery& a_ranks);
    std::vector<const Unit*>       Children(std::string_view a_unit) const;      // 按 order 排序
    std::vector<const Post*>       PostsOf(std::string_view a_unit) const;
    std::vector<const Assignment*> HoldersOf(std::string_view a_post) const;
    std::vector<const Assignment*> AssignmentsOf(std::string_view a_member) const; // 主岗在前
    const Assignment*              PrimaryOf(std::string_view a_member) const;   // 无主岗 = 待分配
    Headcount                      CountOf(std::string_view a_unit) const;       // 递归统计：在岗 / 编制
    RankFit                        FitOf(const Assignment& a_assignment) const;  // 编制军衔区间比较
    PostGrade                      GradeOf(std::string_view a_member) const;     // 主岗职务等级，供阵营同步
};
~~~
- “在岗”只计 Formal、Acting、Concurrent；Designate（拟任）单独统计，显示为“拟”。
- 兼岗出现在每个对应岗位节点下，并标注“兼”。

### 4.2 军衔系统（RankSystem，只读）
~~~cpp
struct IRankQuery { virtual std::optional<int> LevelOf(std::string_view a_member) const = 0; };

class RankSystem final : public IRankQuery {
public:
    explicit RankSystem(const Roster& a_roster);
    const RankGrant*   GrantOf(std::string_view a_member) const;
    const RankDef*     DefOf(std::string_view a_code) const;
    std::string        TitleKey(std::string_view a_code, std::string_view a_scheme) const; // "rank.A.R8"
    std::optional<int> LevelOf(std::string_view a_member) const override;
    bool               EtiquetteLess(const Member& a, const Member& b) const;  // 军衔高 → 在衔早 → 入团早 → id
};
~~~
- 名誉衔照常显示称谓并参与区间比较，界面另加“名誉”标记；它不进入指挥序列（v0.2 起生效）。
---

## 5. 本地配置文件

### 5.1 文件布局
~~~
Data/SKSE/Plugins/SkyrimWarband/            （主 MOD 随附，只读）
├─ settings.json                            默认设置
├─ esp_forms.json                           ESP 表单清单（工具从 ESP 生成，见 8.4）
├─ rank/ladder.json                         军衔序列 R1～R13                      ← 军衔系统
├─ presets/default/
│   ├─ manifest.json                        预设名称、版本、作者
│   ├─ members.json                         成员（共享）
│   ├─ units.json                           编制单位                              ← 职位系统
│   ├─ posts.json                           岗位                                  ← 职位系统
│   ├─ assignments.json                     任职                                  ← 职位系统
│   └─ rank_grants.json                     授衔                                  ← 军衔系统
└─ lang/en/ui.json, data.json               英文基准文本

Documents/My Games/Skyrim Special Edition/SKSE/SkyrimWarband/settings.json   用户设置（唯一写入的文件）
~~~

### 5.2 文件格式（示例）
~~~json
// members.json
{ "members": [
  { "id": "sofia", "name": "Sofia", "form": "SofiaFollower.esp|0x0012C4",
    "identityFaction": "SW_ID_Sofia", "status": "active", "track": "smart",
    "joined": "4E201-09-17", "nexusId": 2180,
    "bio": "Talkative and curious - a born spymaster.",
    "notes": "Her reports may smell of mead; cross-check with Personnel." }
] }

// units.json
{ "units": [
  { "id": "hq",    "name": "High Command",           "kind": "command",    "parent": "",      "order": 0 },
  { "id": "admin", "name": "Administrative Council", "kind": "council",    "parent": "hq",    "order": 1 },
  { "id": "intel", "name": "Intelligence Office",    "kind": "department", "parent": "admin", "order": 5 }
] }

// posts.json
{ "posts": [
  { "id": "intel.head", "unit": "intel", "name": "Director", "grade": "department",
    "role": "staff", "rankRange": ["R9", "R11"], "slots": 1, "chief": true, "order": 0 }
] }

// assignments.json
{ "assignments": [
  { "member": "sofia", "post": "intel.head", "mode": "acting", "primary": true, "since": "4E201-09-17" },
  { "member": "sofia", "post": "logistics.chestKeeper", "mode": "concurrent", "primary": false }
] }

// rank/ladder.json
{ "ranks": [
  { "code": "R1", "level": 1, "category": "enlisted" },
  { "code": "R8", "level": 8, "category": "companyOfficer" },
  { "code": "R13", "level": 13, "category": "supreme" }
] }

// rank_grants.json
{ "grants": [
  { "member": "sofia",  "rank": "R8", "type": "regular",  "since": "4E201-09-17" },
  { "member": "altair", "rank": "R9", "type": "honorary" }
] }

// esp_forms.json（工具生成，勿手改；下面的 FormID 为示例值）
{ "plugin": "SkyrimWarband.esp",
  "forms": { "SW_Warband": "0x000D62", "SW_Rank": "0x000D63", "SW_PostGrade": "0x000D64", "SW_ID_Sofia": "0x000D67" } }
~~~
- 军衔称谓不写在 ladder.json 里，而是本地化键 rank.{方案}.{代码}（例如 rank.A.R8 = “Captain” / “上尉”），三套方案都在 lang 文件中。
- 预设里的显示文字一律英文；中文由翻译 MOD 的 lang/zh-CN/data.json 按键覆盖（member.sofia.name、unit.intel.name、post.intel.head.name……）。
- 日期用泰姆瑞尔历字符串（4E201-09-17），MVP 只做显示。

### 5.3 校验规则
| 编号 | 规则 | 级别 | 处理 |
|---|---|---|---|
| V01 | JSON 语法错误 | 错误 | 整个文件不加载 |
| V02 | id 重复（成员、单位、岗位、军衔代码） | 错误 | 保留第一条，丢弃后续 |
| V03 | 引用不存在：岗位→单位、任职→成员/岗位、授衔→成员/军衔、单位→上级单位 | 错误 | 丢弃该条记录 |
| V04 | 单位树存在环，或有多个根 | 错误 | 断开成环的边，只保留第一个根 |
| V05 | FormRef 格式错误 | 错误 | 该成员视为“无表单” |
| V06 | 成员有多个主岗 | 警告 | 取第一个，其余视为兼岗 |
| V07 | 岗位任职人数超过 slots | 警告 | 照常显示，标注“超编” |
| V08 | rankRange 越界或下限大于上限 | 错误 | 该岗位不做区间比较 |
| V09 | 成员有多条授衔记录 | 警告 | 取最后一条 |
| V10 | 在岗成员（active）没有主岗 | 提示 | 显示为“待分配” |
| V11 | 枚举值未知（status、mode、grade……） | 错误 | 用默认值并记录 |

校验结果汇总成 ValidationReport：日志逐条输出，面板顶部显示“配置有 N 个错误、M 个警告”。**校验永远不让游戏崩溃**。

---

## 6. 游戏适配层

### 6.1 EspForms（ESP 表单清单）
- 读取 esp_forms.json，用 TESDataHandler::LookupForm（TESFaction 类型，参数为局部 ID 和插件名） 解析出所有 SW_ 阵营。
- 插件未启用（LookupLoadedModByName / LookupLoadedLightModByName 都找不到）→ 健康检查报错，阵营注入跳过。

### 6.2 Resolver（成员表单与运行时状态）
| 数据 | 获取方式 | 时机 |
|---|---|---|
| 是否安装 | 成员插件是否已加载 + LookupForm（TESNPC 类型）成功 | kDataLoaded |
| 是否在附近 | ProcessLists::ForEachHighActor 按基础表单匹配 | 刷新时 |
| 是否随行 | Actor::IsPlayerTeammate | 刷新时 |
| 所在地点 | GetCurrentLocation 的名称 | 刷新时 |
| 是否死亡 | Actor::IsDead | 刷新时 |

运行时状态写入 RuntimeSnapshot（每个成员一条），只在主线程生成。

### 6.3 FactionSync（阵营同步）——方案调整
S-2 验证的是“角色级”加入（Actor::AddToFaction，随存档保存）。MVP 改为以“**基础表单级**”注入为主：

| 对比 | 基础表单注入（TESNPC::factions，主方案） | 角色级加入（Actor::AddToFaction，备用） |
|---|---|---|
| 生效范围 | 所有实例，包括当前未加载的 NPC | 只对当前已加载的角色 |
| 存档 | 不写存档，每次 kDataLoaded 按 JSON 重新注入 | 写进存档 |
| 配置变更 | 改 JSON 重启即生效，不残留 | 旧的阵营身份会残留在存档里 |
| 卸载 | 删除 MOD 即完全消失 | 存档里留有失效引用（游戏会忽略） |
| 风险 | 已实测（S-10）；读档后需重新注入 | 已实测可行（S-2） |

注入内容（幂等：先移除已有的 SW_ 阵营条目再写入）：
| 阵营 | 等级 | 条件 |
|---|---|---|
| SW_Warband | 0 | 状态为 active 的成员 |
| SW_Rank | 军衔等级 - 1（0～12） | 有授衔记录 |
| SW_PostGrade | 主岗职务等级（0～6，0 = 待分配） | 同上 |
| SW_ID_xxx | 0 | 成员配置了 identityFaction 且清单里存在 |

**S-10 已验证（2026-11-29，见 docs/04 3.6）**：GetInFaction 能识别基础表单注入的阵营；阿芙洛黛琳等成员均生效。**读档会覆盖注入结果，因此 FactionSync 必须在 kDataLoaded、kPostLoadGame、kNewGame 三个时机各执行一次**（幂等）。若个别成员无效，再对该成员回退为角色级加入。

### 6.4 Health（健康检查）
| 编号 | 检查 | 级别 |
|---|---|---|
| H01 | SkyrimWarband.esp 未启用 | 错误 |
| H02 | 配置校验有错误 / 警告 | 错误 / 警告 |
| H03 | Fuz Ro D-oh 未安装（检查 Data/SKSE/Plugins 下的 DLL） | 警告 |
| H04 | 界面语言为中文，但 SMF 的 EnableChinese 未开启（读取 SKSEMenuFramework.ini） | 警告 |
| H05 | 有成员的插件未安装 | 提示（名册中逐个标“未安装”） |
| H06 | 某成员阵营注入失败 | 警告 |

结果以面板顶部提示条显示，点开可看详情。
---

## 7. 界面设计

### 7.1 页面
栏目名称：天际战团 / Skyrim Warband（按加载时的界面语言确定）。

| 页面 | 内容 | 需求 |
|---|---|---|
| 编制总览 | 左侧编制树，右侧档案面板 | ORG-01、ORG-03、ORG-05、HR-08、HR-09 |
| 成员名册 | 可排序、可搜索的表格，选中后在下方显示档案面板 | ORG-02、ORG-04、RNK-08 |
| 设置 | 界面语言、军衔称谓方案、详细日志（骨架已有） | META-02 |
| 开发者工具 | 阵营测试、配置重载结果；仅当 settings.json 的 devTools 为 true 时注册 | — |

每个页面顶部都有健康检查提示条（无问题时不显示）。

### 7.2 编制总览
- 左右两栏（BeginChild，左 45%）。
- 树节点规则：

| 节点 | 显示 | 交互 |
|---|---|---|
| 单位 | “统帅部 · 主官 抓根宝 · 4/5”；虚编单位后缀“（虚编）”，缺席部门后缀“（缺席）” | TreeNodeEx，前两层默认展开 |
| 岗位 | “◆ 部长  索菲亚〔暂〕 ⚠”；空岗显示“（虚位以待）” | 叶子节点，可选中 |
| 兼岗 | 同上，标记〔兼〕 | 同上 |

- ⚠ 悬停提示：“低衔高职：上尉 / 编制区间 少校～上校”。
- 选中岗位上的成员 → 右侧档案面板显示该成员。

### 7.3 成员名册
| 列 | 内容 | 可排序 |
|---|---|---|
| 姓名 | 本地化显示名 + 称号 | ✅ |
| 职务 | 主岗名称（有兼岗时加“+1”，悬停列出） | — |
| 任职 | 任 / 暂 / 兼 / 拟 / 待分配 | — |
| 军衔 | 当前方案称谓；名誉衔加标记；职衔不符加 ⚠ | ✅（礼仪顺序） |
| 隶属 | 主岗所在单位 | ✅ |
| 状态 | 在岗 / 随行中 / 驻地 / 拟入团 / 招募中 / 未入团 / 未安装 / 阵亡 | ✅ |
| 轨道 | NFF 正规军 / 智能军官 | — |

- 顶部搜索框按姓名过滤；默认按礼仪顺序排序（军衔 → 在衔时间 → 入团时间）。
- 状态的判定优先级：未安装 > 阵亡 > 配置状态（招募中、未入团、拟）> 随行中 > 在岗。

### 7.4 档案面板
三块内容：
1. **职务**：主岗、兼岗、任职方式、职务等级、编制军衔区间、是否符合。
2. **军衔**：称谓、等级代码、类别、类型（正式 / 名誉）、授衔日期。
3. **其他**：隶属、轨道、状态、所在地点、来源插件和 FormID、简介、备注、N 网编号。

### 7.5 本地化键命名
| 前缀 | 用途 | 例 |
|---|---|---|
| menu.* | 栏目和页面名 | menu.roster |
| org.* / roster.* / profile.* | 各页面固定文字 | roster.col.rank |
| health.* | 健康检查提示 | health.espMissing |
| status.* / mode.* / grade.* / role.* / track.* | 枚举显示 | mode.acting |
| rank.{方案}.{代码} | 军衔称谓（ui.json） | rank.B.R11 = Tribune / 护民官 |
| member.{id}.* / unit.{id}.name / post.{id}.name | 数据文字（data.json） | member.sofia.bio |

---

## 8. ESP 与对话设计

### 8.1 记录清单（SkyrimWarband.esp）
| 类型 | EditorID | 说明 |
|---|---|---|
| FACT | SW_Warband | 战团成员资格（等级 0） |
| FACT | SW_Rank | 军衔等级 0～12 对应 R1～R13 |
| FACT | SW_PostGrade | 职务等级 0～6（0 = 待分配） |
| FACT | SW_ID_Recorder … SW_ID_Yuki | 11 个身份阵营（记录者、安妮亚、索菲亚、艾什、莱迪亚、奈莎、阿芙、奥妮安、奥璃、阿泰尔、由希）；吉奥妮到岗后再加 |
| QUST | SW_DialogueQuest | Start Game Enabled，优先级 50 |
| DLBR | SW_ReportBranch | 顶层分支 |
| DIAL | SW_ReportTopic | 玩家选项 “[Warband] Report your post.” |
| INFO × 14 | — | 11 条专属 + 3 条通用（见 8.2） |

- 主文件只有 Skyrim.esm；加 **ESL 标记**（不占普通插件槽位），所有 FormID 必须在 0x800～0xFFF 之间（CK 从 0xD62 开始分配，约 670 条余量，足够 MVP）。
- 本地化插件；附带 SEQ 文件。
- 测试插件（SW_Test*）在正式插件完成后废弃。

### 8.2 回应顺序与条件
游戏按顺序取第一条满足条件的回应，所有回应都要求 GetInFaction SW_Warband == 1：

| 顺序 | 回应 | 附加条件 |
|---|---|---|
| 1～11 | 成员专属台词（文本见 docs/01 第 7 节） | GetInFaction SW_ID_xxx == 1 |
| 12 | 通用 · 队级及以上 | GetFactionRank SW_PostGrade >= 3 |
| 13 | 通用 · 士兵岗 / 军官岗 | GetFactionRank SW_PostGrade >= 1 |
| 14 | 通用 · 待分配 | 无 |

MVP 的岗位是静态的，专属台词只按身份判断；“身份 + 岗位”的联合条件留到 v0.2 有调岗功能时再加。

### 8.3 文本与语音
- 文本全部写英文，翻译走 xTranslator，生成 _chinese 文件放进翻译 MOD。
- 不做配音，依赖 Fuz Ro D-oh；健康检查 H03 提示缺失。

### 8.4 ESP 工作流
> 2026-11-29 更新：MVP 插件改为由 tools/esp/build_esp.py 生成，以下 CK 流程仅在需要可视化编辑（场景、导航网格等）时使用。

1. 在 CK 里编辑（输出到 MO2 的 SkyrimWarband Dev）。
2. SSEEdit：确认 ESL 标记、本地化标记；如有新增“开局启动且带对话”的任务，重新生成 SEQ。
3. 运行 tools/gen_esp_forms.py：解析 ESP，把所有 SW_ 开头记录的 EditorID 和局部 FormID 写入 data/.../esp_forms.json。
4. 把 ESP、SEQ、英文 STRINGS 复制进仓库 esp/ 目录并提交。
5. 编译部署时，构建脚本把 esp/ 内容复制到主 MOD，并生成 8 种语言的英文 STRINGS 副本。
6. 部署后在 MO2 里禁用 SkyrimWarband Dev，避免和部署的主 MOD 重复。

---

## 9. 线程模型与数据一致性
| 线程 | 能做什么 | 不能做什么 |
|---|---|---|
| 主线程（SKSE 消息回调、TaskInterface 任务） | 读写游戏对象、生成 RuntimeSnapshot | 调用 SMF 绘制函数 |
| 渲染线程（SMF 回调） | 读取快照、绘制界面、修改界面状态、切换语言 | 调用任何 RE 函数 |

- 快照：原子化的 shared_ptr（指向只读快照）发布和读取，读写互不阻塞。
- Roster 快照在插件加载时生成，MVP 期间不变；RuntimeSnapshot 由刷新任务替换。
- 本地化状态只在渲染线程修改；主线程任务不调用 L10n（日志只写英文）。
- 性能预算：17 名成员、十几个单位，每帧绘制和每 0.5 秒的刷新都远低于 1 毫秒。
---

## 10. 日志与诊断
- 日志文件：Documents/My Games/Skyrim Special Edition/SKSE/SkyrimWarband.log；设置里开启“详细日志”后输出 debug 级别。
- 加载阶段必须记录：插件版本、游戏语言与界面语言、每个配置文件的记录数、校验报告逐条、表单解析结果（每个成员：已安装 / 未安装 / FormID 无效）、阵营注入结果。
- 日志只用英文，不调用本地化，便于在论坛和 Issue 里交流。

---

## 11. 构建、部署与打包

### 11.1 两个 MO2 MOD（开发期）
| MOD | 内容 | 来源 |
|---|---|---|
| Skyrim Warband | DLL、data/ 下全部文件、esp/ 下的 ESP + SEQ + Strings（9 种语言） | 编译后自动部署 |
| Skyrim Warband - Simplified Chinese | lang/zh-CN、Strings/SkyrimWarband_chinese.* | 编译后自动部署 |

翻译 MOD 在 MO2 中的优先级必须高于主 MOD（覆盖 _chinese 英文副本）。

### 11.2 发布包（tools/package.py）
~~~
dist/
├─ SkyrimWarband-0.1.0.zip
│   ├─ SkyrimWarband.esp
│   ├─ SEQ/SkyrimWarband.seq
│   ├─ Strings/SkyrimWarband_{english,chinese,french,german,italian,japanese,polish,russian,spanish}.*   （全部英文）
│   └─ SKSE/Plugins/SkyrimWarband.dll + SkyrimWarband/（设置、清单、军衔、预设、lang/en）
└─ SkyrimWarband-zh-CN-0.1.0.zip
    ├─ Strings/SkyrimWarband_chinese.*                                           （中文）
    └─ SKSE/Plugins/SkyrimWarband/lang/zh-CN/
~~~

### 11.3 构建方式
- 团长：CLion 打开仓库，选 release 或 debug 预设编译。
- AI 侧：D:\dev\build-skyrim-warband.bat（绕过沙箱限制，不入库）。

---

## 12. 测试策略
| 层级 | 方式 | 覆盖 |
|---|---|---|
| 领域单元测试 | Catch2，独立目标 SkyrimWarbandTests（不依赖游戏，可在 CLion 里直接运行） | 校验规则 V01～V11、在岗统计、职衔区间判断、礼仪排序、默认预设能完整加载且零错误 |
| 工具脚本 | gen_esp_forms.py 对测试 ESP 的输出比对 | 表单清单正确 |
| 游戏内验收 | US-1～US-6 检查表 | 界面、对话、语言、健康检查 |
| 存档安全 | 新开档、读已有存档、卸载 MOD 后读档 | 无崩溃、无报错 |

---

## 13. 需求追溯
| 需求 | 实现模块 |
|---|---|
| ORG-01 编制树 | PostSystem::Children / PostsOf / HoldersOf + OrgTreePage |
| ORG-02 名册表 | RosterPage + RankSystem::EtiquetteLess |
| ORG-03 档案卡 | ProfilePanel |
| ORG-04 成员状态 | Resolver + RuntimeSnapshot |
| ORG-05 空缺岗位 | PostSystem::HoldersOf 为空 + CountOf |
| HR-07 预设导入 | Loader（presets/default） |
| HR-08 任职方式 | Domain::AssignmentMode + OrgTreePage / RosterPage |
| HR-09 编制军衔区间 | PostSystem::FitOf（经 IRankQuery） |
| HR-10 岗位定义 | posts.json + Validator |
| RNK-01 军衔序列 | ladder.json + 本地化键 rank.{方案}.{代码} |
| RNK-02 预设授衔 | rank_grants.json + RankSystem::GrantOf |
| RNK-08 礼仪排序 | RankSystem::EtiquetteLess |
| DLG-01～03 对话 | SkyrimWarband.esp + FactionSync |
| DLG-07 无语音 | Fuz Ro D-oh + Health H03 |
| META-02 设置页 | SettingsPage（骨架已有） |
| META-03 健康检查 | Health H01～H06 |
| L10N-01～06、08、10 | l10n 模块、STRINGS 副本、翻译 MOD、Health H04、术语表 |

---

## 14. 新增技术验证与待定事项
| 编号 | 内容 | 时机 |
|---|---|---|
| S-10 | 基础表单注入阵营 | ✅ 已通过（需在读档后重新注入） |
| S-11 | SMF 头文件中表格排序（TableGetSortSpecs）和树节点在当前 SMF 版本下的表现 | 做名册页时顺带验证 |
| 待定 | 开发者工具在发布版中是否隐藏（建议 devTools 默认 false） | v0.1 发布前 |

---

## 15. 实施顺序（对应 WBS 3.x）
| 顺序 | 任务 | 状态 |
|---|---|---|
| 1 | 3.1 工程骨架（入口、日志、SMF 注册、MO2 部署） | ✅ 骨架已完成 |
| 2 | 源码目录重构为 core / l10n / domain / data / game / ui；加入 Catch2 测试目标 | ✅ 已完成 |
| 3 | S-10 基础表单注入验证 | ✅ 已完成 |
| 4 | 3.2.1 配置文件格式定稿 + 3.2.2 默认预设（17 人，英文） | ✅ 已完成 |
| 5 | 3.2.3 加载器与校验器 + 单元测试 | ✅ 已完成 |
| 6 | 3.3 职位系统、3.4 军衔系统 + 单元测试 | ✅ 已完成 |
| 7 | 3.6.1～3.6.2 正式 ESP：改为 tools/esp/build_esp.py 从 esp/src/plugin.json 自动生成（无需 CK），并生成 esp_forms.json | ✅ 已完成（回应须用 PNAM 串成顺序链） |
| 8 | 3.2.4 Resolver + 3.6.3 FactionSync | ✅ 已完成 |
| 9 | 3.5.1～3.5.3 编制总览、名册、档案 | ✅ 已完成 |
| 10 | 3.5.5 健康检查提示条 | ✅ 已完成 |
| 11 | 3.8.2～3.8.5 英文文本定稿、STRINGS 副本、简体中文翻译 MOD | ✅ 已完成 |
| 12 | 3.7 联调、按 US-1～US-6 验收 | ✅ 2026-11-30 验收通过；打包与 tag 推迟到发布里程碑 |