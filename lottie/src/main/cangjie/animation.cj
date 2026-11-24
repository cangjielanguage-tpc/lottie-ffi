package lottie

import ohos.display.*
import std.collection.ArrayList



@FastNative
foreign {

    func cj_LottieView_uniqueID(): CJBytesArray

    func cj_LottieView_createNativeRoot(lottieId: CString, config: LottieDataConfig): Unit

}

public enum ContentFIllMode  <: Equatable<ContentFIllMode>{
	|Fill
	|Top
	|Cover
	|Bottom
	|Contain

    public operator func ==(rhs: ContentFIllMode): Bool {
        match ((this, rhs)) {
            case (Fill, Fill) => true
            case (Top, Top) => true
            case (Cover, Cover) => true
            case (Bottom, Bottom) => true
            case (Contain, Contain) => true
            case _ => false
        }
    }

    public operator func !=(rhs: ContentFIllMode): Bool {
        return !(this == rhs)
    }
}

public struct AnimationConfig {

    /**
     * 应用内的唯一id
     * lottieId 用作控制动画的核心参数，默认可不设置，设置时要唯一，建议使用纯字母和数字
     * @example lottieId: 'lottie1'
     */
    public var lottieId: String

    /**
     * 应用内的动画数据文件路径, 仅限 json 格式
     * path 路径支持沙箱路径和网络资源
     * @example path: path: "/data/storage/el1/bundle/entry/resources/xxx/xxxx.json"
     * @example path: path: json 文件的 uri 下载链接
     */
    public let path: String

    /**
     * json 格式的动画数据, 仅限 json 字符串格式，优先级高于 path
     */
    public let animationData: String

    /**
     * 是否循环播放/循环次数.
     * 默认值 -1, 值为 -1 时代表无限循环播放, 值 >=1 时为设置重复播放的次数
     * 定为 Int64 数据类型，< 0 表示无限循环播放；= 0 表示 不循环播放；> 0 为设置重复播放的次数。
     */
    public var loop: Int64

    /**
     * 自动播放设置
     */
    public var autoplay: Bool

    /**
     * 初始化动画资源播放时的整体帧范围: [1-60]
     */
    public var initialSegment: (Float64, Float64)

    /**
     * 动画填充模式 支持填充模式：Fill, Top, Cover, Bottom, Contain  默认模式是：Contain
     */
    public var contentMode: String

    /**
     * 设置 animator 的刷帧率，范围 1 ~ 120
     */
    public var frameRate: UInt8

    /**
     * 当动画不可见时，是否跳过绘制：设为 true 则跳过绘制，设为 false 则不跳过绘制(即无条件绘制)，默认值为true
     */
    public var autoSkip: Bool

    /**
     * 控制动画操作，通过 LottieController()创建
     */
    var controller: LottieController

    /**
     * 监听事件，通过 new LottieListener()创建
     */
    public let listener: LottieListener

    /**
     * 设置待替换的图像资源(url/base64)
     * 设置 Assets 资源替换功能，[图片资源 id，base64/uri]
     */
    public let setImageAssetDelegate: Array<(String, String)>

    /**
     * 当前设备的屏幕密度
     */
    public let density: Float64

    /**
     * 是否使用缓存，默认 true，使用缓存
     */
    public var useCache: Bool

    /* 设置 Xcomponent 的边框圆角 */
    public var radius: Float64

    /* cangjie 端利用 @ohos.animator 和 c 交互，c 端 Animator 对象的指针值。
       内部字段（包内可见）：由 LottieView 在构造后注入，不作为公共构造参数，
       防止外部注入任意 Int64 值作为指针经 FFI 传入原生层。*/
    var animator: Int64

