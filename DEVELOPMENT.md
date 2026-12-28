# 维护与集成说明

## 来源程序与移植范围

| 原始流程 | 桌面版 |
| --- | --- |
| oa_login.py 使用 requests.Session 读取 loginSetting，按需读取验证码、公钥和动态码，再提交登录 | src/oa.cpp 的 OaClient 以同一 QNetworkAccessManager 完成登录与业务查询。图形验证在对话框进行，不写图片文件。 |
| getTrainData_V1.5 另建 Session，从环境变量读 Cookie，默认 HTTP 主机与登录脚本不同 | 用户设置单一站点根地址，所有请求以此为准，不贴入 Cookie，不在网络查询中切换主机。 |
| getSessionkey、datas 及 loadForm | 按 workcode 取得查询键，从第一页找精确单号及唯一流程 ID，再读取 ismonitor=1 的表单。纯数字输入直接读表单。无单号的单行返回会复核 field8752 或 field10433。 |
| maindata、tableInfo.main.fieldinfomap 及数组式 tableInfo | src/review.cpp 的 Fields 处理主表字段、浏览按钮显示名、HTML、文件名和选项。字典、排除列表及空值由 config/fields.json 管理。 |
| 训练数据 | 兼容常见旧版「基本信息／需求字段」、归档 JSON 及精简 JSONL。手动空白单与尚未评审的单可保留在库中，训练导出会跳过无有效需求或意见的记录。未重做原命令行分角色文件及批量断点状态文件。 |

五类意见沿用原定义。8772 电气、8773 结构、8774 软件、26658 产品、8775 订单组长二审。上述字段与本工作区的专业指南编写人分开保存。117 组选项字典直接转自所附程序，包含公司内部对照名称，请依内部数据管理。

## V1.0.1.0 计划与统计

- `Record::json` 在 schema 3 的「指南」中保存开始时间、结构用时、电气用时、指南预计用时、结构完成时间、电气完成时间及来自建单明细标记。时间使用 ISO 8601 UTC，显示和截止日比较时转本地时间。小时数为数值。备注单独保存时不会降低格式版本。旧格式根据建单信息中的技术要求列或已同步订单状态推断来源，排除生产问题。旧值「绕组」「动态」读入时分别转换为「绕线」「性能」。
- `src/dialogs.cpp` 的单条和批量指派共用计划输入组件。手工勾选使用 clicked 记录时刻，提交成功才会保存。`Store::save` 在锁内复查修改版本，不从自动完成状态构造点击时间。允许无负责人完成，整份指南完成时间由两项实际时间推导。
- `src/analysis.cpp` 按需求类型、负责人和专业计算个人与团队数据，按评审号分别去重金额，单位为分。`src/summarydialog.cpp` 仅在管理员权限有效时读取当前工作区快照。口径与旧数据处理详见 README。
- Qt 5.15.2 对共享副本使用 QJsonObject::take 可能使原记录的同一字段变为 null。拆分加密字段及显示详情时使用 value 和 remove，保护共享副本。回归测试比较保存返回值和重新读取的金额。

## 成员范围与工程师分类

- 「管理员登录」是管理员密码验证的唯一入口。验证成功只切换身份。再次点击「管理员设置」可执行导入、同步、人员和配置操作。
- 界面先根据登录用户缩小工作区记录范围，再创建列表、列选择项和统计。成员未登录时列表为空。指南使用 Record::assignedTo 精确匹配电气或结构负责人，含已完成工作。售后与优化任务匹配任务负责人。客户端过滤不能代替 SMB 权限。
- engineers.json 按 OA 用户 ID 或手动成员的本地标识保存姓名、负责人显示名和专业。导入及分类使用工作区锁、原子写入和旧名单冲突检查。单条及批量分工按专业使用固定候选项。成员身份优先匹配名单 ID，无名单条目且无重名时兼容旧版姓名。
- 普通评审读取 field8754.specialobj 中的姓名并保存为申请人。升级表单沿用 field10435。「业务经理」搜索框匹配 OA 申请人或建单明细中的业务经理，仅在已授权查看的记录中筛选，列表与数量统计使用相同条件。
- 详情与筛选都通过 `Record::businessManager()` 读取建单明细的「业务经理」列，兼容已保存该列的旧工作区。升级表单的 field10443 单独保留在需求数据中。同一评审号采用首个非空经理名。表头包含「业务经理」且该单所有对应行为空时清空旧值，旧表无此列时保留。
- 订单状态首次同步及变化时写入完成标志。schema 2 的指南新增「已同步订单状态」与「待重新指派」，用于区分自动进度与后续分工。重复加载保持人工设置。旧客户端可能丢失新增字段。

