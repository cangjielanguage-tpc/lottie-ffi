# lottie-ffi 特性文档

## 介绍

lottie-ffi 是一个动画库，它可以解析Adobe After Effects软件通过Bodymovin插件导出的json格式的动画，并在移动设备上进行本地渲染。


## 1 LottieView 组件控制器

### 1.1 LottieView Interface API Description

```cangjie
@Component
public class LottieView {

    /* LottieView 配置项结构体 */
    var config: AnimationConfig
    /* 动画控制器 */
    var controller: LottieController

}
```


### 1.2 AnimationConfig struct

```cangjie
public struct AnimationConfig {

    /* 应用内的唯一 id，不配置时将自动随机生成 */
    var lottieId: String

    /**
     * 应用内的动画数据文件路径, 仅限 json 格式
     * path: 路径支持沙箱路径和网络资源
     * @example path: path: "/data/storage/el1/bundle/entry/resources/xxx/xxxx.json"
     * @example path: path: json 文件的 uri 下载链接
     */
    let path: String

    /* json 格式的动画数据, 仅限 json 字符串格式，优先级高于 path */
    let animationData: String
    
    /**
     * 是否循环播放/循环次数
     * 定为 Int64 数据类型，< 0 表示无限循环播放；= 0 表示 不循环播放；> 0 为设置重复播放的次数。
     */
    var loop: Int64

    /* 是否自动播放，默认 true */
    var autoplay: Bool

    /* 初始化动画资源播放时的整体帧范围[1-60]；两值相等时该配置不生效 */
    var initialSegment: (Float64, Float64)
    
    /* 动画填充模式，取值 Fill,Cover,Top,Bottom,Contain  */
    var contentMode: String

    /* 设置animator的刷帧率，范围1~120 */
    var frameRate: UInt8

    /* 是否使用缓存，默认true，使用缓存 */
    var useCache: Bool
    
    /* 当动画不可见时，是否跳过绘制：设为 true则跳过绘制，默认为 true */
    var autoSkip: Bool

    /* 控制动画操作，通过 LottieController()创建 */
    var controller: LottieController

    /* 监听事件，通过 new LottieListener() 创建 */
    let listener: LottieListener
    
    /* 设置Assets资源替换功能，[图片资源id，base64/uri] */
    let setImageAssetDelegate: Array<(String, String)>

    /* XComponent 边框圆角半径（px），默认 0.0，由 LottieView 透传 */
    var radius: Float64

    /* 内部使用：当前设备屏幕密度，由 LottieView 在 aboutToAppear 中自动填充 */
    let density: Float64

    /* internal（包内可见）：@ohos.animator 原生对象指针值，由 LottieView 构造后自动注入，
       不作为公共构造参数，外部不可访问 */
    var animator: Int64

    /* internal（包内可见）：动画可见性标记 */
    var visible: Bool

    /* internal（包内可见）：防止 LottieView aboutToAppear 重复初始化的标记 */
    var runOnce: Bool

    /**
     * 构造动画配置，全部参数均为命名参数且带默认值
     */
    public init(
        lottieId!: String = "",
        path!: String = "",
        radius!: Float64 = 0.0,
        animationData!: String = "",
        loop!: Int64 = -1,
        autoplay!: Bool = true,
        initialSegment!: (Float64, Float64) = (0.0, 0.0),
        contentMode!: String = "Contain",
        frameRate!: UInt8 = 30,
        useCache!: Bool = true,
        autoSkip!: Bool = true,
        controller!: LottieController = LottieController(),
        listener!: LottieListener = LottieListener(),
        density!: Float64 = 0.0,
        setImageAssetDelegate!: Array<(String, String)> = Array<(String, String)>()
    )
}
```


### 1.3 LottieListener 监听事件

```cangjie
public class LottieListener {

    /**
     * 构造监听器，全部回调参数均可选（缺省为空实现）
     */
    public init(
        onDrawFrame!: CFunc<() -> Unit> = { => return () },      /* 每帧绘制回调 */
        onEnterFrame!: CFunc<() -> Unit> = { => return () },     /* 进入每帧回调 */
        onLoopComplete!: CFunc<() -> Unit> = { => return () },   /* 单次循环播放结束回调 */
        onComplete!: CFunc<() -> Unit> = { => return () },       /* 动画播放完成回调 */
        onSegmentStart!: CFunc<() -> Unit> = { => return () },   /* 播放片段开始回调 */
        onDestroy!: CFunc<() -> Unit> = { => return () },        /* 动画销毁回调 */
        onConfigReady!: CFunc<() -> Unit> = { => return () },    /* 配置就绪回调 */
        onDataReady!: CFunc<() -> Unit> = { => return () },      /* 动画数据就绪回调 */
        onDOMLoaded!: CFunc<() -> Unit> = { => return () },      /* DOM 加载完成回调 */
        onDataFailed!: CFunc<() -> Unit> = { => return () },     /* 动画数据加载失败回调 */
        onLoadedImages!: CFunc<() -> Unit> = { => return () }    /* 图片资源加载完成回调 */
    )
}
```

