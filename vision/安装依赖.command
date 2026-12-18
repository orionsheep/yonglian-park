#!/bin/zsh
set -eu
cd "${0:A:h}"
py=/usr/bin/python3
if [[ -x /opt/homebrew/bin/python3.11 ]]; then py=/opt/homebrew/bin/python3.11; fi
"$py" -m venv .venv
.venv/bin/python3 -m pip install "numpy==1.26.4" "scipy==1.11.4" "opencv-python-headless==4.11.0.86" "onnxruntime==1.19.2"
echo '依赖已装入工具目录。请双击「启动实时推理.command」。'
