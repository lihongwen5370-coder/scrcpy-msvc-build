#!/bin/bash
set -e

cd "$(dirname "$0")"

echo "=== 测试 TCP 视频流 ==="
echo ""

# 清理之前的进程
pkill -f "scrcpy.*tcp-video" 2>/dev/null || true
sleep 1

echo "1. 启动 scrcpy (后台运行，日志输出到 /tmp/scrcpy_tcp_test.log)..."
./build/app/scrcpy --tcp-video=27183 -V debug > /tmp/scrcpy_tcp_test.log 2>&1 &
SCRCPY_PID=$!
echo "   scrcpy PID: $SCRCPY_PID"

echo ""
echo "2. 等待 scrcpy 启动和监听..."
sleep 5

echo ""
echo "3. 检查 scrcpy 日志（查找 tcp-video 相关）..."
grep -E "(tcp-video|listening|Server connected|Device)" /tmp/scrcpy_tcp_test.log | tail -10 || echo "   (暂无相关日志)"

echo ""
echo "4. 测试 TCP 连接..."
timeout 10 python3 tools/tcp_video_client.py 127.0.0.1 27183 2>&1 | head -20 || echo "   (连接失败或超时)"

echo ""
echo "5. 查看 scrcpy 完整日志（最后 30 行）..."
tail -30 /tmp/scrcpy_tcp_test.log

echo ""
echo "6. 清理..."
kill $SCRCPY_PID 2>/dev/null || true
wait $SCRCPY_PID 2>/dev/null || true

echo ""
echo "=== 测试完成 ==="