### 1.4 ContentFIllMode 枚举与 getUniqueId

```cangjie
/* 动画填充模式枚举（contentMode 的取值来源） */
public enum ContentFIllMode <: Equatable<ContentFIllMode> {
    | Fill
    | Top
    | Cover
    | Bottom
    | Contain

    public operator func ==(rhs: ContentFIllMode): Bool
    public operator func !=(rhs: ContentFIllMode): Bool
}

/* 获取全局唯一动画 id；lottieId 为空时由 LottieView 在 aboutToAppear 中自动调用 */
public func getUniqueId(): String
```

> 注：枚举名 `ContentFIllMode` 的「FIll」为源码现状拼写（双大写 I），此处如实记录。
> 计划在下一个大版本更正为 `ContentFillMode`；届时旧名保留一个版本并以 `@Deprecated` 标注，
> 迁移方式：将类型引用直接替换为 `ContentFillMode`（枚举成员名不变）。

> **API 稳定性说明**：本文档字段的可变性/可选性均如实对应源码现状——
> `path`、`animationData`、`setImageAssetDelegate` 为 `let`（初始化后不可赋值），
> `listener` 为非可选 `let listener: LottieListener`。
> 若从早期版本升级且存在对这些字段的赋值代码，需改为通过 `AnimationConfig` 构造参数传入
> （`listener` 使用 `LottieListener()` 传入空回调实现即可），赋值语句需删除。


## 2 LottieController 单个动画控制器

### 2.1 LottieController Class API Description