## OA 评审网页

- 在 `Endpoints::routes` 中维护同站 HTML 路径。窗口通过 `OaClient::fetch` 校验当前用户可读取表单且评审号匹配，仅接受纯数字流程 ID。打开网页不调用保存逻辑。
- `OaClient::reviewPage` 只从当前会话选取适用于网页、表单和用户信息接口的 Cookie。由 `reviewbrowser.cpp` 在独立 InPrivate 配置中设置会话 Cookie，保留路径、HttpOnly、Secure 属性，限制导航、新窗口和资源请求为同源。系统浏览器入口只传递普通 OA 页面网址。
- Windows 构建会下载校验过的 Microsoft.Web.WebView2 1.0.1901.177 SDK。也可将官方 NuGet 包解压后传入 `-DAIOA_WEBVIEW2_SDK=C:/SDK/WebView2` 离线构建。确认部署目录内含 x64 WebView2Loader.dll 和相应许可文件，签名前完成部署。浏览器运行时由终端提供，Win7 SP1 使用 109 版。
- 联调时使用测试账号打开一条普通评审和一条 MGSJ，核对站点、流程 ID、当前身份及附件。在成员模式验证没有单条更新按钮，打开网页不改变记录。关窗退出 OA 后再切换账号，检查登录隔离。

## 批量更新

- 「更新评审」使用 batchReview 筛选工作区中 8A、8P、PD、MGSJ 开头的记录，优先使用已有流程 ID，缺少时按单号查询。返回结果必须匹配预期单号和已保存的流程 ID。批量更新不能重新创建其他成员已删除的记录。
- 普通表单按字段标签匹配「订单组长初审」「组长初审」及带「意见」或「内容」的变体。站点自定义字段可在 OPINION_FIELDS 中配置「订单组长初审」的字段 ID。升级单使用 10798。对照读取旧版需求和新版意见，忽略排版空白。已有非空意见但表单未返回字段时，保留原记录并报告异常。明确返回空值时识别为变更。
- 单条更新和批量更新复用 `WriteMode::UpdateExisting`。生产问题单条更新按关联评审号解析、按生产行 ID 写回，保存时再次核对关联，保留工艺表原字段。
- 电气、结构意见使用普通表单的 8772、8773 和升级表单的 10800、10801。缺失字段与明确清空分别处理。schema 3 的「指南」中以「变更前专业意见」保存各专业首次未处理的旧值，键存在即表示待处理，允许值为空。
- schema 2 的「指南」增加「初审变更」「变更前初审」「注释变更」「变更前注释」「重新编写」等可选字段。Store 在文件锁内比较最新记录，处理提醒时校验 revision。转入编写只改变列表分类和工作状态，原评审号仍决定 OA 表单和需求类型。旧客户端保存记录可能丢弃新字段，请全组同步更新。
- Windows 可对 HTTP 或 HTTPS 站点启用自动登录，凭据按协议、主机、端口和账户隔离。更改站点、退出登录或登录失败后关闭自动登录。HTTP 仅用于受信内网。

## 工作区和权限

