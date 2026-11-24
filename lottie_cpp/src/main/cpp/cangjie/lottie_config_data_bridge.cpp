/*
 * Copyright (c) Huawei Technologies Co., Ltd. 2025-2025. All rights reserved.
 */

#include "lottie_config_data_bridge.h"
#include "common/common.h"
#include "common/number_constant.h"
#include "dataManager/lottie_config_data.h"
#include "common/lottile_utils.h"

namespace LottieTurbo {

static const size_t SEGMENT_SIZE = 2;
static const size_t IMGASSET_SIZE = 2;

namespace {
// FFI CString 判非空：既可能为 NULL（仓颉侧未设置），也可能是空串，
// 统一收敛为一处判断，避免 4 处重复的 null + strcmp 组合（评审 #15）
inline bool HasContent(const char *s)
{
    return s != nullptr && s[0] != '\0';
}
} // namespace


LottieConfigBridge::LottieConfigBridge(LottieDataConfig config)
{
    Parse(config);

    auto safeFunc = [](void *data) {
        auto trigger = (LottieHandler::TriggerData *)data;
        if (trigger != nullptr) {
            trigger->func();
            delete trigger;
            trigger = nullptr;
        }
    };
    safeFunc_ = safeFunc;

    if (listener_ != nullptr) {
        listener_->TriggerEvent(LottieEventType::ON_CONFIG_READY);
    }
}

bool LottieConfigBridge::Parse(LottieDataConfig config)
{
    //处理 loop 字段
    /**
     * 动画播放结束后, 是否循环播放。默认值 -1, 值为 -1 时代表无限循环播放, 值 >=1 时为设置重复播放的次数
     * 定为 Int64 数据类型，< 0 表示无限循环播放；= 0 表示 不循环播放；> 0 为设置重复播放的次数。
     */
    long long loop;
    if (config.loop < 0) {
        this->loop_ = true;
    } else if (config.loop == 0) {
        this->loop_ = false;
    } else {//(config.loop > 0
        this->loop_ = (int)config.loop;
    }

    //处理 autoplay 字段
    this->autoplay_ = config.autoplay;

    //处理 animationData/path 字段
    // CString 指针可能为 NULL（仓颉侧未设置的字段），strcmp 前必须判空
    if (HasContent(config.animationData)) {
        // FFI 边界先行限长（评审 info）：超长 animationData 在 std::string 隐式拷贝
        //（构造即分配整块内存）之前用 strnlen 拦截，与 InitFromJson 的
        // MAX_JSON_SIZE_BYTES 校验形成双层防线，消除调用点处的内存峰值
        if (strnlen(config.animationData, MAX_JSON_SIZE_BYTES + 1) > MAX_JSON_SIZE_BYTES) {
            DRAWING_LOGE("LottieConfigBridge::Parse: animationData exceeds MAX_JSON_SIZE_BYTES, skip.");
        } else {
            this->animationData_ = config.animationData;
        }
    } else if (HasContent(config.path)) {
        this->path_ = config.path;
    }

    //处理 initialSegment 字段
    if (config.initialSegment[0] != config.initialSegment[1]) {
        this->initialSegment_.initFrame = config.initialSegment[0];
        this->initialSegment_.endFrame = config.initialSegment[1];
    }

    //处理 lottieId 字段
    // 注：原先为 config.lottieId != "" 的指针比较（恒为真），已改为字符串比较
    if (HasContent(config.lottieId)) {
        this->lottieId_ = config.lottieId;
    }

    //处理 contentMode 字段
    if (HasContent(config.contentMode)) {
        this->contentMode_ = config.contentMode;
    }

    //处理 frameRate 字段--设置 animator 的刷帧率，范围 1 ~ 120
    if (config.frameRate >= 1 && config.frameRate <= 120) {
        this->frameRate_ = config.frameRate;
    }

    //处理 setImageAssetDelegate 字段
    // FFI 边界长度上限（MAX_FFI_ARRAY_LENGTH，与 lottie_controller_bridge.cpp
    // UpdateLottieConfig/PlaySegments 共享同源常量，评审 info）：
    // 错误/恶意长度会驱动 config.setImageAssetDelegate[index] 越界读取（评审 #11）；
    // 超限时仅跳过资源替换配置，其余字段继续正常解析
    if (config.setImageAssetDelegateSize > 0 && config.setImageAssetDelegate != nullptr &&
        config.setImageAssetDelegateSize <= MAX_FFI_ARRAY_LENGTH) {
        std::vector<ImageAssetDelegate> imgAssets = std::vector<ImageAssetDelegate>();
        // 循环变量与 size 同为宽类型，避免窄化比较口径不一致（评审 info）
        long long skippedEntries = 0;
        for (long long index = 0; index < config.setImageAssetDelegateSize; index++) {
            auto rst = config.setImageAssetDelegate[index];
            // FFI 字符串限长（评审 warning，与 UpdateLottieConfig 同口径）：
            // refId/fileName 隐式构造 std::string 依赖 strlen，未终止/超长指针
            // 会越界读取；fileName 可能是 data:base64 图片或长 URL，
            // 按图片数据上限单独校验（评审 #16）
            if (!validFFIString(rst.refId) || !validFFIImageString(rst.fileName)) {
                skippedEntries++;
                continue;
            }
            // refId 与 fileName 均为空串的条目属无效数据（评审 #17）：
            // validFFIString 允许空串通过，故此处以首字符判空；
            // 原 nullptr 判断已被上一条检查拦截、不可达
            if (rst.refId[0] == '\0' && rst.fileName[0] == '\0') {
                skippedEntries++;
                continue;
            }
            ImageAssetDelegate iad = ImageAssetDelegate();
            iad.refId = rst.refId;
            iad.fileName = rst.fileName;
            imgAssets.emplace_back(iad);  // 更高效的方式
        }
        if (skippedEntries > 0) {
            DRAWING_LOGE("LottieConfigDataBridge: skip invalid image asset entries: %{public}lld/%{public}lld",
                         skippedEntries, static_cast<long long>(config.setImageAssetDelegateSize));
        }
        this->imgAssets_ = std::make_shared<std::vector<ImageAssetDelegate>>(imgAssets);
    } else if (config.setImageAssetDelegateSize != 0) {
        // 配置被丢弃时留痕（空指针/超限，含负值等全部非法取值，评审 info），
        // 便于发现仓颉侧传参错误或恶意长度
        DRAWING_LOGE("LottieConfigDataBridge: skip setImageAssetDelegate, size: %{public}lld, limit: %{public}lld",
                     static_cast<long long>(config.setImageAssetDelegateSize),
                     static_cast<long long>(MAX_FFI_ARRAY_LENGTH));
    }

    //处理 useCache 字段
    this->useCache_ = config.useCache;

    //处理 density 字段
    DENSITY_DPI = config.density;

    //处理 resManager 字段 -- 
    //cj 的 ResourceManager 对象传不到 c代码层，改成在 cj 直接处理资源，转为 json 字符串或者 Byte 数组？？？

    //TODO:lipei----------------[225925]--------------------
    //处理 density 字段
    //bgColor_ = config.bgColor;
    
    //处理 listener 字段
    if (listener_ == nullptr) {
        listener_ = std::make_unique<LottieListener>();
    }
    listener_->InitListenerCallback(config.listener);
    

    /**
     * cangjie 端利用 @ohos.animator 和 c 交互，c 端 Animator 对象的指针值。
     */
    this->animator = config.animator;
    
    return true;
}

std::unique_ptr<LottieListener> &LottieConfigBridge::GetLottieListener()
{
    return listener_;
}

std::function<void(void *)> LottieConfigBridge::GetSafeFunction()
{
    return safeFunc_;
}

void LottieConfigBridge::SetSafeFunction(std::function<void(void *)> safeFunc)
{
    safeFunc_ = safeFunc;
}

}
