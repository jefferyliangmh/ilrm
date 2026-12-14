INSERT INTO alarm_rule(point_id, kind, setpoint, deadband, on_delay_ms, off_delay_ms, priority, requires_ack, area, target_state, deviation_limit, rate_limit, status)
VALUES (1, 'high', 60, 2, 0, 0, 1, true, 'area1', 0, 0, 0, 'active')
ON CONFLICT DO NOTHING;