- `src/permissions.cpp` 处理管理员会话、切换角色和成员备注。仅右上角「管理员登录」调用 loginAdmin 提示输入密码，其他入口只静默检查会话，数据层对写入、同步、任务和导出再次校验权限。管理员会话限定于单个工作目录。成员修改备注走独立接口，在文件锁内核验单号和 revision，并保留加密数据。
- `src/access.cpp` 使用 Windows CNG 或 OpenSSL，随机生成工作区密钥，通过 PBKDF2-HMAC-SHA256（600000 次迭代）和 AES-256-GCM 将密钥封装在 `aioa-access.json`。修改密码时重新封装密钥。每条金额记录绑定评审号并使用独立随机 nonce。不要将权限文件与同一工作区的数据分开恢复。四位初始密码保护有限，应尽快改成长且唯一的密码。
- `src/workbook.cpp` 按第二行标题映射全部非空列，移除标题内空白和换行。建单信息和 OA 需求分开保存，更新评审不会删除建单金额。按单号或生产订单号与序列号的组合合并表格，保留人工修改标识。生产问题支持一项职责多人协作。
- 生产问题的 Record::id 仍是工作区稳定标识，供存储、消息跳转和恢复选中行使用。Record::reviewNumber() 只从原始「评审信息」派生展示单号。不要使用可能重复的展示单号定位生产问题。Record::productionFields() 定义 18 项详情顺序，Record::productionDefaults() 定义 10 项默认列。升级时按用户角色分别迁移旧版默认列，自定义设置保留。
- 工作区使用 SMB，需提供读写、独占锁和原子替换。客户端无法替代服务器访问控制。系统文件管理器、原始 Excel 和手动导出的明文文件由文件服务器独立管理。

## Windows 默认目录与本地 XLSX

- 无已保存目录时，Windows 从 Endpoints::defaultWorkspace 取得共享路径。示例模式使用临时目录。已有工作区优先，设置页可填入默认路径并由用户确认。共享目录不可用时保留原路径，避免团队误写入本机库。
- 通过「加载建单明细」或「加载生产问题」选择文件，分别使用 `Sheet::Orders` 或 `Sheet::Production`。通用的「导入评审」入口使用 `Sheet::Auto`，仍支持 XLSX、JSON 和 JSONL。界面入口共用 `Window::importFile`，选择文件前后复核管理员会话，取消时直接返回。
- 工作线程通过 `Store::importFile` 以只读方式打开本地文件。拒绝临时锁定文件和超过 32 MB 的工作簿。按工作表名和第二行列标题匹配，文件名无需固定。先完成结构校验和解析，再通过 `Store::importRows` 合并，重复导入不会覆盖人工分工。
- BackgroundRead 将工作区扫描和消息读取从持久化操作中分离。读取任务按值持有路径和共享对象，不捕获窗口。取消时断开结果与当前状态的关联，旧请求返回时丢弃结果。关闭不等待阻塞的网络读取，切换时不复用仍被读取的缓存。写操作继续使用原队列，成功后执行待处理的关闭请求。

- `Workbook::contentProblem` 检查本地文件格式，错误提示不回显文件内容。解析器只读取工作簿、关系、共享字符串和目标工作表，限制解压大小、行数并校验 CRC，不执行宏或公式。Excel/WPS 粘贴入口在确认后调用相同的合并逻辑。

## OA 接口与字段

- 所有 OA 路径由 `src/endpoints.cpp` 提供默认值，覆盖值在用户本机设置 `routes/` 下。只允许相对当前站点的路径。
- `src/integrations.cpp` 管理 OA 接口设置、人员和附件预览。工作簿导入不需要 OA 会话或网络请求，也不使用旧版本的表格链接配置。
- 登录成功后 GET 个人信息，取 loginid、userid。产品部导入使用部门 560 和 default_3 查询 sessionkey，再用 dataKey、current、sortParams 请求列表，从 datas 只提取 id、lastname。使用 pageSize 分页，检测重复页面。人员查询不发送通知。
- 升级表单映射由 `config/fields.json` 的 UPGRADE_FIELDS、UPGRADE_OPINION_FIELDS 和 OPTION_LABEL_MAP 控制。浏览字段优先使用 specialobj 内的姓名和设备单号，选项优先使用 selectattr.selectitemlist。更新程序时同时替换 config 文件夹。

