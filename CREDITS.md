# 贡献者署名与说明

| 角色 | 署名 | 贡献范围 |
|---|---|---|
| **仓库维护者 / Maintainer** | **[sunlitcity](https://github.com/sunlitcity)** | 提供真机设备与测试协调、开源仓库维护与发布 |
| **临时 Root 工具包贡献者** | **`minimax m4`** | 用户态临时 Root 提权工具包（`temp_root/`）、`payload` 二进制与载荷逻辑（`bcall4`、`argvhold`、`base_patched2.apk` 等）、`deploy_root.sh`、恢复脚本与使用文档 |
| **BL 解锁方法与漏洞链贡献者** | **`kimik3.2flash`** | 无竞态 `keymaster64` 内存利用链（`bl_unlock/vkm_reusable.c`）、无损 HMAC `0x112` 基址泄露、`aw` 自校准、`ar` 引导、GOT 熔丝与共享缓冲区检查绕过、原生 `0x202`/`0x203` `'BTMK'` 读写与验证逻辑、完整中文方法文档 |

> 关于 GitHub 右侧 Contributors 栏的说明：该栏由 GitHub 按“提交作者邮箱是否绑定了真实存在的 GitHub 账号”自动统计。`minimax m4` 与 `kimik3.2flash` 作为模型/研究署名，已在提交记录（Author / Co-authored-by）、本文件和 README 中明确署名。

第三方厂商文件（原版 `com.vivo.contentcatcher` APK、`libQSEEComAPI.so`）版权仍归 vivo / Qualcomm 各自所有，仅作为本设备互操作性研究的运行或链接组件包含。
