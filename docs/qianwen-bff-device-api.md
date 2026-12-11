# 千问办公 · 设备侧 BFF 接口

ki-board 自己跑不了 OAuth2 + PKCE（需要浏览器），所以授权仍然在 `bff-demo`
的网页端完成，由 BFF 保存用户的 access/refresh token。设备只认一个**设备接口**：
用涂鸦设备 ID 换取「该设备对应的千问办公账号」的会话列表，并代为提问。

固件端的实现：`apps/ki-board-on-qianwen/src/ki_board/ki_qianwen.c`（会话列表轮询
+ 提问队列，独立线程），界面在 `src/ki_ui/ki_home.c`（任务栏）和
`src/ki_ui/ki_taskview.c`（任务详情里的问答）。BFF 地址用 Kconfig
`KI_QIANWEN_BFF_URL` 配置，例如 `http://192.168.1.20:3000`；为空时任务栏显示
「未配置千问办公」，不发任何请求。

## 授权与绑定

设备不接触任何 token。推荐流程：

1. 用户在网页端登录千问办公（已有的 `/authorize` → `/callback` 流程），BFF 拿到 token。
2. 网页端生成一个 6 位绑定码，用户在设备上或通过配网 App 输入；BFF 把
   `device_id` 与这份 token 关联（服务端存储，重启不丢）。
3. 之后设备轮询本文件里的接口，BFF 用绑定的 token 调千问办公的
   `/v1/session/sessions`，把结果裁剪成下面的精简结构返回。

未绑定时所有接口返回 `200 {"authorized": false}`（或 401/403，设备都按
「等待千问授权」处理）。

## GET `/api/device/sessions`

查询该设备的会话列表。设备每 `KI_QIANWEN_POLL_S`（默认 10 秒）请求一次。

请求头（可选，设备同时会带 query）：`X-Device-Id: <tuya devid>`

```
GET /api/device/sessions?device_id=6c1a2b3c4d5e
```

200 响应：

```json
{
  "authorized": true,
  "sessions": [
    {
      "session_id": "sess_9f2c",
      "name": "整理季度销售数据",
      "status": "running",
      "agent_name": "数据助手",
      "updated_at": 1764540000,
      "summary": "读取 3 个区域的销售明细，共 42 张表。"
    }
  ]
}
```

| 字段 | 必填 | 说明 |
|---|---|---|
| `authorized` | 是 | `false` 表示还没有绑定千问账号，设备显示「等待千问授权」 |
| `sessions[].session_id` | 是 | 千问办公的会话 ID |
| `sessions[].name` | 否 | 会话名；缺省用 session_id |
| `sessions[].status` | 否 | `starting`/`running` 显示「处理中」，其它（`idle`/`terminated`）显示「已完成」 |
| `sessions[].agent_name` | 否 | 任务详情里显示 |
| `sessions[].updated_at` | 否 | epoch 秒，设备换算成「x 分钟前」 |
| `sessions[].summary` | 否 | 最近一轮结果的纯文本预览，进任务详情时作为第一条消息 |

设备最多保留 12 条（`KI_TASK_MAX`），任务栏一屏显示 5 条，其余可滚动。
`status` 从 running 变成其它值时，设备会在任务栏亮绿点；打开详情即清除。

## POST `/api/device/sessions/{session_id}/ask`

用户在任务详情里按住 K5 说话，设备把**涂鸦云返回的 ASR 文本**发到这里。
这一路只使用用户的话：涂鸦 agent 的回复和 TTS 会在设备本地被取消，界面只显示
千问办公的回答。

```
POST /api/device/sessions/sess_9f2c/ask
Content-Type: application/json

{"device_id": "6c1a2b3c4d5e", "text": "风险最高的两项是什么"}
```

200 响应（本轮已经完成）：

```json
{"answer": "## 结论\nA 项目第三方接口延期……", "status": "done", "turn_id": "trn_77"}
```

200 响应（已受理、结果还没出来）：

```json
{"answer": "", "status": "running", "turn_id": "trn_77"}
```

`answer` 是千问办公返回的 **Markdown 原文**（可多行），设备侧按块级渲染：标题、
列表、引用、代码块、表格、分隔线；`**bold**`、`[text](url)` 这类行内标记只保留
文字。未授权时返回 401，或 `{"error": "not_authorized"}`；设备会把错误原文用红色
气泡显示出来。

**BFF 必须先拿到「这一问」的 turn，才能把 `answer` 回给设备。** 老实现是 prompt
一返回就立刻读 `turns` 的最新一轮：那时新轮次还没跑完，取到的是上一问的
`final_message`，设备就会「永远慢一轮」。正确做法：

1. 记住 prompt 响应里的 `turn_id`；
2. 轮询 `turns` 找这个 turn，只有它完成（`completed` 等终态）且拿到
   `final_message` 才回 `status:"done"`；
3. 找不到这个 turn 时回 `status:"running"`，**不要**退回“按时间最新的一轮”。

## GET `/api/device/sessions/{session_id}/answer`

`/ask` 返回 `running` 后，设备每 2 秒轮询一次，直到能显示结果（上限 90 秒）。
只读接口，不会产生新的 prompt。

```
GET /api/device/sessions/sess_9f2c/answer?device_id=6c1a2b3c4d5e&turn_id=trn_77
```

```json
{"answer": "", "status": "running", "turn_id": "trn_77"}
{"answer": "## 结论\n……", "status": "done", "turn_id": "trn_77"}
```

`turn_id` 缺失时退回“最新且不早于本次提问”的一轮；设备固件 401/404 会按
「还在处理 / 老 BFF」处理，最多重试 3 次。

## 建议实现（在 bff-demo 的 `apps/bff`）

新增两三个路由即可，token 复用现有 `apps/bff/src/oauth.ts` 的刷新逻辑：

```ts
// 绑定：网页端登录后调用，把 device 绑到当前用户 token
app.post('/api/device/bind', async (c) => { /* 校验绑定码，存 device_id -> token */ })

app.get('/api/device/sessions', async (c) => {
  const tok = await tokenForDevice(c.req.query('device_id'))
  if (!tok) return c.json({ authorized: false })
  const up = await fetch(`${GATEWAY}/v1/session/sessions?limit=12`, {
    headers: { Authorization: `Bearer ${tok}` },
  })
  const list = await up.json()
  return c.json({ authorized: true, sessions: list.items.map(toSessionSummary) })
})

app.post('/api/device/sessions/:id/ask', async (c) => {
  /* 透传 prompt，等 turn 完成后返回 { answer } */
})
```

HTTPS 部署时设备需要 CA 证书：目前的客户端只支持开发期的
`KI_QIANWEN_INSECURE_TLS=y`（跳过校验），正式环境应改为在固件里带证书包。