| 升级表字段 ID | 界面内容 |
| --- | --- |
| -1、10433、10434、10435、10436 | 标题、单据编号、申请部门、申请人、申请日期 |
| 16919、10441、30954 | 需升级设备的评审单、升级类型、客户名称 |
| 10443、10446、10448、16918 | 业务经理、升级方式、设备出厂编号、升级主题 |
| 10451、11194、10458、10791 | 是否需要建单、软件版本号、研发负责人、上传技术协议 |
| 16920、16921、10455 | 升级前状态、升级后达到效果、上传附件 |
| 10798、10799、10459 至 10461 | 组长初审意见、订单难度、指定电气、结构及软件负责人 |
| 10800 至 10803 | 电气、结构、软件负责人意见和组长二次审核意见 |
| 10804 至 10806、30301 | 核算价、改制成本、结算价、是否已推送 U9 |
| 10437、10439、10438 | 相关流程、相关文档、相关附件 |

- `src/attachments.cpp` 只从最新响应的 specialobj.filedatas 中按字段、文件名和 imagefileid 匹配 loadlink。附件请求仅允许当前站点的指定路径。不要持久化带授权参数的 URL。
- `src/tasks.cpp` 管理售后与优化任务。任务文件 work-items.json 使用独立文件锁、版本校验和原子写入，评审记录可读取 schema 1、2、3，完整保存时升级至 schema 3。

## Windows 构建

推荐 Windows 10/11 x64、Qt 6.8.2 Desktop、相符的 MinGW 64-bit 或 MSVC 2022、CMake 3.21+，Ninja 和同架构 zlib 开发包。可通过 vcpkg 安装对应工具链的 zlib，并向 CMake 传入 vcpkg 工具链文件。也可以指定 `-DZLIB_ROOT=本机安装目录`，若动态链接请一并部署相应的 zlib DLL。打开对应的 Qt 开发命令行，确保 cmake、编译器、ninja、qtpaths 和 windeployqt 可用。可在 Qt Creator 打开 CMakeLists.txt，也可使用以下 PowerShell 指令，将路径改成本机 Qt 目录。

```powershell
$env:QTDIR = "C:\Qt\6.8.2\mingw_64"
$env:Path = "$env:QTDIR\bin;$env:Path"
cmake -S . -B build -G Ninja "-DCMAKE_PREFIX_PATH=$env:QTDIR" -DCMAKE_BUILD_TYPE=Release -DBUILD_TESTING=ON
cmake --build build --parallel 4
ctest --test-dir build --output-on-failure
cmake --install build --prefix release
windeployqt --release --compiler-runtime .\release\AIOA.exe
```

Windows 7 SP1 64 位使用 Qt 5.15.2 Desktop、兼容 Windows 7 的 C++17 MinGW 工具链和相同架构的 zlib。两个系统版本的构建、部署目录必须分开。以下假定编译器和 zlib 已正确配置。

```powershell
$env:QTDIR = "C:\Qt\5.15.2\mingw81_64"
$env:Path = "$env:QTDIR\bin;$env:Path"
cmake -S . -B build-7-x64 -G Ninja -DAIOA_WIN7=ON "-DCMAKE_PREFIX_PATH=$env:QTDIR" -DCMAKE_BUILD_TYPE=Release -DBUILD_TESTING=ON
cmake --build build-7-x64 --parallel 4
ctest --test-dir build-7-x64 --output-on-failure
cmake --install build-7-x64 --prefix release-7-x64
windeployqt --release --compiler-runtime .\release-7-x64\AIOA.exe
```

兼容构建设置 WINVER 和 _WIN32_WINNT 为 0x0601。Qt 5 包使用其自身的网络组件和 bearer 插件。确认 translations 目录已部署 qt_zh_CN.qm 或 qtbase_zh_CN.qm。config 要放在 EXE 旁，请保留平台插件 qwindows.dll、图像解码插件及 Qt 6 版的 tls/qschannelbackend.dll。部署到空白测试机后检查登录页，并测试企业内网 OA 和两种本地工作簿的导入。程序资源图标由 src/view.cpp 中 brand() 绘制，tests/icon.cpp 可在开发机导出多种尺寸。Windows 用 CNG 加密与凭据管理器保存密码。Linux 构建仅为本机验证，需 Qt 6.5+ 与 OpenSSL 开发包，不会在 Linux 持久化密码。

## Linux 本地验证

使用 Qt 6.5 以上版本、C++17 编译器、OpenSSL 和 zlib 开发包、CMake 和 Ninja。测试使用本机回环服务和临时工作区，不需要企业网络或账号。

