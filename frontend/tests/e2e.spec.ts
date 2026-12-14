// Playwright e2e 验收（审核建议四条）：快照到达 / 停滞时长 / 越权确认被拒 / 回放横幅
import { test, expect } from '@playwright/test'

test('快照到达：概览页显示已连接', async ({ page }) => {
  await page.goto('/')
  await expect(page.getByText('已连接')).toBeVisible({ timeout: 20000 })
})

test('停滞时长：实时值页显示连接状态', async ({ page }) => {
  await page.goto('/realtime')
  await expect(page.getByText(/已连接|数据停滞/)).toBeVisible({ timeout: 20000 })
})

test('越权确认被拒：无令牌确认报警返回 401', async ({ page }) => {
  await page.goto('/alarms')
  const status = await page.evaluate(() =>
    fetch('/api/alarms/1/ack', { method: 'POST' }).then((r) => r.status).catch(() => 0),
  )
  expect(status).toBe(401)
})

test('回放横幅：趋势查询历史后显示回放中', async ({ page }) => {
  await page.goto('/trend')
  await page.getByRole('button', { name: '查询历史' }).click()
  await expect(page.getByText('回放中')).toBeVisible({ timeout: 15000 })
})