    /* 以下为内部状态标记（包内可见），由 LottieView 读写，外部赋值无意义且危险 */
    var visible: Bool = false
    var runOnce: Bool = false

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
    ) {
        this.loop = loop
        this.autoplay = autoplay
        this.autoSkip = autoSkip
        this.lottieId = lottieId
        this.path = path
        this.animationData = animationData
        this.initialSegment = initialSegment
        this.contentMode = contentMode
        this.frameRate = frameRate
        this.listener = listener
        this.density = density
        this.controller = controller
        this.setImageAssetDelegate = setImageAssetDelegate
        this.useCache = useCache
        this.radius = radius
        this.animator = 0
    }

    /*
     * 生成 FFI 调用所需的 LottieDataConfig。
     * 返回 LottieNativeConfig（额外携带原始数组句柄与数组本身）：C 侧在
     * FFI 调用期间会把全部 CString 拷贝为 std::string，调用返回后调用方
     * 必须调用 freeLottieDataConfig 释放本次分配的原生资源（否则每次调用
     * 泄漏 4+2×N 个 CString 及数组 pin）。
     * 注：不能以元组返回（仓颉元组成员不允许为 @C struct）。
     */
    func toLottieDataConfig(): LottieNativeConfig {
        unsafe {
            let segment: VArray<Float64, $2> = [this.initialSegment[0], this.initialSegment[1]]

            let len: Int64 = this.setImageAssetDelegate.size
            // 已分配 CString 的收集表：构造中途抛异常（如分配失败）时在 catch 中统一释放，
            // 避免半构造状态泄漏原生字符串（Array 定长无 append，收集表用 ArrayList）
            var allocated: ArrayList<CString> = ArrayList<CString>()
            let segments: Array<ImageAssetDelegate>
            var handleOpt: Option<CPointerHandle<ImageAssetDelegate>> = None
            try {
                if (len > 0) {
                    let item1: CString = LibC.mallocCString(this.setImageAssetDelegate[0][0])
                    allocated.add(item1)
                    let item2: CString = LibC.mallocCString(this.setImageAssetDelegate[0][1])
                    allocated.add(item2)
                    let empty_item: ImageAssetDelegate = ImageAssetDelegate(item1, item2)
                    segments = Array<ImageAssetDelegate>(len, repeat: empty_item)
                    for (i in 1..len) {
                        let res: (String, String) = this.setImageAssetDelegate[i]
                        let res0: CString = LibC.mallocCString(res[0])
                        allocated.add(res0)
                        let res1: CString = LibC.mallocCString(res[1])
                        allocated.add(res1)
                        segments[i] = ImageAssetDelegate(res0, res1)
                    }
                } else {
                    segments = Array<ImageAssetDelegate>()
                }
                let lottieIdStr: CString = LibC.mallocCString(this.lottieId)
                allocated.add(lottieIdStr)
                let pathStr: CString = LibC.mallocCString(this.path)
                allocated.add(pathStr)
                let animationDataStr: CString = LibC.mallocCString(this.animationData)
                allocated.add(animationDataStr)
                let contentModeStr: CString = LibC.mallocCString(this.contentMode)
                allocated.add(contentModeStr)
                let handleSegments: CPointerHandle<ImageAssetDelegate> = acquireArrayRawData(segments)
                handleOpt = Some(handleSegments)
                // 此后的 LottieDataConfig/LottieNativeConfig 构造均为纯成员赋值（无原生分配），
                // 不会抛异常；成功返回后所有权移交调用方（由 freeLottieDataConfig 释放）
                let config = LottieDataConfig(
                    lottieId: lottieIdStr,
                    loop: this.loop,
                    autoplay: this.autoplay,
                    autoSkip: this.autoSkip,
                    path: pathStr,
                    animationData: animationDataStr,
                    initialSegment: segment,
                    contentMode: contentModeStr,
                    frameRate: this.frameRate,
                    listener: LottieListenerConfig(this.listener),
                    density: this.density,
                    controller: this.controller.getPtr(),
                    setImageAssetDelegate: handleSegments.pointer,
                    setImageAssetDelegateSize: len,
                    useCache: this.useCache,
                    animator: this.animator
                )
                return LottieNativeConfig(config, handleSegments, segments)
            } catch (e: Exception) {
                // 构造中途失败：释放已分配的原生字符串后重新抛出，避免半构造泄漏
                for (s in allocated) {
                    LibC.free(s)
                }
                // 数组句柄（pin）同样必须释放（评审 #7）：后续构造当前虽为纯赋值不抛异常，
                // 但该契约不能只靠注释维持——构造逻辑一旦加入可抛出操作即产生句柄泄漏
                if (let Some(h) <- handleOpt) {
                    releaseArrayRawData(h)
                }
                throw e
            }
        }
    }
}

/*
 * toLottieDataConfig 的返回值容器（FFI 所需的 @C 配置结构体、数组句柄
 * 与数组本身）。元组成员不允许为 @C struct，故使用 class 封装。
 */
class LottieNativeConfig {
    let config: LottieDataConfig
    let handleSegments: CPointerHandle<ImageAssetDelegate>
    let segments: Array<ImageAssetDelegate>

    init(config: LottieDataConfig, handleSegments: CPointerHandle<ImageAssetDelegate>,
        segments: Array<ImageAssetDelegate>) {
        this.config = config
        this.handleSegments = handleSegments
        this.segments = segments
    }
}

/*
 * 释放 toLottieDataConfig 产生的原生资源。
 * 前置条件：对应的 FFI 调用（cj_LottieView_createNativeRoot /
 * cj_LottieController_reload 等）已经同步返回，C 侧拷贝已完成。
 */
func freeLottieDataConfig(c_config: LottieDataConfig, handle: CPointerHandle<ImageAssetDelegate>,
    segments: Array<ImageAssetDelegate>): Unit {
    unsafe {
        LibC.free(c_config.lottieId)
        LibC.free(c_config.path)
        LibC.free(c_config.animationData)
        LibC.free(c_config.contentMode)
        releaseArrayRawData(handle)
        for (seg in segments) {
            LibC.free(seg.refId)
            LibC.free(seg.fileName)
        }
    }
}


public func getUniqueId(): String {
    unsafe {
        let res: CJBytesArray = cj_LottieView_uniqueID()
        let id: String = BytesArrayToString(res)
        free_CJBytesArray(res)
        return id
    }
}


/**
 * 创建Native的UI组件
 *
 * @param { string } lottieId - 动画ID
 * @param { Object } config - 动画配置
 */
func createNativeRoot(lottieId: String, config: AnimationConfig): Unit {
    unsafe {
        let id: CString = LibC.mallocCString(lottieId)
        try {
            let nativeConfig = config.toLottieDataConfig()
            try {
                cj_LottieView_createNativeRoot(id, nativeConfig.config)
            } finally {
                // FFI 调用已同步返回，C 侧拷贝完成；任何退出路径都释放本次分配的原生资源
                freeLottieDataConfig(nativeConfig.config, nativeConfig.handleSegments, nativeConfig.segments)
            }
        } finally {
            // 任何退出路径（异常/提前返回）都释放 mallocCString 分配的原生字符串
            LibC.free(id)
        }
    }
}


/**
 * 设置组件当前是否可见
 * @param { string } lottieId - 动画ID
 * @param { boolean } visible - 是否可见
 */
//TODO:lipei-----------------------------------[未实现]-----------------------------------------------
func lottieSetVisible(lottieId: String, visible: Bool): Unit {}
