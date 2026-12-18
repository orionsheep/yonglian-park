# 永联·游迹
## 评委快速查看
浏览器直接打开 demo/游客游线规划图.html。无需安装或联网。点第 5 站，修改停留分钟，检查后续各站时间与导出结果。
## 三维研学路线  ·  Mac 1.27.0
进入「研学」页，导入 [示例行程](demo/永联研学示例.json)。按勘测路网连接各站，固定首尾优化站序，逐站飞览并切换二维对照。示例「农耕探源」从约 1,511 米缩短到 1,388 米。详见 [操作说明](demo/研学路线说明.md)。三维运行资源单独提供。
## 代码索引
- Mac/engine/src/GuideNav.hpp 包含路径规划与客流接收，GuideMap.hpp 含导览和乘坐交互。Mac/engine/metal 包含渲染源码。Mac/build-study.sh 不带参数编译 arm64 可执行文件，运行需要独立的大型场景资源。
- iOS/YonglianNav/App/MainViewController.mm 为导航界面与地图状态。Engine/Nav.hpp 为路线规划，App/Places.mm 构建两条游线并读取 i永联 的本地分类清单，定位切换见 App/PositionMode.inc。使用 XcodeGen project.yml，需另配签名与 Build/park 场景包。
- vision/app/model.py 负责 YOLOX-S 推理和帧间关联，server.py 负责本机服务与演示点位数字同步，live.js 和 paint.js 负责可视化。脚本使用本机回环地址，启动后在浏览器选择样片、导入视频或授权摄像头。模型及视频不在本代码包，另见演示材料。使用 macOS，在 vision/app/data 放入 yolox_s.onnx、square.mp4、hall.mp4，执行 vision/启动实时推理.command。若缺依赖，先运行 vision/安装依赖.command。
- demo/游客游线规划图.html 是包含源码、园区图和预设路线的离线应用。时间估计不含排队。网页调整不回写手机。
## 范围
本包用于代码审阅，包含可独立使用的游线规划页面。为控制体积，没有打包桌面和手机运行所需的完整航拍、几何体、纹理、导航资源与模型权重。原型只在本机演示，未连接生产监控。
模型出处 https://github.com/Megvii-BaseDetection/YOLOX/releases/tag/0.1.1rc0
测试视频来源 https://supervision.roboflow.com/assets/
