package lottie

import kit.UIKit.*

internal import kit.BasicServicesKit.SystemDateTime

internal import std.collection.HashMap

import std.sync.Mutex

@FastNative
foreign {

    func cj_LottieAnimator_createLottieAnimator(): Int64

    func cj_LottieAnimator_handleAnimator(jView: Int64, cb: CFunc<(UInt8, Int64) -> Unit>): Unit

    func cj_LottieAnimator_setAnimatorFrameRate(jView: Int64, cb: CFunc<(Int64, Float64) -> Unit>): Unit

    func cj_LottieAnimator_onFrame(jView: Int64): Unit

}

private var controllerMap: HashMap<Int64, Option<LottieAnimator>> = HashMap<Int64, Option<LottieAnimator>>()

// 保护 controllerMap 的跨线程访问：native animator 线程经 @C 回调读、仓颉 UI 线程构造写（SEC-M5）
private let ANIMATOR_LOCK = Mutex()

// 锁内完成读取（合并 check-then-act 竞争窗口，get 一步取值），返回引用快照供锁外使用
private func getAnimatorRef(jView: Int64): Option<LottieAnimator> {
    ANIMATOR_LOCK.lock()
    try {
        if (let Some(animator) <- controllerMap.get(jView)) {
            return animator
        }
        return None
    } finally {
        ANIMATOR_LOCK.unlock()
    }
}

// 控制器销毁时移除表项（评审 #3）：避免条目与 LottieAnimator 永久滞留（泄漏），
// 以及 native 回调（handleAnimator/setAnimatorFrameRate）命中已销毁控制器的 animator。
// 注：native 侧 CJAnimator 对象与 OHOS animator 的停止属所有权重构项（F5，暂缓）
internal func removeAnimatorRef(jView: Int64): Unit {
    ANIMATOR_LOCK.lock()
    try {
        controllerMap.remove(jView)
    } finally {
        ANIMATOR_LOCK.unlock()
    }
}

/**
 * Sets the expected frame rate range for the animation of an animator.
 */
@C
func setAnimatorFrameRate(jView: Int64, frameRatesNew: Float64): Unit {
    if (let Some(animator) <- getAnimatorRef(jView)) {
        animator.setFrameRate(frameRatesNew)
    }
}

/**
 * handle the animator.
 * state - 0: create - create an Animator.
 * state - 1: cancel - cancel the Animator.
 * state - 2: play   - Starts the animation of an animator.
 * state - 3: pause  - Pauses the animation of an animator.
 * state - 4: stop   - Ends the animation of an animator.
 */
@C
func handleAnimator(state: UInt8, jView: Int64): Unit {
    // 锁内取快照，锁外调用：animator 方法可能触发状态回调再进本表，锁内调用会死锁
    if (let Some(animator) <- getAnimatorRef(jView)) {
        match (state) {
            //因为编译问题，将 初始化 和 create 合二为一。
            case 1 =>
                animator.cancel()
            case 2 =>
                animator.play()
            case 3 =>
                animator.pause()
            case 4 =>
                animator.stop()
            case _ => ()
        }
    }
}


public class LottieAnimator {

    var frameRate: Float64 = 0.0
    var _frameRate: Bool = false

    //需要引入 @ohos.animator 的 AnimatorResult
    var _animator: ?AnimatorResult = None

    // Binding with C code, the object pointer returned by C code.
    public var ptr: Int64 = 0


    public init() {
        unsafe {
            ptr = cj_LottieAnimator_createLottieAnimator()
            cj_LottieAnimator_handleAnimator(ptr, handleAnimator)
            cj_LottieAnimator_setAnimatorFrameRate(ptr, setAnimatorFrameRate)
        }
        ANIMATOR_LOCK.lock()
        try {
            // 下标赋值语义为「存在则更新、不存在则新增」（评审 #6），
            // 与原先 contains + add/[] 两分支等价，且无 check-then-act 窗口
            controllerMap[ptr] = this
        } finally {
            ANIMATOR_LOCK.unlock()
        }

        if (let Some(v) <- this._animator) {
            return
        }

        let options: AnimatorOptions = AnimatorOptions(
            duration: 20000,
            easing: "linear",
            delay: 0,
            fill: AnimatorFill.Forwards, //"forwards",
            direction: AnimatorDirection.Normal, //"normal",
            iterations: -1,
            begin: 0.0,
            end: 1.0
        )

        let backAnimator: AnimatorResult = AnimatorResult(options)

        backAnimator.onFrame = {
            value: Float64  =>
                resume()
        }
        let callBackGet = backAnimator.onFrame
        callBackGet(666.0)

        this._animator = backAnimator
    }

    func play(): Unit {
        if (let Some(v) <- this._animator) {
            v.play()
        }
    }

    func pause(): Unit {
        if (let Some(v) <- this._animator) {
            v.pause()
        }
    }

    func stop(): Unit {
        if (let Some(v) <- this._animator) {
            v.finish()
        }
    }

    func cancel(): Unit {
        if (let Some(v) <- this._animator) {
            v.cancel()
        }
    }

    func reset(options: AnimatorOptions): Unit {
        if (let Some(v) <- this._animator) {
            v.reset(options)
        }
    }

    func setFrameRate(frameRatesNew: Float64) {
        var frameRates: Float64 = frameRatesNew
        if (frameRates <= 0.0 || frameRates > 120.0) {
            frameRates = 30.0
        }
        frameRate = frameRates

        if (frameRate > 0.0 && frameRate <= 120.0) {
            var expectedFrameRate = ExpectedFrameRateRange(
                min: 1,
                max: 120,
                expected: Int32(frameRate)
            )

            if (let Some(v) <- this._animator) {
                v.setExpectedFrameRateRange(expectedFrameRate)
            }
        }
    }


    /**
     * 帧回调函数，改成调用 c 代码中的 Animator::OnCallBack。
     * 底层调用的是 Animator.FunctionCallBack 成员变量
     * Animator.FunctionCallBack 是在 LottieHandler::SetAnimatorCallBack 函数中赋值的
     * 最底层调用的是 LottieXcomponentNode::RenderAndAdvanceFrame 函数
     */
    func resume(): Unit {
        unsafe {
            cj_LottieAnimator_onFrame(ptr)
        }
    }
}
