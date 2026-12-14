# Instructions

- Following Playwright test failed.
- Explain why, be concise, respect Playwright best practices.
- Provide a snippet of code with the fix, if possible.

# Test info

- Name: e2e.spec.ts >> 停滞时长：实时值页显示连接状态
- Location: tests\e2e.spec.ts:9:1

# Error details

```
Error: expect(locator).toBeVisible() failed

Locator: getByText(/已连接|数据停滞/)
Expected: visible
Error: strict mode violation: getByText(/已连接|数据停滞/) resolved to 2 elements:
    1) <span class="conn" data-v-0dfb286d="">已连接</span> aka getByText('已连接')
    2) <span class="muted" data-v-67b301cc="">数据停滞 0.0 s</span> aka getByText('数据停滞 0.0 s')

Call log:
  - Expect "toBeVisible" getByText(/已连接|数据停滞/) with timeout 20000ms
  - waiting for getByText(/已连接|数据停滞/)

```

# Page snapshot

```yaml
- generic [ref=e3]:
  - banner [ref=e4]:
    - generic [ref=e5]: ILRM 工业实时监控
    - navigation [ref=e6]:
      - link "概览" [ref=e7] [cursor=pointer]:
        - /url: /
      - link "实时值" [ref=e8] [cursor=pointer]:
        - /url: ""
      - link "趋势" [ref=e9] [cursor=pointer]:
        - /url: /trend
      - link "组态" [ref=e10] [cursor=pointer]:
        - /url: /gfx
      - link "同屏" [ref=e11] [cursor=pointer]:
        - /url: /workspace
      - link "报警" [ref=e12] [cursor=pointer]:
        - /url: /alarms
    - generic [ref=e13]: 已连接
    - combobox "导航密度（FR-UX-13）" [ref=e14]:
      - option "操作员" [selected]
      - option "工程师"
    - button "?" [ref=e15] [cursor=pointer]
  - main [ref=e16]:
    - generic [ref=e17]:
      - generic [ref=e18]:
        - heading "实时值（全部 300 点）" [level=3] [ref=e19]
        - generic [ref=e20]: 数据停滞 0.0 s
      - generic [ref=e21]:
        - generic [ref=e22]:
          - generic [ref=e23]: 点ID
          - generic [ref=e24]: 名称
          - generic [ref=e25]: 值
          - generic [ref=e26]: 质量
          - generic [ref=e27]: 源时间
        - generic [ref=e28]:
          - generic [ref=e29] [cursor=pointer]:
            - generic [ref=e30]: "1"
            - generic [ref=e31]: p0001
            - generic [ref=e32]: 29.832℃
            - generic [ref=e33]: GOOD
            - generic [ref=e34]: 12:29:04 PM
          - generic [ref=e35] [cursor=pointer]:
            - generic [ref=e36]: "2"
            - generic [ref=e37]: p0002
            - generic [ref=e38]: 34.924kPa
            - generic [ref=e39]: GOOD
            - generic [ref=e40]: 12:29:04 PM
          - generic [ref=e41] [cursor=pointer]:
            - generic [ref=e42]: "3"
            - generic [ref=e43]: p0003
            - generic [ref=e44]: 54.916%
            - generic [ref=e45]: GOOD
            - generic [ref=e46]: 12:29:04 PM
          - generic [ref=e47] [cursor=pointer]:
            - generic [ref=e48]: "4"
            - generic [ref=e49]: p0004
            - generic [ref=e50]: 47.965rpm
            - generic [ref=e51]: GOOD
            - generic [ref=e52]: 12:29:04 PM
          - generic [ref=e53] [cursor=pointer]:
            - generic [ref=e54]: "5"
            - generic [ref=e55]: p0005
            - generic [ref=e56]: 关
            - generic [ref=e57]: GOOD
            - generic [ref=e58]: 12:29:04 PM
          - generic [ref=e59] [cursor=pointer]:
            - generic [ref=e60]: "6"
            - generic [ref=e61]: p0006
            - generic [ref=e62]: 64.849MPa
            - generic [ref=e63]: GOOD
            - generic [ref=e64]: 12:29:04 PM
          - generic [ref=e65] [cursor=pointer]:
            - generic [ref=e66]: "7"
            - generic [ref=e67]: p0007
            - generic [ref=e68]: 101.465bar
            - generic [ref=e69]: GOOD
            - generic [ref=e70]: 12:29:04 PM
          - generic [ref=e71] [cursor=pointer]:
            - generic [ref=e72]: "8"
            - generic [ref=e73]: p0008
            - generic [ref=e74]: 94.588A
            - generic [ref=e75]: GOOD
            - generic [ref=e76]: 12:29:04 PM
          - generic [ref=e77] [cursor=pointer]:
            - generic [ref=e78]: "9"
            - generic [ref=e79]: p0009
            - generic [ref=e80]: 85.860V
            - generic [ref=e81]: GOOD
            - generic [ref=e82]: 12:29:04 PM
          - generic [ref=e83] [cursor=pointer]:
            - generic [ref=e84]: "10"
            - generic [ref=e85]: p0010
            - generic [ref=e86]: 开
            - generic [ref=e87]: GOOD
            - generic [ref=e88]: 12:29:04 PM
          - generic [ref=e89] [cursor=pointer]:
            - generic [ref=e90]: "11"
            - generic [ref=e91]: p0011
            - generic [ref=e92]: 118.276℃
            - generic [ref=e93]: GOOD
            - generic [ref=e94]: 12:29:04 PM
          - generic [ref=e95] [cursor=pointer]:
            - generic [ref=e96]: "12"
            - generic [ref=e97]: p0012
            - generic [ref=e98]: 53.354kPa
            - generic [ref=e99]: GOOD
            - generic [ref=e100]: 12:29:04 PM
          - generic [ref=e101] [cursor=pointer]:
            - generic [ref=e102]: "13"
            - generic [ref=e103]: p0013
            - generic [ref=e104]: 20.488%
            - generic [ref=e105]: GOOD
            - generic [ref=e106]: 12:29:04 PM
          - generic [ref=e107] [cursor=pointer]:
            - generic [ref=e108]: "14"
            - generic [ref=e109]: p0014
            - generic [ref=e110]: 74.637rpm
            - generic [ref=e111]: GOOD
            - generic [ref=e112]: 12:29:04 PM
          - generic [ref=e113] [cursor=pointer]:
            - generic [ref=e114]: "15"
            - generic [ref=e115]: p0015
            - generic [ref=e116]: 关
            - generic [ref=e117]: GOOD
            - generic [ref=e118]: 12:29:04 PM
          - generic [ref=e119] [cursor=pointer]:
            - generic [ref=e120]: "16"
            - generic [ref=e121]: p0016
            - generic [ref=e122]: 44.751MPa
            - generic [ref=e123]: GOOD
            - generic [ref=e124]: 12:29:04 PM
          - generic [ref=e125] [cursor=pointer]:
            - generic [ref=e126]: "17"
            - generic [ref=e127]: p0017
            - generic [ref=e128]: 63.174bar
            - generic [ref=e129]: GOOD
            - generic [ref=e130]: 12:29:04 PM
          - generic [ref=e131] [cursor=pointer]:
            - generic [ref=e132]: "18"
            - generic [ref=e133]: p0018
            - generic [ref=e134]: 71.882A
            - generic [ref=e135]: GOOD
            - generic [ref=e136]: 12:29:04 PM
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
> 11 |   await expect(page.getByText(/已连接|数据停滞/)).toBeVisible({ timeout: 20000 })
     |                                            ^ Error: expect(locator).toBeVisible() failed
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
  23 |   await page.goto('/trend')
  24 |   await page.getByRole('button', { name: '查询历史' }).click()
  25 |   await expect(page.getByText('回放中')).toBeVisible({ timeout: 15000 })
  26 | })
  27 | 
```