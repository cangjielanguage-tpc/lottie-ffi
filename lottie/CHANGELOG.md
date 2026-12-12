## 1.0.4

- 修改 cjpm.toml target 链接选项，完全开启 relro

## 1.0.3

- 安全加固与 API 可见性收窄（破坏性变更说明）：
  - `AnimationConfig` 的 `animator`、`visible`、`runOnce` 字段与 `LottieController` 的 `getPtr()`、`getAnimatorPtr()`、`lottieIdIsUpdate` 收窄为 internal（包内可见），不再对外暴露；`AnimationConfig` 公共构造移除 `animator` 参数（该指针由 `LottieView` 内部注入，防止外部把任意 Int64 当指针经 FFI 传入原生层）。
  - 受影响的外部用法：若曾直接读取/赋值上述成员，请改用公共 API（播放控制使用 `LottieController`/`LottieSource` 的方法）；`animator` 无需外部设置。
  - 说明：`path`、`animationData`、`listener`、`setImageAssetDelegate` 为不可变（`let`），须通过构造参数传入——此为源码既有行为，API 文档 feature_api.md 早期版本误标为 `var`/可选，现按源码如实修正（见 feature_api.md「API 稳定性说明」）。
- 非法入参的边界行为（与旧实现的差异，合法取值行为不变）：
  - `setFrameRate`：`0` 仍表示「使用动画源帧率」（语义不变）；负值、NaN/Inf、以及钳制后小于 1 的残余帧率将被拒绝并保持原状态（旧实现负值/NaN 会生成非法帧率区间并以 0 帧率继续播放）。
  - `setSpeed`：拒绝 NaN/Inf 与绝对值大于 100 的速度；绝对值小于 1e-6 的速度按暂停处理（旧实现会以「播放中但帧不推进」的状态挂起）。
  - `setDirection`：拒绝 NaN/Inf；方向按符号归一化为 ±1（旧实现大值 double→int 转换属未定义行为）。
  - `renderToImage`：拒绝大于等于总帧数的帧号与非法宽高，返回空结果（旧实现越界帧号/非整数宽高会越界读写）。

## 1.0.2

- 适配 DevEco Studio 6.1.1。
  - DevEco Studio 6.1.1 Release (6.1.1.280)
  - Cangjie Support Plugin 6.1.1.280
  - Cangjie Compiler: 1.1.3 (cjnative)
  - compatibility-sdk-6.1.1.280

## 1.0.1

- 适配仓颉 1.1.0。
  - DevEco Studio 6.0.0 Release(6.0.0.879)
  - Cangjie Support Plugin 6.0.0.879
  - Cangjie Compiler: 1.1.0 (cjnative)

## 1.0.0

- 支持通过沙箱路径方式加载动画
- 支持加载网络资源以URI路径方式加载动画
- 支持动画播放、暂停、销毁等功能