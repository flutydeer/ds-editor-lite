# 工程自动恢复（AutoRecover）方案

> 状态：⬜ 未实施（方案定稿，待实现）
> 已定的六条：
> 1. 备份只在文档不干净时存在，保存成功或放弃保存即删除。
> 2. 正文完整的备份即使解析失败也保留，只从界面隐藏并交给保留时长回收。
> 3. 原文件在崩溃后被修改过的条目，恢复后不关联原文件。
> 4. 关闭自动恢复开关先经确认，再删除现有备份。
> 5. 不提供常驻菜单入口。
> 6. 备份保留时长属于开发者选项，默认 30 天。

## TL;DR

**问题**：程序异常退出（崩溃、强杀、断电、会话注销）时，尚未保存的工程内容随进程一起消失。当前没有任何兜底手段，既没有自动保存也没有恢复入口，崩溃留下的文件只有 minidump 与日志。

**方案**：编辑期间按文档周期性把整份工程内容写进应用数据目录，正常关闭或保存成功后删除。下次启动扫描该目录，按「原文件现状」判定每份备份是否还能安全接回原工程，把需要用户决定的条目放进一个非阻塞的恢复对话框。恢复出来的文档还原工程身份并处于不干净状态，保存流程与平常一致。

---

## 1. 前提与现状

方案形状由六条既有事实决定，逐条给出依据。

