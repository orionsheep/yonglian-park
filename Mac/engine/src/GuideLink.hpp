#pragma once
// 导览穿梭的接口约定：地图界面（GuideMap.hpp，主线程）与飞行逻辑（Pilot.hpp，渲染线程）之间只通过这里交换数据。
// 坐标全部是引擎世界坐标：x、y 为水平面（与 Codex 摄影测量坐标一致），z 向上；az 为方位角（度，0 指向 +y，顺时针为正，与 PoseAngles 一致）。
#include <atomic>
#include <mutex>
#include <optional>
#include <string>
#include <simd/simd.h>
#include <vector>
#include <memory>
namespace yl {
enum class GuideKind : int { Spot = 0, Zone = 1, Gate = 2, Free = 3, Overview = 4 };
struct FlyRequest {
 simd_float2 world{};          // 目标点水平坐标
 GuideKind kind = GuideKind::Spot;
 std::string label;            // 到达后在 HUD 提示的名字
 bool orbit = true;            // 到达后是否慢速环绕
 float planDistance=0, planAz=0, planFov=75;
};
struct GuideLink {
 struct Projection { simd_float3 eye,front,right,down; simd_float4 k; };
 Projection projection{};
 std::atomic<bool> studyOn{false};
 // 主线程 -> 渲染线程：请求飞往某点（新请求覆盖旧请求）
 std::mutex lock;
 std::optional<FlyRequest> pending;
 void flyTo(FlyRequest r) { std::lock_guard g(lock); pending = std::move(r); }
 std::optional<FlyRequest> take() { std::lock_guard g(lock); auto r = std::move(pending); pending.reset(); return r; }
 // 渲染线程 -> 主线程：每帧写入相机状态，供小地图显示位置和朝向
 std::atomic<float> camX{0}, camY{0}, camZ{0}, camAz{0}, camEl{0}, camHfov{65};
 std::atomic<bool> flying{false}, orbiting{false};
 std::atomic<bool> stopOrbit{false};   // 主线程请求停止环绕
 // ---- 场景内地标名牌（GuideOverlay.hpp 在渲染线程、与三维画面同一帧用 Metal 画，无界面层延迟） ----
 struct Mark{simd_float2 xy;float range;int priority;};   // 水平位置、最远显示距离、优先级（小的先放）
 std::vector<Mark> marks;              // 主线程设置后不再改（markSet 之后只读）
 std::atomic<bool> markSet{false};
 struct Sprite{float x,y,w,h;float pw,ph;};               // 图集中的像素矩形、名牌的点尺寸
 struct Atlas{std::vector<uint32_t> pixels;int w=0,h=0;   // BGRA 预乘 alpha，按 sRGB 编码
  std::vector<Sprite> sprites;std::vector<int> spriteOf;int hot=-1;
  int puffer=-1;                  // 河豚五档的第一张（之后四张连续）；-1 表示没有
  std::vector<int> crowdChip;     // 每个客流点的名称人数牌
  unsigned crowdVer=0;};          // 名称牌对应的客流版本
 std::shared_ptr<const Atlas> atlas;   // 受 lock 保护；主线程换图集（初始化、选中变化）
 std::atomic<unsigned> atlasVersion{0};
 void setAtlas(std::shared_ptr<const Atlas> a){std::lock_guard g(lock);atlas=std::move(a);atlasVersion++;}
 std::shared_ptr<const Atlas> getAtlas(){std::lock_guard g(lock);return atlas;}
 // 豚鼓鼓 3D 精灵表（tools/puffer3d.py 渲染）：行 = 档位×俯角，列 = 方位；主线程启动时设一次
 struct Sheet{std::vector<uint32_t> pixels;int w=0,h=0,cell=192,yaws=12,pitches=2;float pitch[2]={18,48};};
 std::shared_ptr<const Sheet> sheet;std::atomic<unsigned> sheetVersion{0};
 void setSheet(std::shared_ptr<const Sheet> s){std::lock_guard g(lock);sheet=std::move(s);sheetVersion++;}
 std::shared_ptr<const Sheet> getSheet(){std::lock_guard g(lock);return sheet;}
 std::atomic<bool> labels{true};       // 玩家开关（L）
 std::atomic<bool> overlayOn{true};    // 界面状态（地图页打开、隐藏界面时关）
 std::atomic<float> pointsWide{960};   // 游戏画面在窗口里的宽度（点），用来把名牌点尺寸换成画面像素
 // 渲染线程 -> 主线程：本帧放下的名牌（画面比例坐标，左上为 0），用于点击
 struct Placed{int index;float x0,y0,x1,y1;};
 std::vector<Placed> placed;           // 受 lock 保护
 void setPlaced(std::vector<Placed>&& p){std::lock_guard g(lock);placed=std::move(p);}
 std::vector<Placed> getPlaced(){std::lock_guard g(lock);return placed;}
 // ---- 导航：路线（引擎水平坐标折线）、「我的位置」、跟随镜头 ----
 std::shared_ptr<const std::vector<simd_float2>> route;   // 受 lock 保护；空 = 无路线
 std::atomic<unsigned> routeVersion{0};
 void setRoute(std::shared_ptr<const std::vector<simd_float2>> r){std::lock_guard g(lock);route=std::move(r);routeVersion++;}
 std::shared_ptr<const std::vector<simd_float2>> getRoute(){std::lock_guard g(lock);return route;}
 std::atomic<float> routeDone{0};        // 已走过的路线长度（引擎单位），走过的部分画成灰色
 std::atomic<bool> meOn{false};          // 有定位
 std::atomic<float> meX{0},meY{0},meHeading{0},meAccuracy{8};  // 位置、朝向（度，0 指向 +y，顺时针）、精度（引擎单位）
 std::atomic<bool> follow{false};
 std::atomic<int> followStyle{0};        // 主线程请求跟随；玩家操作后渲染线程清掉
 // ---- 客流：每个统计点的位置、范围、拥挤度（0 空闲 ~ 1 饱和）、人数 ----
 struct Crowd{simd_float2 xy;float radius,level;int count;int mark=-1;};  // mark：对应的地标下标（开客流时这个地标的名牌让位给河豚）
 // 园里的人（摄像头识别后的位置；现在由模拟器在园路上生成）：每人画成一条小豚鼓鼓
 struct Person{simd_float2 xy;float heading,level;int hot;};  // heading：行走方位（弧度，x 轴起逆时针）；level：身边拥挤度 0..1；hot：所属客流点
 std::shared_ptr<const std::vector<Person>> people;std::atomic<unsigned> peopleVersion{0};
 void setPeople(std::shared_ptr<const std::vector<Person>> v){std::lock_guard g(lock);people=std::move(v);peopleVersion++;}
 std::shared_ptr<const std::vector<Person>> getPeople(){std::lock_guard g(lock);return people;}
 // 模型俯视勘测（渲染线程启动时做一次）：每格最高的非植被面的类别（1 铺装 2 草地 3 其他 4 水）与高度
 struct Survey{float x0=0,y0=0,cell=.5f;int w=0,h=0;std::vector<uint8_t> cls;std::vector<float> z;};
 std::shared_ptr<const Survey> survey;std::atomic<unsigned> surveyVersion{0};
 void setSurvey(std::shared_ptr<const Survey> v){std::lock_guard g(lock);survey=std::move(v);surveyVersion++;}
 std::shared_ptr<const Survey> getSurvey(){std::lock_guard g(lock);return survey;}
 std::shared_ptr<const std::vector<Crowd>> crowd;
 std::atomic<unsigned> crowdVersion{0};
 std::atomic<bool> crowdOn{false};
 void setCrowd(std::shared_ptr<const std::vector<Crowd>> c){std::lock_guard g(lock);crowd=std::move(c);crowdVersion++;}
 std::shared_ptr<const std::vector<Crowd>> getCrowd(){std::lock_guard g(lock);return crowd;}
};
}
