# Instructions

- Following Playwright test failed.
- Explain why, be concise, respect Playwright best practices.
- Provide a snippet of code with the fix, if possible.

# Test info

- Name: e2e.spec.ts >> 回放横幅：趋势查询历史后显示回放中
- Location: tests\e2e.spec.ts:22:1

# Error details

```
Error: page.goto: net::ERR_CONNECTION_REFUSED at http://127.0.0.1:8080/trend
Call log:
  - navigating to "http://127.0.0.1:8080/trend", waiting until "load"

```

# Page snapshot

```yaml
- generic [ref=e2]:
  - generic [ref=e3]:
    - generic [ref=e6]:
      - heading "嗯… 无法访问此页面" [level=1] [ref=e7]
      - paragraph [ref=e8]:
        - strong [ref=e9]: 127.0.0.1
        - text: 拒绝连接。
      - generic [ref=e10]:
        - paragraph [ref=e11]: 请尝试：
        - list [ref=e12]:
          - listitem [ref=e13]: •检查连接
          - listitem [ref=e14]:
            - text: •
            - link "检查代理和防火墙" [ref=e15] [cursor=pointer]:
              - /url: "#buttons"
      - generic [ref=e16]: ERR_CONNECTION_REFUSED
    - button "刷新" [ref=e19] [cursor=pointer]
  - generic [ref=e20]: Microsoft Edge
```

# Test source

```ts
  1  | // Playwright e2e 验收（审核建议四条）：快照到达 / 停滞时长 / 越权确认被拒 / 回放横幅
  2  | import { test, expect } from '@playwright/test'
  3  | 
  4  | test('快照到达：概览页显示已连接', async ({ page }) => {
  5  |   await page.goto('/')
  6  |   await expect(page.getByText('已连接')).toBeVisible({ timeout: 20000 })
  7  | })
  8  | 
  9  | test('停滞时长：实时值页显示连接状态', async ({ page }) => {
  10 |   await page.goto('/realtime')
  11 |   await expect(page.getByText(/已连接|数据停滞/)).toBeVisible({ timeout: 20000 })
  12 | })
  13 | 
  14 | test('越权确认被拒：无令牌确认报警返回 401', async ({ page }) => {
  15 |   await page.goto('/alarms')
  16 |   const status = await page.evaluate(() =>
  17 |     fetch('/api/alarms/1/ack', { method: 'POST' }).then((r) => r.status).catch(() => 0),
  18 |   )
  19 |   expect(status).toBe(401)
  20 | })
  21 | 
  22 | test('回放横幅：趋势查询历史后显示回放中', async ({ page }) => {
> 23 |   await page.goto('/trend')
     |              ^ Error: page.goto: net::ERR_CONNECTION_REFUSED at http://127.0.0.1:8080/trend
  24 |   await page.getByRole('button', { name: '查询历史' }).click()
  25 |   await expect(page.getByText('回放中')).toBeVisible({ timeout: 15000 })
  26 | })
  27 | 
```