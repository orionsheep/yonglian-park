#!/bin/zsh
set -eu
cd "${0:A:h}/app"
echo '永联农耕园 · 实时客流识别'
echo '正在加载 YOLOX-S，启动后请保留此窗口。按 Control + C 停止。'
py=/usr/bin/python3
[[ -x ../.venv/bin/python3 ]] && py=../.venv/bin/python3
if ! "$py" -c 'import cv2,numpy,onnxruntime,scipy.optimize' 2>/dev/null; then
  echo '缺少运行依赖，请先双击「安装依赖.command」。'
  read -r '?按回车退出'
  exit 1
fi
if ! "$py" -B -u server.py "$@"; then
  echo '启动未完成。请检查上面的提示。'
  read -r '?按回车退出'
  exit 1
fi