```sh
cmake -S . -B ../aioa-build -G Ninja -DCMAKE_BUILD_TYPE=Release -DBUILD_TESTING=ON
cmake --build ../aioa-build --parallel 4
ctest --test-dir ../aioa-build --output-on-failure
```

## 程序分层

- `navigation.cpp` 负责主导航、预留页和分类计数。`window.cpp` 管理评审页面和选择状态，`view.cpp` 管理 Qt 模型、筛选、渲染及简体中文翻译。版本号来自 CMake 项目版本。
- `review.cpp` 负责单号分类、分工、字段解析和训练数据转换。分类由规范化后的单号推导，无需迁移旧记录。新增表单结构时同步更新解析测试。
- `store.cpp` 将规范化单号的哈希用作文件名。使用 QLockFile、QSaveFile 和 revision 控制并发编辑，记录操作人、UTC 时间及变更摘要。请全组同时更新客户端，V0.5.0.1 不能读取 schema 3。工作区扫描与写入互斥，按大小和修改时间缓存，F5 强制重读。列表和搜索索引驻留内存。
- `dialogs.cpp` 负责用户输入，`actions.cpp` 协调后台读写、登录和批量导入。
- `oa.cpp` 和 `security.cpp` 负责会话、查询和系统凭据。查询超时可重建查询键一次，会话失效可重登一次。`notification.cpp` 根据未完成分工生成通知，合并同一人的专业。
- `tests/test.cpp` 验证数据与 OA 协议，`tests/ui.cpp` 验证离屏界面操作。两组测试共用 `tests/mockoa.h`，只在本机模拟 OA。测试公钥为合成数据，测试不证明企业站点兼容。

## 补充评审意见与站内消息

- `review.cpp` 按表单元数据 fieldlabel 识别「已与研发确认信息内容」「行业特殊需求」「二次修改注释」，兼容旧版需求信息。普通表单也可以按已知 ID 在 OPINION_FIELDS 中配置。二次修改注释缺失时保留已有值，明确清空时视作变更。订单组长二审为独立字段。
- `messages.cpp` 管理通知编辑、未读数、桌面提醒、收件箱及查看指南。使用独立的后台读取任务，每次登录和切换工作区立即检查，每 12 秒轮询，退出时清空界面。只使用当前登录身份，消息发送和接收不请求 OA。
- `mailbox.cpp` 将一批收件人连同正文一次性写入共享目录的 messages/msg-UUID.json。使用 QSaveFile 原子保存，发送前检查管理权限、人员名单和指南版本。已导入人员使用用户 ID，名单外的历史分工使用完整姓名，重名时需要重新指定。收件箱按 ID 或兼容姓名匹配，已读记录写入 read-ID.json，写前加锁、合并已读集合。
- 组员的服务器文件权限独立于 AIOA 权限。消息文件是明文，工作区需由可信团队共享。上线时请在两台电脑上测试收件人离线后收信、在线收信、已读同步和网络中断后的恢复。

## 自动升级发布

- 发布前更新 CMake 项目版本并构建完整运行目录。在生成压缩包和校验清单之前，使用 Python 3 和 OpenSSL 执行 `python tools/sign_release.py <运行目录> 1.0.1.0 Win7-x64 <私钥文件>`。按系统切换为 Win7-x64 或 Windows-x64。版本号必须与应用和目录名一致。请勿复用已发布的版本号。
- 脚本签署 update.json，签名清单包含版本、运行包类型、程序、库、翻译和字段配置的 SHA-256。私钥应单独加密备份，禁止放进工作区、发布目录、源码库或压缩包。客户端仅内置验签公钥。更换密钥前须用旧密钥签发带新公钥的启动器并规划原始入口更换。
- 将签名后的文件夹按 `AIOA-V1.0.1.0-Win7-x64` 或 `AIOA-V1.0.1.0-Windows-x64` 命名，保留顶层目录压缩为同名 ZIP。分别对只含 ZIP 和只含解压文件夹的隔离目录运行 `AIOAUpdateTests <发布父目录> 1.0.1.0` 检查跨版本复制、缓存读取、同版本与降级拦截、损坏文件修复和签名拒绝。测试不会运行被测目录中的程序。
