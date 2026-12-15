# 官方提示文档本地副本清单

本目录内容为 **FoloToy 官方仓库提示文档的只读副本**，用于本地开发时按官方规则工作，
不参与 Passport OS 的编译。原文以官方仓库为准，本副本不修改、不合并、不提交回上游。

## 来源与基线

| 项 | 值 |
| --- | --- |
| 仓库 | `https://github.com/FoloToy/ai-passport` |
| 分支 | `main` |
| 选定 commit | `c1edee11d69904eb9ff5040f368ad4980f40eeb5` |
| commit 日期 | 2026-11-26 |
| 仓库总提交数 | 302（截至该 commit） |
| 本地官方检出路径 | `<SDK_ROOT>/folotoy-ai-passport`（只读参考，不在本工作区内） |
| 副本生成时间 | 2026-12-11 |

Gitee 镜像（`https://gitee.com/FoloToy/ai-passport`）同期 `main` 为
`1c9e8b12c9c11a48419ea6c322c8a5d386d8ff22`，**落后 GitHub 26 个提交**，
缺失 BSP 按键锁修复与屏幕截帧钩子。本副本按 GitHub 版本同步。

## 文件对应关系

| 本地副本 | 官方路径 |
| --- | --- |
| `AGENTS.md` | `AGENTS.md` |
| `AGENTS.zh_CN.md` | `AGENTS.zh_CN.md` |
| `skills/README.md`、`skills/README.zh_CN.md` | `skills/` 同名文件 |
| `skills/passport-develop/` | `skills/passport-develop/` |
| `skills/passport-setup/` | `skills/passport-setup/` |
| `skills/passport-build/` | `skills/passport-build/` |
| `skills/passport-device-test/` | `skills/passport-device-test/` |
| `skills/passport-debug/` | `skills/passport-debug/` |
| `engineering/ai-guide.zh_CN.md` | `docs/development/ai-guide.zh_CN.md` |
| `engineering/build-and-test.zh_CN.md` | `docs/development/engineering/build-and-test.zh_CN.md` |
| `engineering/environment-setup.zh_CN.md` | `docs/development/engineering/environment-setup.zh_CN.md` |
| `engineering/firmware-layout.zh_CN.md` | `docs/development/engineering/firmware-layout.zh_CN.md` |
| `engineering/coding-conventions.zh_CN.md` | `docs/development/engineering/coding-conventions.zh_CN.md` |
| `engineering/lvgl-chinese-fonts.zh_CN.md` | `docs/development/engineering/lvgl-chinese-fonts.zh_CN.md` |
| `hardware-design/AI_HARDWARE_DEVELOPMENT_GUIDE.zh_CN.md` | `docs/hardware-design/AI_HARDWARE_DEVELOPMENT_GUIDE.zh_CN.md` |
| `hardware-design/specifications.zh_CN.md` | `docs/hardware-design/specifications.zh_CN.md` |

## 未同步内容及原因

- 其余 `skills/`（`issue-suggestions`、`experience-pr`、`plays-archive`）：属于向官方上游投稿的发布后流程，
  对 Passport OS 自有开发无用。
- `docs/reference/**`：社区应用经验档案，体量大且与当前阶段无关；需要时按需从官方仓库就地阅读。
- `docs/development/ci/**`、`docs/development/release/**`、`docs/brand/**`、`docs/contribution/**`：
  官方仓库的发布与投稿流程，Passport OS 不沿用其 tag/PR 约定。
- `.github/**`、`tests/**`、`tools/**`、`main/**`、`components/**`：属于源码与门禁实现，按需从
  官方检出读取，避免在本目录形成"第二份代码"。

## 使用约定

1. 阅读顺序仍遵循官方 `AGENTS.zh_CN.md` 的任务路由表。
2. 若本副本与官方仓库不一致，以官方 commit `c1edee1` 为准，并重新同步。
3. 本目录的 Markdown 语言规则（`.md` 英文 / `.zh_CN.md` 中文）沿用官方约定，仅对副本自身生效；
   Passport OS 自有文档使用中文单语，不受该规则约束。
