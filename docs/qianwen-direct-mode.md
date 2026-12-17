# 千问办公 · 直连模式（无需与电脑同一局域网）

首次在电脑上完成授权后，把凭据**一次性交接**给板子；之后板子自己刷新 token、
直接用 HTTPS 访问千问办公开放平台，电脑可以关机，板子可以去任何有 Wi-Fi 的地方。

固件实现：`src/ki_board/ki_qianwen.c`（"Direct mode" 一节）。

## 工作方式

```
首次（一次性）：  电脑 bff-demo 网页授权 ──► 交接凭据 ──► 板子 KV(flash)
之后：           板子 ──HTTPS──► openapi 域名  (/oapi/v1/oauth2/accessToken 刷新, /v1/session/* 业务)
```

板子 KV 里保存（不进固件镜像）：

| KV key | 内容 |
|---|---|
| `ki_qw_api` | 开放平台 API 域名，如 `https://openapi.qwenwork.cn` |
| `ki_qw_cid` / `ki_qw_sec` | 应用 `client_id` / `client_secret` |
| `ki_qw_rt` | `refresh_token`（**每次刷新平台都会轮换，固件会立刻写回 KV**） |
| `ki_qw_ca` | 可选，根证书 PEM；缺省时需 `KI_QIANWEN_INSECURE_TLS=y` 才能连 HTTPS |

access token 只在内存里，到期前 60 秒自动刷新，401 时强制刷新重试一次。
只要 KV 里有完整凭据，固件就走直连，**忽略 BFF**；`qwcred clear` 即回到 BFF 模式。

## 交接方式（两种都支持）

### A. 串口命令（完全不需要局域网）

```
qwcred https://openapi.qwenwork.cn <client_id> <client_secret> <refresh_token>
qwcred clear        # 清除，回到 BFF 模式
```

然后在 设置 里打开「千问办公」。`refresh_token` 可以从 bff-demo 的
`.data/default-account.json` 里取。

### B. 局域网一次性同步 `qwsync`

板子仍按现在的方式连上 BFF（`CONFIG_KI_QIANWEN_BFF_URL`），串口敲 `qwsync`，
板子请求 `GET /api/device/credentials?device_id=<id>`，保存后立即切到直连。
bff-demo 需要新增这个路由（**交接即移交**：BFF 必须同时删掉自己那份账号，
否则两边各自刷新会触发 refresh_token 重用检测，整个授权被撤销）：

```ts
// apps/bff/src/server.ts —— 一次性交接，只在局域网内用
app.get("/api/device/credentials", async (c) => {
  const deviceId = requestDeviceId(c);
  if (!deviceId) return c.json({ error: "device_id is required" }, 400);
  const binding = await tokenForDevice(deviceId);       // 保证 refresh_token 是新的
  if (!binding?.refresh_token) return c.json({ error: "not_authorized" }, 401);
  const out = {
    api_base: cfg.openApiGatewayBase.replace(/\/v1\/session$/, ""),
    client_id: cfg.clientId,
    client_secret: cfg.clientSecret,
    refresh_token: binding.refresh_token,
  };
  bindings.delete(deviceId);   // 移交：BFF 不再持有
  defaultAccount.clear();
  return c.json(out);
});
```

## ⚠ 必须知道的限制

1. **client_secret 会存在板子 flash 里。** 开放平台的刷新端点是 confidential 的，
   必须带 `client_secret`（见 bff-demo `oauth.ts`）。这与旧文档
   "设备不接触任何 token / secret"（NFR-03、AC-12）相反：丢失设备 = 泄露应用密钥。
   `AC-12` 需改为"固件 bin 中不含，但设备 KV 中含"。建议给这个直连用途单独申请一个
   应用，出问题时只吊销它。
2. **IP 白名单。** `config.ts` 注释写明 accessToken 端点会"校验应用凭据与 IP 白名单"。
   板子换了网络后出口 IP 变化，如果应用开了 IP 白名单，刷新会被拒（日志
   `token refresh rejected`，界面显示「等待千问授权」）。需要平台侧关闭白名单或放开。
3. **HTTPS 证书。** 目前只有 `KI_QIANWEN_INSECURE_TLS=y`（不校验，凭据可被中间人截获）
   或在 KV `ki_qw_ca` 里放根证书 PEM。正式使用请放证书。
4. **refresh_token 失效**（过期/被撤销/和 BFF 同时使用导致重用检测）时，需要重新交接。
5. **响应缓冲 16 KB**。会话列表一次只取 8 条；原始 JSON 超过 16 KB 时本轮解析失败。
   字段名沿用 bff-demo `device.ts` 的多名兼容，真机需要抓一次日志确认。
6. 联机台球仍然需要同一局域网（与千问无关）。