```cangjie
public class LottieController <: XComponentController {

    /**
     * LottieController 的构造方法
     */
    public init() 
    
    /* internal（包内可见）：获取原生 CJLottieController 对象指针值，外部不可调用 */
    func getPtr(): Int64

    /* internal（包内可见）：获取原生 Animator 对象指针值，外部不可调用 */
    func getAnimatorPtr(): Int64

    /* 控制动画唯一id */
    public mut prop lottieId: String

    /* internal（包内可见）：lottieId 更新标记，用于驱动视图刷新 */
    var lottieIdIsUpdate: Bool = false

    /* 动画是否加载 */
    public prop isLoaded: Option<Bool>
    
    /* 动画当前帧号，默认为浮点数，调用setSubframe(false) 后为整数 */
    public prop currentFrame: Option<Float64>

    /* 设置当前帧号 */
    public func setCurrentFrame(currentFrame: Float64): Unit

    /* 动画当前帧数 */
    public prop currentRawFrame: Option<Float64>

    /* 设置当前原始帧数 */
    public func setCurrentRawFrame(currentRawFrame: Float64): Unit
    
    /* 当前动画播放片段的第一帧帧号  */
    public prop firstFrame: Option<Float64>
    
    /* 当前动画播放片段的总帧数 */
    public prop totalFrames: Option<Float64>
    
    /* 动画帧率 frame/s  */
    public prop frameRate: Option<Float64>
    
    /* 动画帧率 frame/ms */
    public prop frameMult: Option<Float64>
    
    /* 动画播放速度 */
    public prop playSpeed: Option<Float64>
    
    /* 动画播放方向，1 正向播放；-1 反向播放，0 获取播放方向失败。 */
    public prop playDirection: Option<Int64>
    
    /* 动画完成播放的次数 */
    public prop playCount: Option<Int64>
    
    /* 动画是否已暂停 */
    public prop isPaused: Option<Bool>
    
    /* 动画是否自动播放 */
    public prop autoplay: Option<Bool>
    
    /**
     * 动画播放结束后, 是否循环播放。默认值 -1, 值为 -1 时代表无限循环播放, 值 >=1 时为设置重复播放的次数
     * 定为 Int64 数据类型，< 0 表示无限循环播放；= 0 表示 不循环播放；> 0 为设置重复播放的次数。
     */
    public prop loop: Option<Int64>
    
    /* 当前动画片段完成单次播放的帧数 */
    public prop timeCompleted: Option<Float64>
    
    /* 当前动画片段序号 */
    public prop segmentPos: Option<Int64>
    
    /* 是否尽可能更新动画帧率 */
    public prop isSubframeEnabled: Option<Bool>
    
    /* 当前动画播放片段 */
    public prop segments: Array<(Float64, Float64)>
    
    /**
     * 动画播放
     */
    public func play(): Unit
    
    /**
     * 动画停止
     */
    public func stop(): Unit
    
    /**
     * 动画暂停播放切换
     */
    public func togglePause(): Unit
    
    /**
     * 动画销毁
     */
    public func destroy(): Unit
    
    /**
     * 动画暂停
     */
    public func pause(): Unit
    
    /**
     * 控制动画画面停止在某一帧或某个时刻
     * 参数 value - Float64类型,帧号(值>=0)或时刻(ms)
     * 参数 isFrame - ?Bool类型,true按帧控制, false按时间控制, 缺省默认false
     */
    public func goToAndStop(value: Float64, isFrame: ?Bool): Unit
    
    /**
     * 控制动画画面从在某一帧或某个时刻开始播放
     * 参数 value - Float64类型, 帧号(>=0)或时刻(ms)
     * 参数 isFrame - ?Bool类型, true按帧控制, false按时间控制, 缺省默认false
     */
    public func goToAndPlay(value: Float64, isFrame: ?Bool): Unit
    
    /**
     * 限定动画资源播放时的整体帧范围
     * 参数 start - Float64类型, 起始帧号
     * 参数 end - Float64类型, 结束帧号
     */
    public func setSegment(start: Float64, end: Float64): Unit
    
    /**
     * 设置仅播放指定范围的帧动画
     * 参数 segments - Array<(Float32, Float32)>类型, 片段或片段数组 若传入的是数组, 且当前loop!=0, 播放结束后, 仅循环播放最后一个片段
     * 参数 forceFlag - ?Bool类型, 值为true立刻生效, 值为false循环下次播放的时候生效
     */
    public func playSegments(segments: Array<(Float32, Float32)>, forceFlag: ?Bool): Unit
    
    /**
     * 重置动画播放片段, 使动画重新从第一帧开始播放完整动画
     * 参数 forceFlag - Bool类型, 值为true立刻生效, 值为false循环下次播放的时候生效
     */
    public func resetSegments(forceFlag: Bool): Unit
    
    /**
     * 设置播放速度
     * 参数 speed - Float64类型, 值为浮点类型, speed>0正向播放, speed<0反向播放, speed=0暂停播放, speed=1.0/-1.0正常速度播放
     */
    public func setSpeed(speed: Float64): Unit
    
    /**
     * 设置播放方向
     * 参数 direction - Int64类型, 1为正向, -1为反向
     */
    public func setDirection(direction: Int64): Unit
    
    /**
     * 设置尽可能的更新动画帧率
     * 参数 useSubFrames - Bool类型, true为使用子帧, false为不使用子帧
     * @return Bool类型,返回 true 代表执行成功，返回 false 代表执行失败.
     */
    public func setSubframe(useSubFrames: Bool): Bool
    
    /**
     * 获取动画播放时间
     * 参数 inFrames - ?Bool类型, 为 true 时获取帧数，值为 false 时获取时间(单位ms)，默认为 false。
     * @return Option<Float64>类型, 返回的帧数或者时间值，为 None 时代表获取失败。
     */
    public func getDuration(inFrames: ?Bool): Option<Float64>
    
    /**
     * 强制触发指定事件
     * 参数 name - String类型, 事件名称 'enterFrame' | 'loopComplete' | 'complete' | 'segmentStart' | 'destroy' | 'config_ready' | 'data_ready' | 'DOMLoaded' | 'error' | 'data_failed' | 'loaded_images'
     */
    public func triggerEvent(name: String): Unit
    
    /**
     * 添加监听事件
     * 参数 name - String类型, 事件名称
     * 参数 callback 事件回调函数
     */
    public func addEventListener(name: String, callback: CFunc<() -> Unit>): Unit
    
    /**
     * 移除监听事件
     * 参数 name - String类型, 事件名称
     * 参数 callback 移除后触发的事件回调函数
     */
    public func removeEventListener(name: String, callback: CFunc<() -> Unit>): Unit
    
    /**
     * 改变动画某个图层的颜色，当前支持st和fl图层
     * 参数 layer - String类型, 图层名称
     * 参数 startColor - Array<Float64>类型, 起始颜色，若 endColor 为空数组，则startColor为要修改的颜色，支持RGB和RGBA格式
     * 参数 endColor - Array<Float64>类型, 结束颜色，支持RGB和RGBA格式
     */
    public func changeColor(layer: String, startColor: Array<Float64>, endColor: Array<Float64>): Unit
    
    /**
     * 设置布局模式
     * @param contentMode - String类型, 布局模式，Fill,Cover,Top,Bottom,Contain，默认为 Contain
     */
    public func setContentMode(contentMode: String): Unit
    
    /**
     * 设置动画帧率
     * 参数 frameRate - Float64类型, 动画帧率，范围1~120
     */
    public func setFrameRate(frameRate: Float64): Unit
    
    /**
     * 设置动画重载
     * 参数 config - AnimationConfig类型, 动画配置
     */
    public func reload(config: AnimationConfig): Unit
    
}
```


