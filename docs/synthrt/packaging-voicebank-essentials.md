# spec 2.4 声库要求

编辑器加载已完成声明和资源组织的 spec 2.4 声库。
格式权威为所用 synthrt 版本的 `ds-spec-2.4.md`，模型与语言模块还需符合各自接口契约。

## 包清单与贡献

- 包根目录包含 `desc.json`。`$version` 表示清单格式版本，与 spec 版本不是同一个字段。
- `version`、`compatVersion` 和 `runtimeLevel` 分别描述包版本、兼容下限和运行时能力。
- `contributions` 按 `inference`、`singer`、`linguist` 等类别列出贡献，每项提供 ID 和声明路径。
- 贡献使用 `interface`、`level`、`variant` 标识接口，导入通过唯一角色和模块引用连接。
- 模型与资源的相对路径以其声明文件所在目录为基准，不应从目录名推断贡献类别。

可运行示例见 [CI 假声库](../../src/tests/resources/voicebank-fixture.zip)。

## 合成模型与声线

供当前编辑器使用的歌手需导入时长、音高、唱法参数、声学和声码器五个模块。
导出的能力必须与实际模型输入输出一致。

duration 的 `dur_type` 由 predictor 架构决定：
`rel` 模型消费 `word_div` 与 `word_dur`，`abs` 模型不消费词级输入。
不能根据 encoder 是否使用词级输入猜测 predictor 的声明。

声线对外 ID 与模型内部声线名称可以不同，通过 `speakerMapping` 建立对应关系。
没有多声线声明的模型可使用默认声线，不能凭空创建一个模型不认识的声线 ID。

## 语言与音素

歌手的语言句柄绑定到具体 linguist。linguist 再组合 G2P、S2P 与 onset 模块，
其中声库私有的音素映射和起音规则可以随声库提供。

需要完整歌词合成的语言应提供所需的音素和起音深度。公共 G2P 引擎本身不等于完整 linguist。
语言句柄、记号体系和模型音素表应互相对应。

`reservedPhonemes` 用于声明绕过普通 G2P 的标记，声明的标记须得到模型支持。
普通音素库存不应把这些标记当作正常语言输出。模型缺失符号时应修正声库声明或资源，
不能只以语言路由存在判定模型可唱。

`languages`、`defaultLanguage` 与 `reservedPhonemes` 都属于 DiffSinger 歌手的 `exports`，
不是声明根部的字段。`languages` 的值是本声明 `imports` 里存在的 role，
`defaultLanguage` 必须是它的键。写在根部时 provider 读不到，整包会在加载期被拒。

## 依赖与版本

`dependencies[].version` 是要求提供方兼容到的目标版本，不是范围表达式。
候选包需满足 `compatVersion <= 目标版本 <= version`。
目标版本应体现实际使用的能力，不能仅照抄归档文件名或打包修订号。

语言依赖需要完整闭包，包括语言包依赖的共享 G2P 后端。
编辑器通过部署的 `wolf/packages` 解析它们，版本与下载摘要以数据端口为准。
模型或词典更新可能改变输出，版本解析成功不能替代行为回归。

## 归档与验收

用于本项目交付的 ZIP 将 `desc.json` 与资源目录放在归档根。
成员名使用 UTF-8 和正斜杠，不包含绝对路径、盘符、反斜杠、空路径段、`.`、`..` 或重复成员。
归档只包含普通文件和目录。归档路径约束不等于声明内资源路径的语义，两者需分别校验。

交付前解包核对声明与资源，再通过编辑器执行加载、G2P 和合成。
验收步骤见 [验证指南](developer-repro.md)。
