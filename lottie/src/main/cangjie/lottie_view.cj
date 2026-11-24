package lottie

import std.time.*

import ohos.display.*

internal import kit.UIKit.*
import ohos.state_macro_manage.*


@Component
public class LottieView {

    /* LottieView 配置项结构体 */
    var config: AnimationConfig
    /* 单个动画控制实例 */
    var controller: LottieController

    func build() {
        Column() {
            XComponent(id: this.controller.lottieId, `type`: XComponentType.TEXTURE, controller: controller)
                .width(100.percent)
                .height(100.percent)
        }.width(100.percent).height(100.percent)
    }

    protected func aboutToAppear(): Unit {
        if (this.config.runOnce) {
            return
        }
        this.config.runOnce = true
        var lottieId: String = this.config.lottieId
        if (lottieId == "") {
            /*
             * arkts 是 getUniqueId() 获取自定义组件的 uniqueId。rlottie 参考 libpag 是 c 侧 UniqueID::Next() 获取 UniqueID 拼接字符串。
             */
            lottieId = getUniqueId()
        }

        this.controller.lottieId = lottieId
        this.config.lottieId = lottieId

        let displayInfo: Display = getDefaultDisplaySync();
        // var 绑定：struct 为值语义，构造后注入 animator 需要可变实例（let 绑定不允许修改任何成员）
        var animationConfig: AnimationConfig = AnimationConfig(
            lottieId: lottieId,
            path: this.config.path,
            radius: this.config.radius,
            animationData: this.config.animationData,
            loop: this.config.loop,
            autoplay: this.config.autoplay,
            initialSegment: this.config.initialSegment,
            contentMode: this.config.contentMode,
            frameRate: this.config.frameRate,
            useCache: this.config.useCache,
            autoSkip: this.config.autoSkip,
            controller: this.controller,
            listener: this.config.listener,
            density: Float64(displayInfo.densityDPI),
            setImageAssetDelegate: this.config.setImageAssetDelegate
        )
        // 内部字段：由视图注入原生 animator 指针（不作为公共构造参数，防止外部注入任意指针值）
        animationConfig.animator = this.controller.getAnimatorPtr()
        this.config = animationConfig

        createNativeRoot(
            lottieId,
            animationConfig
        )

        if (this.config.autoSkip && this.config.visible) {
            //TODO:lipei-----------------------------------[未实现]-----------------------------------------------
            lottieSetVisible(this.config.lottieId, true);
        } else if (this.config.autoSkip && !this.config.visible) {
            //TODO:lipei-----------------------------------[未实现]-----------------------------------------------
            lottieSetVisible(this.config.lottieId, false);
        }
    }

    protected func aboutToDisappear(): Unit {
        this.controller.destroy()
    }

}