## 3 LottieSource 全局动画控制器

### 3.1 LottieSource Class API Description

```cangjie
public class LottieSource {
    
    /**
     * 播放动画
     * 参数 lottieId - String类型, 动画唯一id
     */
    public func play(lottieId!: String = ""): Unit
    
    /**
     * 暂停动画
     * 参数 lottieId - String类型, 动画唯一id
     */
    public func pause(lottieId!: String = ""): Unit
    
    /**
     * 全局动画暂停与播放切换
     * 参数 lottieId - String类型, 动画唯一id
     */
    public func togglePause(lottieId!: String = ""): Unit
    
    /**
     * 停止动画
     * 参数 lottieId - String类型, 动画唯一id
     */
    public func stop(lottieId!: String = ""): Unit
    
    /**
     * 全局动画播放速度控制
     * 参数 speed - Float64类型, 全局动画播放速度控制，speed>0正向播放, speed<0反向播放, speed=0暂停播放, speed=1.0/-1.0正常速度播放
     * 参数 lottieId - String类型, 动画唯一id
     */
    public func setSpeed(speed: Float64,lottieId!: String = ""): Unit
    
    /**
     * 全局设置播放方向
     * 参数 direction - Float64类型,1.0为正向, -1.0为反向
     * 参数 lottieId - String类型, 动画唯一id
     */
    public func setDirection(direction: Float64,lottieId!: String = ""): Unit
    
    /**
     * 销毁动画
     * 参数 lottieId - String类型, 动画唯一id
     */
    public func destroy(lottieId!: String = ""): Unit
    
    /**
     * 全局设置播放帧率
     * 参数 frameRate - Float64类型, 播放帧率
     */
    public func setFrameRate(frameRate: Float64): Unit
    
    /**
     * 全局文件缓存清除
     * 参数 url - String类型, 动画资源 url；传空串时清除全部文件缓存。
     *       注意：缓存键为 url 的 SHA256 摘要，非 url 字符串不会命中任何缓存
     */
    public func clearFileCache(url!: String = ""): Unit
    
    /**
     * 设置文件缓存容器大小
     * 参数 size - Int64类型, 缓存文件的个数
     * 参数 capacity - Int64类型, 缓存文件的总大小
     */
    public func resizeFileCache(size: Int64, capacity: Int64): Unit
    
    /**
     * 设置缓存容器大小
     * 参数 size - Int64类型, 缓存容器可以动画个数
     * 参数 capacity - Int64类型, 缓存容器的总内存大小
     */
    public func resizeCache(size: Int64, capacity: Int64): Unit
    
    /**
     * 清空缓存容器
     */
    public func clearCache(): Unit
    
    /**
     * 移除指定动画的缓存
     * 参数 lottieId - String类型, 动画唯一id
     */
    public func removeCache(lottieId: String): Unit

    /**
     * 将 lottie 动画的某帧离屏渲染为图像数据
     * 参数 lottie - String类型, 动画唯一 id
     * 参数 frameNum - Float64类型, 帧序号
     * 参数 width - Float64类型, 宽度
     * 参数 height - Float64类型, 高度
     * @return Array<UInt8>类型
     */
    public func renderToImage(lottie: String,frameNum: Float64, width: Float64, height: Float64): Array<UInt8>
    
}
```

## 4 内部使用类型说明

以下类型在源码中声明为 public，但主要服务于 FFI 桥接与框架适配，不作为面向用户的主要 API：

| 类型 | 源码位置 | 说明 |
|---|---|---|
| LottieAnimator | animator.cj | @ohos.animator 适配器，由 LottieController 内部创建并持有 |
| LottieListenerConfig | lottie_listener.cj | 监听器的 @C 桥接结构体（由 LottieListener 转换而来） |
| ImageAssetDelegate | lottie_data_config.cj | 图片资源替换项的 @C 桥接结构体（refId/fileName 为 CString） |
| AnimationSegment | lottie_data_config.cj | 播放片段的 @C 桥接结构体（initFrame/endFrame，Float32） |
| LottieDataConfig | lottie_data_config.cj | AnimationConfig 的 @C FFI 镜像结构体，跨 FFI 传递配置 |
| ArrayBuffer | lottie.cj | renderToImage 原生返回缓冲的 @C 结构体（data: CPointer<UInt32>，size: Int64） |