| 事实 | 依据 | 对方案的影响 |
| --- | --- | --- |
| 工程文件是单份 JSON，写盘已原子化 | `DspxProjectConverter::save` 走 `QSaveFile` 且 `setDirectWriteFallback(false)`（[DspxProjectConverter.cpp](../../src/libs/ProjectConverters/DspxProjectConverter.cpp#L1386)） | 备份只需要保护这一个文件，不需要素材打包 |
| 素材与声库都是引用，不随工程复制 | 音频写绝对路径与 `workspace["diffscope"]["audio"]`（[DspxProjectConverter.cpp](../../src/libs/ProjectConverters/DspxProjectConverter.cpp#L1273)），声库写 `packageId@version[singerId]`，导入音频不落盘拷贝（[AudioFilePreparer.cpp](../../src/app/Modules/Import/AudioFilePreparer.cpp#L15)） | 备份不复制音频，恢复后缺素材复用既有的资源检查对话框 |
| 不干净状态只是内存里的指针比较 | `HistoryManager` 用 savePoint 指针判脏（[HistoryManager.cpp](../../src/libs/History/HistoryManager.cpp#L79)），撤销栈不序列化 | 崩溃后无法知道「改了哪些」，只能整份快照 |
| 崩溃时刻的代码不可依赖 | `CrashHandler` 整体在 `LITE_ENABLE_BREAKPAD` 内且只有便携包构建开启（[CrashHandler.cpp](../../src/app/Bootstrap/CrashHandler.cpp#L15)），未处理异常以外的终止路径不经过它 | 必须在编辑期周期写，不能指望退出前抢救 |
| 没有干净退出标记，也不需要 | 正常关闭必经 `confirmClose` 到 `saveDocument`（[DocumentWindowManager.cpp](../../src/app/UI/Window/DocumentWindowManager.cpp#L279)） | 备份只在文档不干净时存在，残留本身就是证据，不另造会话锁文件 |
| 多文档是多个 `AppContext`，文档标识每换代重生成 | 每个文档一个 context 与窗口（[DocumentWindowManager.h](../../src/app/UI/Window/DocumentWindowManager.h#L33)），`replaceGeneration()` 里重新创建 `DocumentId`（[DocumentSession.cpp](../../src/app/Automation/DocumentSession.cpp#L74)） | 备份器按文档挂载，身份用独立 UUID |

补充两条会影响实现的细节。

- `encodeProject(path, model)` 的 `path` 参数同时决定音频的 `relativeDir`。备份写到别处时必须传原工程路径做锚点，否则恢复后音频相对定位失效。
- 循环区域保存在 `AppStatus` 而不是模型里，备份必须用 `DspxProjectConverterUi`（[DspxProjectConverterUi.h](../../src/app/Modules/ProjectConverters/DspxProjectConverterUi.h)）编码，基类会丢掉它。

## 2. 总体结构

四层，职责单向依赖。

1. **快照器**（`AutoRecoverScheduler`，每个文档一个）：判断该不该写，在主线程编码，把字节交给后台写盘。
2. **备份仓库**（`AutoRecoverStore`，进程内共享一个实例）：目录约定、原子写入、元数据、扫描、删除、清理。
3. **判据**（扫描结果分类）：决定每条备份是静默丢弃、静默隐藏还是进恢复对话框。
4. **恢复管线**（`DocumentWindowManager` 新增入口）：复用既有的打开流程，把备份文件当作工程文件加载，然后还原文档身份。

代码落点：`AutoRecoverStore`、`AutoRecoverScheduler`（配 `AutoRecoverWriteTask`、`AutoRecoverScanTask` 两个后台任务）与判据 DTO 放在新建的 `src/app/Modules/AutoRecover/`，对话框放在 `src/app/UI/Dialogs/Recovery/`，目录入口放在 `src/app/Utils/AppAutoRecoverDirectory.h`，与既有的 `AppLogDirectory`、`AppDumpDirectory` 并列。这些源文件都在 `src/app` 下，由目录 glob 自动收集，不需要改构建脚本。

数据流：

```
history 提交 / 保存点变化
        │
        ▼
AutoRecoverScheduler ──编码──▶ QByteArray
        │                        │
        │                  后台线程 QSaveFile
        ▼                        ▼
   metadata 快照        <data>/AutoRecover/<backupId>.dspx
        │                        │
        └────────────────────────┴──▶ 启动扫描 ──▶ DocumentRecoveryDialog ──▶ 打开管线
```

## 3. 快照器

### 3.1 触发策略

双段触发，避免纯固定间隔把崩溃点落在最坏时刻。

- 文档第一次进入不干净状态后，静默 30 秒写第一份。这段时间内连续编辑不会反复触发。
- 之后每 5 分钟刷新一次。

清理时机见 3.6。

常量集中在 `AutoRecoverScheduler` 内部：`kFirstSnapshotDelayMs = 30000`、`kSnapshotIntervalMs = 5 * 60 * 1000`。

### 3.2 编码与锚点

每次快照做完整的 `encodeProject` 加 `Serializer::serialize`，不做增量。

- 锚点用文档当前的工程路径，未命名工程传空。备份文件自身的路径绝不参与编码。
- 用 `DspxProjectConverterUi` 编码以带上循环区域。
- 序列化使用不校验模式，校验错误只记录到元数据。正式保存在 `CheckError` 下会拒绝整次写入，但对备份来说，一份编出非法草稿的工程也比空文件有用。

### 3.3 线程

模型只属于应用线程，编码必须在那里完成。写盘与压缩放后台线程，`QSaveFile` 在那里提交。

每一轮快照记录编码耗时，超过 200 毫秒时写一条警告日志并按 3.7 退避。若常见工程就超过该阈值，再评估按轨分段编码，这属于后续优化，不进入首版。

### 3.4 信号源与门控

触发信号用历史变更（`undoRedoChanged`）与保存点变化（`savePointChanged`），不用 `modelChanged`。拖动与参数绘制过程中模型处于中间态，此时编码既慢又可能编出无法回读的坐标。撤销与重做是原子回滚，模型在每条命令之后都自洽，可以参与触发。

**信号不直接触发写盘，只重置空闲计时。** 写盘只有一个入口，由定时器驱动，见 3.7。撤销与重做会高频产生信号，按住撤销键时按键重复约 30 次每秒，若直连写盘会把事件循环压死。

以下状态跳过本轮快照，不排队补做。

- 会话处于 `Replacing` 生命周期（打开、新建、导入换代期间）。
- 文档已进入关闭流程。
- 上一次写盘尚未完成。

### 3.5 基线指纹

快照器为所属文档维护一份「上次干净时的磁盘指纹」，内容为工程文件的 size 与 mtime。填充时机是文档变干净的那一刻（保存成功、打开完成、撤销回到保存点），并且推迟到事件循环的下一轮取，因为换代期间文档路径还是旧的，同步取会把上一份文件的指纹记到新文档上。

恢复出来的文档从落地那一刻就是脏的，永远回不到保存点，等不到上面那个填充时机。因此恢复提交后要立刻按当时的磁盘状态补记一次指纹，否则它写出的备份没有基线，下次扫描无法证明原文件没变，会被判成「文件已变更」并把路径摘掉。

未命名工程没有指纹，这是合法的空值。备份没有基线时同样按「无法证明文件未变」处理，宁可让用户自己决定是否保留路径。

### 3.6 清理挂钩

备份的生命周期完全跟随文档的不干净状态，与「上次是否正常退出」无关。删除时机有三处。

- 保存成功，文档回到保存点。
- 撤销或重做回到保存点。
- 关闭文档时用户选择放弃保存，应用正常退出时走的是同一条确认路径。

任何一处未执行，备份就会留下，被启动扫描当作待处理条目。这正是崩溃后的预期状态，因此销毁文档对象时不做兜底删除：只有用户明确放弃保存才算数。

撤销穿越保存点会先删除备份，若随即又离开保存点，文档重新变脏但新备份要等首份延迟，最坏约有 30 秒没有备份。这是首份快照延迟带来的损失上限，属于设计内的取舍。

### 3.7 频率上界与自适应退避

写盘频率的上界由定时器保证，与用户操作频率无关。

- 历史变更与保存点变化只调用 `idleTimer.start(1000)`，单发定时器重复调用只是重置。
- 本轮写盘结束时若文档仍不干净，武装间隔定时器（首份 30 秒，之后 5 分钟）。
- 间隔定时器到点时先看 `idleTimer` 是否仍在运行。仍在运行说明最近 1 秒内还有历史变更，顺延 1 秒后再判断，直到用户停手才编码。
- 历史变更只决定「何时武装定时器」，武装本身不看工作流忙不忙。恢复流程正是趁文档忙碌时重置历史，若在武装时判断忙碌，恢复出来的文档在整个会话里都得不到备份。
- 到点时若文档暂时不能写（换代、长任务、正在询问是否退出或关闭），按 1 秒重试，不丢弃这一轮。提示被用户取消后，待写的快照就地继续，不用等他再编辑一次。只有开关关闭或应用已提交退出才是真的不写。
- 开关也是武装来源。用户在开关关闭期间编辑出来的未保存改动没有任何定时器，所以开关被打开时要给每个不干净的文档补武装一次。只订阅历史变更会漏掉这条路径，改动要等用户下次编辑才受保护。

这样按住撤销键任意时长，写盘次数仍为「每间隔一次」，不会增加。

编码耗时超过 200 毫秒时把下一次间隔翻倍，上限 30 分钟，并写一条日志。工程越大备份越稀，换取编辑不被打断。

## 4. 备份仓库

### 4.1 目录与文件布局

目录为 `AppDataPaths::applicationData()` 下的 `AutoRecover/`，与 `Logs/`、`Dumps/` 并列（[AppDataPaths.h](../../src/app/Bootstrap/AppDataPaths.h#L18)）。测试构建下该根目录由 `DSEL_TEST_DATA_ROOT` 重定向，无需额外注入点。

每个文档两份文件，扁平目录不分子目录。

```
<appdata>/AutoRecover/
    <backupId>.dspx     工程内容
    <backupId>.json     元数据
```

`<backupId>` 是独立 UUID，与 `DocumentId`、工程路径都无关。未命名工程没有路径，`DocumentId` 每次换代都变，两者都不能当身份。

每次快照都生成新的 `<backupId>`，新的一份提交成功后才删除被替换的那份。这样写入中途被强杀，上一份备份仍然完整可读。

### 4.2 元数据字段

```jsonc
{
  "schema": 1,
  "backupId": "…uuid…",
  "originalPath": "C:/Music/话本.dspx",   // 未命名工程为空串
  "projectName": "话本",
  "writtenAt": "2026-12-11T14:32:11+08:00",
  "appVersion": "0.9.0",
  "contentSize": 234567,
  "baseline": { "size": 231001, "modifiedMs": 1765423131000 },  // 可为空
  "validationError": "",                                        // 空表示序列化没有报错
  "skipped": false                                              // 解析失败被隐藏时为 true
}
```

`schema` 用于将来演进。读到未知的更高版本时不参与恢复，按解析失败处理。

### 4.3 原子提交

先写内容，再写元数据，写入都走 `QSaveFile`。

**元数据是提交标记**：扫描时缺少元数据、或元数据的时间戳早于内容文件、或内容大小为 0，都视为写入过程的残骸，直接删除。这样任何时刻被强杀都不会留下可被当作备份读取的半份文件。

### 4.4 写入失败

写盘失败只记日志，不弹任何界面。用户正在编辑时打断是最差的反馈方式。连续失败可在状态栏给出弱提示，首版不做。

## 5. 判据

### 5.1 扫描时的分类

启动扫描对每条备份做三方比较：备份内容、原文件现状、本进程已打开的文档。

| 条件 | 分类 | 处理 |
| --- | --- | --- |
| 缺元数据、元数据早于内容、内容为空 | 残骸 | 静默删除 |
| 内容与磁盘上的原文件完全相同 | 无变化 | 静默删除 |
| 正文完整但解析失败 | 不可读 | 隐藏，标记跳过，交给保留时长回收 |
| 原路径为空（未命名工程） | 可恢复 | 进对话框，无标记 |
| 原文件存在，size 与 mtime 等于基线 | 可恢复 | 进对话框，无标记 |
| 原文件已删除 | 可恢复 | 进对话框，无标记 |
| 原文件存在但指纹变化 | 文件已变更 | 进对话框，带标记，恢复后不关联原文件 |
| 目标路径已被本进程另一个文档持有 | 文件已变更 | 同上，路径置空 |

前两行都要读到文件，其中「无变化」需要读内容。为了控制启动开销，先比 size，相同再逐字节比较，且只在元数据齐全时进行。

同一原路径存在多份备份时只保留最新一份。旧条目视为重复内容直接删除，不进对话框。

最后一行的情形只可能来自崩溃后用户又从磁盘打开了同一个工程。此时把备份当作「文件已变更」处理，恢复出来的文档不关联该路径，也就不会撞上既有的路径独占检查。

### 5.2 不可读备份为什么保留

「解析失败」是当前版本的判断，不是客观事实。它可能来自写入被截断、格式演进、用户回退版本，也可能是解析器的缺陷。此时那份文件是用户劳动成果的唯一副本，删除是不可逆的，保留只占几十 KB，并会被保留时长自然回收。因此这类备份只从界面隐藏并写入跳过标记，让后续扫描不必反复重试。

需要排查时通过开发者选项的「打开备份文件夹」进入查看。

### 5.3 全部条目都被静默处理时

对话框不出现。没有需要用户决定的事情就不打断，这与资源检查对话框的既有原则一致。

## 6. 恢复交互

### 6.1 时机

三条约束。

- 排在启动参数里的工程打开之后，用户刚点的文件优先。
- 排在事件循环真正转起来之后，与 `enableAdmission` 同一时机（[main.cpp](../../src/app/main.cpp#L318)）。扫描要读内容做解析检查，因此放到工作线程，并且等启动文档加载完成再开始，避免与启动参数里的打开流程抢盘。
- 用非阻塞 `show()` 加 `setWindowModality(Qt::WindowModal)`，与资源检查对话框同构，不阻塞启动。

### 6.2 对话框

继承 `Dialog` 基类（[Dialog.h](../../src/app/UI/Dialogs/Base/Dialog.h#L50)），单页列表，不使用多页骨架。

- 窗口标题 `Document Recovery`
- 头标题 `Found %1 unsaved document(s)`
- 头说明 `These documents were not closed normally. You can restore them from the last automatic backup.` 加一句 `Backups you keep here are offered again the next time the application starts.`
- 头说明最后一句只在存在「文件已变更」条目时追加：`Entries whose file was modified after the backup are restored without that file, so saving asks for a new location.`
- 列表：`QTreeWidget`，每行三段信息，工程名、位置（「文件已变更」条目显示 `The file changed after this backup`，未命名工程显示 `Not saved to a file`，其余显示原文件路径）、备份时间（显示为 `14:32 (37 min ago)`）
- 底部三个按钮：`Recover`（AccentButton，主按钮）、`Ignore and Delete`、`Remind Me Later`（RejectRole）。没有勾选时主按钮灰显
- 关闭窗口（X 或 Esc）与 `Remind Me Later` 等价，都不改变任何数据

三个按钮把用户的三种意图摆明：现在恢复、现在不要并保留、现在不要并且删掉。「下次再说」原本只能靠关窗口表达，界面上看不出来，所以给它一个正式按钮。

异常标记不单独占一列。绝大多数行没有标记，独立列会留下大片空白。标记改用「位置」那段文字承载，因为「文件已变更」条目本来就没有可显示的原路径，提醒正好落在用户找路径的位置。

### 6.3 默认勾选

「可恢复」条目默认勾选，「文件已变更」默认不勾选。要让有风险的条目被恢复，用户必须主动勾一下，这个摩擦是有意的。

### 6.4 用户路径

| 操作 | 结果 |
| --- | --- |
| 勾选后点 `Recover` | 对话框立即关闭，逐项加载。每个条目加载成功后才删除对应备份 |
| 点 `Remind Me Later` 或关闭窗口 | 不做任何改动，备份保留，下次启动仍会提示 |
| 点 `Ignore and Delete` | 经应用内确认对话框（`MessageDialog`，按钮为 `Cancel` 与 `Delete`）确认后删除列表中的全部备份 |
| 某一项加载失败 | 跳过该项并保留其备份，原因由打开流程既有的错误提示说明，其余条目继续 |
| 恢复过程中进程再次崩溃 | 未删除的备份仍在，下次仍可恢复 |

`Recover` 不额外确认，因为它是可逆的：恢复出来的文档不保存就关掉，备份也还在，因为它只在加载成功后才删除。真正不可逆的只有删除。

### 6.5 恢复后的文档状态

- **路径身份**：「可恢复」条目还原原工程路径。「文件已变更」条目把路径置空并保留工程名，因此标题仍显示原工程名，保存时走另存为，不需要额外的覆盖确认框。
- **不干净状态**：`history->reset(ResetState::Unsaved)`。该状态表示撤销栈为空但恒为脏（[HistoryManager.cpp](../../src/libs/History/HistoryManager.cpp#L74)），标题自动带 `● `（[MainWindow.cpp](../../src/app/UI/Window/MainWindow.cpp#L344)），关闭时自动走未保存确认，保存成功后由 `setSavePoint()` 清除。
- **撤销栈为空**：恢复前的编辑无法撤销，这一点由恢复完成后的提示说明。
- **最近打开列表**：不得写入备份文件路径。恢复过程中加载的路径是备份文件，提交前必须把文档路径改成原工程路径或空串，避免污染最近列表。
- **素材缺失**：交给打开流程之后自然触发资源检查对话框。
- **音频引用锚点**：加载备份时，打开流程会把每个音频片段的参照目录设成备份所在目录。备份内容里的相对音频路径与 `relativeDir` 是以原工程目录为基准编码的，因此提交前必须把参照目录改回原工程目录（`originalPath` 的所在目录），否则下一次保存会以备份目录为基准重算相对路径，把错误位置写进工程。原路径为空时同样用记录的原工程目录做基准，这样重开时相对引用的音频还能被解析。

### 6.6 就地复用与窗口数

只有单个条目、且当前窗口仍是启动时那个干净的空工程时，就地恢复。其余情况每个条目各开一个窗口。

启动必然先建一个空文档（[main.cpp](../../src/app/main.cpp#L297)），不就地复用会让用户看到恢复结果旁边多一个空窗口。

### 6.7 完成反馈

每个条目恢复成功后 `Toast::show` 一条 `Restored from automatic backup`（[Toast.h](../../src/libs/GUI/Controls/Toast.h#L46)）。逐条提示而不是汇总一条，因为多个条目的加载是异步的，恢复完成的时刻并不一致。

### 6.8 与资源检查的先后

恢复流程先关闭恢复对话框，再开始加载，避免两个 WindowModal 叠加。资源检查由加载完成后的事件自然触发，顺序天然正确。

## 7. 设置项

### 7.1 通用页开关

在 `GeneralPage` 新增一张 `Recovery` 卡片，放一个 `SwitchButton`，文案 `Enable automatic recovery`，说明 `Unsaved changes are backed up periodically and can be restored after the application closes unexpectedly.`，默认开启。选项存放在 `GeneralOption`，写法与同页其他项一致（`LITE_OPTION_ITEM`）。

关闭开关的流程固定为四步。

1. `modifyOption()` 先检查备份目录里的待处理条目数。只有残骸时不算数，直接删掉残骸并关闭开关，不弹任何界面。
2. 存在待处理条目时，用应用内 `MessageDialog` 弹出 `Disabling automatic recovery deletes the %1 existing backup(s). Their unsaved content cannot be recovered.`，按钮为 `Cancel` 与 `Disable and Delete`。文案要写出「删除」这件事，不能让用户对着「确定」猜后果。
3. 用户选 `Cancel`，用 `QSignalBlocker` 把开关拨回开启态并直接返回，不写配置。这与同页既有的「落盘失败恢复正式值」是同一套做法（[GeneralPage.cpp](../../src/app/UI/Dialogs/Options/Pages/GeneralPage.cpp#L53)）。
4. 用户选 `Disable and Delete`，先关闭可能仍打开的恢复对话框，再删除全部备份，最后关闭开关并写配置。顺序不能反，否则对话框里会留下已删除条目的指针。

### 7.2 开发者页

新增一张 `Document Recovery` 卡片，放两项，不并进既有的 `App Data` 卡片，那里只放打开目录的工具。

- `Keep unhandled backups`：`ComboBox`，可选 `7 days`、`30 days`、`90 days`、`Keep until the size limit`，默认 30 天。控件写法与同页渲染后端选择器一致（[DeveloperPage.cpp](../../src/app/UI/Dialogs/Options/Pages/DeveloperPage.cpp#L134)）。
- `Backup Folder`：`Button`，文案 `Open Folder...`，调用新增的 `AppAutoRecoverDirectory::openAutoRecoverDirectory()`，形态与同页日志、dump 两个入口一致（[AppLogDirectory.h](../../src/app/Utils/AppLogDirectory.h#L14)）。

选项存放在 `DeveloperOption`，字段为 `autoRecoveryRetentionDays`，`0` 表示不按期回收。

## 8. 清理与配额

两条独立规则，任一满足即删除，都是静默操作并写日志。

- **保留时长**按备份写入时间计算，作用于所有仍然存在的备份，包括已提示但用户一直未处理的，以及解析失败被跳过标记的。写入残骸与内容无变化的备份在扫描时已即时删除，不受该规则影响。
- **配额**是硬上限，总量超过 200 MB 时按时间删除最旧的备份，即使所选保留时长是永久。

执行时机只有一处：启动扫描时清理一次。每个文档只保留一份备份，写入成功后立刻删掉被替换的那份，因此长会话也不会靠时间累积条目，下次启动再统一应用保留时长与配额。

## 9. 边界

### 9.1 不做的事

- 不复制音频与声库。缺素材走资源检查对话框。
- 不序列化撤销栈。恢复后的文档没有历史。
- 不恢复窗口布局、视口、选中集。这些属于文档作用域状态，换代即重置（`docs/design/document-scoped-state-reset-design.md`）。
- 不做会话级全量恢复（启动时自动重开上次的全部窗口）。将来若做，恢复流程会变成先重开再叠加，本方案不提前耦合。
- 不做保存前旧版本备份（`.bak`）。它解决的是保存后反悔，与崩溃恢复是不同需求。
- 不提供常驻菜单入口。没有备份时该入口永远是空的。

### 9.2 Headless

Headless 主机不写备份，也不弹恢复对话框。备份只在 GUI 主机产生与恢复。

## 10. 测试

### 10.1 单元

已落在 `src/tests/TestDocumentIO/tst_auto_recovery.cpp`，每条用例用 `DSEL_TEST_DATA_ROOT` 把自己隔离到一个临时目录。

- 未命名工程的备份可恢复且不带路径。
- 原文件已删除时保留原路径。
- 原文件与备份内容一致时不进对话框，两份文件都被删除。
- 原文件指纹与基线一致时可恢复并保留路径。
- 原文件指纹变化时归为「文件已变更」并置空路径。
- 目标路径被本进程另一文档持有时归为「文件已变更」。
- 内容无法解析时隐藏但保留字节，重复扫描不再重复计数。
- 缺少内容的元数据残骸被删除。
- 同一原路径的多份备份只保留最新一份。
- 超过保留时长的备份被回收。

### 10.2 尚未自动化

以下依赖完整 GUI 会话，目前靠人工验证。

- 快照时序：连续历史变更只重置计时，固定时长内写盘次数有上界，用户持续操作期间不编码。
- 恢复后的文档状态：标题带 `● `、撤销栈为空、保存走原路径或另存为、不污染最近打开列表。
- 关闭开关的四个分支，含拒绝时开关回弹且配置未变。
- 进程级端到端：启动、编辑、强杀、重启、恢复、比对内容。

## 11. 分期

1. 已完成：备份仓库、快照器、判据、恢复对话框、设置项、单元用例。
2. 待做：进程级端到端用例、编码耗时优化（若实测需要）、连续写盘失败的弱提示。
3. 未命名工程静默恢复（需要用户确认后再定）。

## 12. 开放问题

- 解析失败被跳过的条目目前只做隐藏。若保留时长设为永久，这些条目会一直留在目录里，是否需要单独给它们一个不依赖保留时长的上限。
- 恢复过程的进度反馈沿用打开工程时的既有方式，大工程首次验证时再确认是否需要额外提示。
