/*
 * Copyright (c) Huawei Technologies Co., Ltd. 2025-2025. All rights reserved.
 */

#include "lottie_controller_bridge.h"

#include "cangjie/lottie_controller_bridge.h"
#include "cangjie/lottie_utils.h"
#include "common/number_constant.h"
#include "lottie_listener.h"
#include "node/lottie_manager.h"
#include "task_pool/task_pool.h"
#include <cstdint>
#include <cmath>
#include <map>


#include "hilog/log.h"

namespace LottieTurbo {
extern "C" { // cangjie [LottieController] ffi

//------------------------------------------------------------------------------------------

static const std::unordered_map<std::string, LottieEventType> listenerEventMap = {
    {"drawFrame", LottieEventType::ON_DRAW_FRAME},       {"enterFrame", LottieEventType::ON_ENTER_FRAME},
    {"loopComplete", LottieEventType::ON_LOOP_COMPLETE}, {"complete", LottieEventType::ON_COMPLETE},
    {"segmentStart", LottieEventType::ON_SEGMENT_START}, {"destroy", LottieEventType::ON_DESTROY},
    {"config_ready", LottieEventType::ON_CONFIG_READY},  {"data_ready", LottieEventType::ON_DATA_READY},
    {"DOMLoaded", LottieEventType::ON_DOM_LOADED},       {"error", LottieEventType::ON_ERROR},
    {"data_failed", LottieEventType::ON_DATA_FAILED},    {"loaded_images", LottieEventType::ON_LOADED_IMAGES}};

static const size_t EVENT_LISTENER_ARGC = 2;
static const size_t PLAY_SEGMENT_ARGC = 2;
static const size_t SEGMENT_SIZE = 2;
static const size_t GO_TO_ARGS_ONE_OPTIONAL = 2;
static const size_t GO_TO_ARGS_TWO_OPTIONAL = 3;

// 统一入口防护（对齐上游模式）：handler 不存在或已标记销毁（isDestroy_）时返回 nullptr，
// 各入口沿用自身已有的判空分支拒绝操作，防止销毁窗口期的控制调用。
// 注：本防护为尽力而为（check-then-use，评审 #13）——返回的 shared_ptr 保住 handler 存活，
// 完全消除销毁与控制的竞态需要所有权重构（F5，暂缓）
static std::shared_ptr<LottieHandler> GetValidLottieHandler(const std::string &lottieId)
{
    auto handler = LottieManager::GetInstance().GetHandleById(lottieId);
    if (handler == nullptr || handler->isDestroy_) {
        return nullptr;
    }
    return handler;
}

void LottieControllerBridge::HandleLottieBaseAction(LottieBaseAction action)
{
    //std::lock_guard lock_guard(locker);
    auto lottieHandler = GetValidLottieHandler(this->lottieId_);
    if (lottieHandler == nullptr) {
        DRAWING_LOGE("LottieControllerBridge::HandleLottieBaseAction lottieId(%{public}s): "
                     "Failed to get LottieHandler",
                     this->lottieId_.c_str());
        return;
    }

    switch (action) {
        case LottieBaseAction::PLAY :
            DRAWING_LOGD("LottieControllerBridge::Play() called, id: %{public}s", this->lottieId_.c_str());
            lottieHandler->Play();
            break;
        case LottieBaseAction::PAUSE :
            DRAWING_LOGD("LottieControllerBridge::Pause() called, id: %{public}s", this->lottieId_.c_str());
            lottieHandler->Pause();
            break;
        case LottieBaseAction::STOP :
            DRAWING_LOGD("LottieControllerBridge::Stop() called, id: %{public}s", this->lottieId_.c_str());
            lottieHandler->Stop();
            break;
        case LottieBaseAction::TOGGLE_PAUSE :
            DRAWING_LOGD("LottieControllerBridge::TogglePause() called, id: %{public}s", this->lottieId_.c_str());
            lottieHandler->TogglePause();
            break;
        default :
            DRAWING_LOGE("LottieControllerBridge::HandleLottieBaseAction lottieId(%{public}s): "
                         "Invalid action requested in LottieControllerBridge::HandleLottieAction()",
                         this->lottieId_.c_str());
            return;
    }

    return;
}

void LottieControllerBridge::Play()
{
    //std::lock_guard lock_guard(locker);
    return LottieControllerBridge::HandleLottieBaseAction(LottieBaseAction::PLAY);
}

void LottieControllerBridge::Pause()
{
    //std::lock_guard lock_guard(locker);
    return LottieControllerBridge::HandleLottieBaseAction(LottieBaseAction::PAUSE);
}

void LottieControllerBridge::Stop()
{
    //std::lock_guard lock_guard(locker);
    return LottieControllerBridge::HandleLottieBaseAction(LottieBaseAction::STOP);
}

void LottieControllerBridge::TogglePause()
{
    //std::lock_guard lock_guard(locker);
    return LottieControllerBridge::HandleLottieBaseAction(LottieBaseAction::TOGGLE_PAUSE);
}

void LottieControllerBridge::Destroy()
{
    //std::lock_guard lock_guard(locker);
    auto handler = LottieManager::GetInstance().GetHandleById(this->lottieId_);
    if (handler == nullptr || handler->isDestroy_) {
        return;
    }
    handler->isDestroy_ = true;
    TaskPoolLocal::GetInstance().PushTask(
        [](std::string id) {
            auto handler = LottieManager::GetInstance().GetHandleById(id);
            if (handler == nullptr) {
                return;
            }
            auto func = [](std::string id) { LottieManager::GetInstance().DisposeLottieNode(id); };
            // 异常安全：make_unique 持有，bind 抛 bad_alloc 时自动释放（对齐 lottie_manager.h 模式）
            if (!handler->safeFunc_) {
                // safeFunc_ 为空时直接本地销毁兜底，避免 std::bad_function_call 穿透 FFI 边界
                //（口径对齐 init.cpp HandleDisposeLottieNode：DisposeLottieNode 内部有互斥保护，线程安全）
                func(id);
                return;
            }
            auto trigger = std::make_unique<LottieHandler::TriggerData>();
            trigger->func = std::bind(func, id);
            handler->safeFunc_(trigger.release());
        },
        this->lottieId_);
    return;
}

void LottieControllerBridge::GoToAndStop(double value, bool isFrameNew)
{
    //std::lock_guard lock_guard(locker);
    auto lottieHandler = GetValidLottieHandler(this->lottieId_);
    DRAWING_LOGD("LottieControllerBridge::GoToAndStop() called, id: %{public}s", this->lottieId_.c_str());
    if (lottieHandler == nullptr) {
        return;
    }
    std::optional<bool> isFrame = isFrameNew;
    // GoToAndStop 返回校验结果（[[nodiscard]]，评审 info）：失败时留痕，
    // 非法帧值被静默丢弃将导致「设置了帧但画面未定位」无从排查
    if (!lottieHandler->GoToAndStop(value, isFrame)) {
        DRAWING_LOGE("LottieControllerBridge::GoToAndStop: invalid frame value: %{public}f (isFrame: %{public}d), "
                     "id: %{public}s",
                     value, isFrameNew ? 1 : 0, this->lottieId_.c_str());
    }

    return;
}

void LottieControllerBridge::GoToAndPlay(double value, bool isFrameNew)
{
    //std::lock_guard lock_guard(locker);
    auto lottieHandler = GetValidLottieHandler(this->lottieId_);
    DRAWING_LOGD("LottieControllerBridge::GoToAndPlay() called, id: %{public}s", this->lottieId_.c_str());
    if (lottieHandler == nullptr) {
        return;
    }
    std::optional<bool> isFrame = isFrameNew;
    lottieHandler->GoToAndPlay(value, isFrame);

    return;
}

void LottieControllerBridge::SetSegment(double start, double end)
{
    //std::lock_guard lock_guard(locker);
    // 拒绝 NaN/Inf 帧值：与 GoToAndStop/PlaySegments 的入口校验保持一致，
    // 避免非法帧值经 segments_ 进入渲染链
    if (!std::isfinite(start) || !std::isfinite(end)) {
        DRAWING_LOGE("LottieControllerBridge::SetSegment: invalid segment frame value.");
        return;
    }
    // double→float 收窄复核（评审 warning）：|value| > FLT_MAX（约 3.4e38）时 double
    // 校验通过但 float 结果为 ±inf，非法帧值仍会进入渲染链，故转换后必须二次校验
    const float initFrameF = static_cast<float>(start);
    const float endFrameF = static_cast<float>(end);
    if (!std::isfinite(initFrameF) || !std::isfinite(endFrameF)) {
        DRAWING_LOGE("LottieControllerBridge::SetSegment: segment frame value out of float range.");
        return;
    }

    auto lottieHandler = GetValidLottieHandler(this->lottieId_);
    DRAWING_LOGD("LottieControllerBridge::SetSegment() called, id: %{public}s", this->lottieId_.c_str());
    if (lottieHandler != nullptr) {
        lottieHandler->SetSegments({initFrameF, endFrameF});
    }
    return;
}

void LottieControllerBridge::PlaySegments(AnimationSegment segmentsNew[], int arrayLength, bool forceFlag, bool hasForceFlag)
{
    //std::lock_guard lock_guard(locker);
    // FFI 边界不信任外部数量值：限制单次段数上限，防止恶意/错误长度驱动越界读取
    if (segmentsNew == nullptr || arrayLength <= 0 || arrayLength > MAX_FFI_ARRAY_LENGTH) {
        // 防止空指针数组被越界读取
        DRAWING_LOGE("LottieControllerBridge::PlaySegments: invalid segments array or length.");
        return;
    }
    std::vector<AnimationSegment> segments;
    // 口径说明（评审 info）：segments 是有序播放数据，任一条目非法即整批拒绝
    //（all-or-nothing）——与 UpdateLottieConfig 对独立资源条目「跳过+计数」的口径不同：
    // 段数据部分接受会静默改变播放结构（跳段播放），调用方可预期性优先，差异为有意设计
    for (int i = 0; i < arrayLength; i++) {
        auto segment = segmentsNew[i];
        // 拒绝 NaN/Inf 帧值，防止非法帧值进入 segments_ 后向渲染链传播（对齐 GoToAndStop 的 isfinite 防护）
        if (!std::isfinite(segment.initFrame) || !std::isfinite(segment.endFrame)) {
            DRAWING_LOGE("LottieControllerBridge::PlaySegments: invalid segment frame at index %{public}d: "
                         "initFrame: %{public}f, endFrame: %{public}f, id: %{public}s",
                         i, segment.initFrame, segment.endFrame, this->lottieId_.c_str());
            return;
        }
        // double→float 收窄复核（评审 warning，与 SetSegment 同口径）：防止 |value| > FLT_MAX
        // 的帧值经转换变为 ±inf 进入渲染链
        const float initFrameF = static_cast<float>(segment.initFrame);
        const float endFrameF = static_cast<float>(segment.endFrame);
        if (!std::isfinite(initFrameF) || !std::isfinite(endFrameF)) {
            DRAWING_LOGE("LottieControllerBridge::PlaySegments: segment frame out of float range at index "
                         "%{public}d, id: %{public}s", i, this->lottieId_.c_str());
            return;
        }
        segments.push_back({.initFrame = initFrameF, .endFrame = endFrameF});
    }

    if (!segments.empty()) {
        auto lottieHandler = GetValidLottieHandler(this->lottieId_);
        DRAWING_LOGD("LottieControllerBridge::SetSegment() called, id: %{public}s", this->lottieId_.c_str());
        if (lottieHandler != nullptr) {
            if (hasForceFlag) {
                lottieHandler->SetForceFlag(forceFlag);
            }
            lottieHandler->SetSegments(std::move(segments));
            lottieHandler->Play();
        }
    }

    return;
}

void LottieControllerBridge::ResetSegments(bool forceFlag)
{
    //std::lock_guard lock_guard(locker);
    auto lottieHandler = GetValidLottieHandler(this->lottieId_);
    DRAWING_LOGD("LottieControllerBridge::ResetSegments() called, id: %{public}s", this->lottieId_.c_str());
    if (lottieHandler != nullptr) {
        lottieHandler->ResetSegments(forceFlag);
    }
    return;
}

void LottieControllerBridge::SetSpeed(double speed)
{
    //std::lock_guard lock_guard(locker);
    // 拒绝 NaN/Inf 播放速度，避免速度值污染帧推进计算。
    // 极端有限值（如 1e300）的量级钳制由下游 LottieHandler::SetSpeed 统一执行
    //（引用 number_constant.h 的 MAX_SPEED_LIMIT，见 lottie_handler.cpp），
    // 入口与下游同源常量、单点拒绝，避免两处独立判断口径漂移（评审 warning）
    if (!std::isfinite(speed)) {
        DRAWING_LOGE("LottieControllerBridge::SetSpeed: invalid speed value.");
        return;
    }
    auto lottieHandler = GetValidLottieHandler(this->lottieId_);
    DRAWING_LOGD("LottieControllerBridge::SetSpeed() called, id: %{public}s", this->lottieId_.c_str());
    if (lottieHandler != nullptr) {
        lottieHandler->SetSpeed(speed);
    }
    return;
}

void LottieControllerBridge::SetDirection(int direction)
{
    //std::lock_guard lock_guard(locker);
    auto lottieHandler = GetValidLottieHandler(this->lottieId_);
    DRAWING_LOGD("LottieControllerBridge::SetDirection() called, id: %{public}s", this->lottieId_.c_str());
    if (lottieHandler != nullptr) {
        lottieHandler->SetDirection(direction);
    }
    return;
}

bool LottieControllerBridge::SetSubframe(bool isSubframeEnabled)
{
    //std::lock_guard lock_guard(locker);
    auto lottieHandler = GetValidLottieHandler(this->lottieId_);
    if (lottieHandler != nullptr) {
        lottieHandler->SetIsSubframeEnabled(isSubframeEnabled);
        DRAWING_LOGD("SetSubframe %{public}d", isSubframeEnabled);
    } else {
        return false;
    }
    return true;
}

void LottieControllerBridge::TriggerEvent(char *name)
{
    //std::lock_guard lock_guard(locker);
    // FFI 字符串限长：find 的隐式 std::string 构造依赖 strlen，
    // 未终止/超长指针会越界读取，入口先做 strnlen 校验（评审 warning）
    if (!validFFIString(name)) {
        DRAWING_LOGE("LottieControllerBridge::TriggerEvent: invalid event name, id: %{public}s",
                     this->lottieId_.c_str());
        return;
    }
    auto lottieHandler = GetValidLottieHandler(this->lottieId_);
    auto eventName = std::string(name, strnlen(name, MAX_FFI_STRING_LENGTH));
    auto it = listenerEventMap.find(eventName);
    if (it == listenerEventMap.end()) {
        return;
    }
    if (lottieHandler != nullptr && lottieHandler->lottieListener_ != nullptr) {
        lottieHandler->lottieListener_->TriggerEvent(it->second);
    }
    return;
}

void LottieControllerBridge::AddEventListener(char *eventName, CallbackFunc callback)
{
    //std::lock_guard lock_guard(locker);
    // FFI 字符串限长校验（同 TriggerEvent，评审 warning）
    if (!validFFIString(eventName)) {
        return;
    }
    // FFI 回调入参判空（评审 warning，与 RemoveEventListener 的防护口径对齐）：
    // 空回调被 RegisterCallback 存入 funcMap_ 后，TriggerEvent 派发阶段调用空
    // std::function 将抛 bad_function_call 穿透事件派发链
    if (callback == nullptr) {
        DRAWING_LOGE("LottieControllerBridge::AddEventListener: null callback, id: %{public}s",
                     this->lottieId_.c_str());
        return;
    }
    auto lottieHandler = GetValidLottieHandler(this->lottieId_);
    DRAWING_LOGD("LottieControllerBridge::AddEventListener() called, id: %{public}s", this->lottieId_.c_str());
    if (lottieHandler != nullptr && lottieHandler->lottieListener_ != nullptr) {
        auto it = listenerEventMap.find(eventName);
        if (it == listenerEventMap.end()) {
            return;
        }
        lottieHandler->lottieListener_->RegisterCallback(callback, it->second);
    } else {
        // 监听器未就绪时留痕（评审 info）：否则「事件监听不生效」类问题线上无从定位
        DRAWING_LOGE("LottieControllerBridge::AddEventListener: listener not ready, id: %{public}s",
                     this->lottieId_.c_str());
    }
    return;
}

void LottieControllerBridge::RemoveEventListener(char *eventName, CallbackFunc callback, bool hasCallbackFunc)
{
    //std::lock_guard lock_guard(locker);
    // FFI 字符串限长校验（同 TriggerEvent，评审 warning）
    if (!validFFIString(eventName)) {
        return;
    }
    auto lottieHandler = GetValidLottieHandler(this->lottieId_);
    //DRAWING_LOGD("LottieControllerBridge::RemoveEventListener() called, id: %{public}s", this->lottieId_.c_str());
    if (lottieHandler != nullptr && lottieHandler->lottieListener_ != nullptr) {
        auto it = listenerEventMap.find(eventName);
        if (it == listenerEventMap.end()) {
            return;
        }
        lottieHandler->lottieListener_->UnRegisterCallback(it->second);
        // 如果没有回调，直接返回
        if (!hasCallbackFunc) {
            return;
        }
        //是要调用一下传入的函数么？？？
        if (callback != nullptr) {
            callback();
        }
    } else {
        // 监听器未就绪时留痕（评审 info，与 AddEventListener 同口径）
        DRAWING_LOGE("LottieControllerBridge::RemoveEventListener: listener not ready, id: %{public}s",
                     this->lottieId_.c_str());
    }
    return;
}

void LottieControllerBridge::ChangeColor(char *layer, double *startColor, int startColorLen, double *endColor, int endColorLen)
{
    //std::lock_guard lock_guard(locker);
    // FFI 字符串限长校验（layer 用于图层查找，同口径防无界 strlen，评审 warning）
    if (!validFFIString(layer)) {
        return;
    }
    if ((startColorLen > 0 && startColor == nullptr) || (endColorLen > 0 && endColor == nullptr)) {
        // 长度与指针不匹配，防止越界读取
        DRAWING_LOGE("ChangeColor: color ptr null, startColorLen: %{public}d, endColorLen: %{public}d",
                     startColorLen, endColorLen);
        return;
    }
    // FFI 边界长度上限（MAX_FFI_ARRAY_LENGTH，与 PlaySegments/UpdateLottieConfig 共享同源常量）：
    // 超长 len 会驱动 startColor[i]/endColor[i] 越界读取（评审 #12）；
    // 负长度一并显式拒绝：当前 int 循环下虽为无害 no-op，仍与 PlaySegments 的 <=0
    // 口径对齐，防止下游以无符号方式使用长度时出现越界读取（评审 warning）
    if (startColorLen < 0 || endColorLen < 0 || startColorLen > MAX_FFI_ARRAY_LENGTH ||
        endColorLen > MAX_FFI_ARRAY_LENGTH) {
        DRAWING_LOGE("ChangeColor: invalid color len, startColorLen: %{public}d, endColorLen: %{public}d",
                     startColorLen, endColorLen);
        return;
    }
    auto lottieHandler = GetValidLottieHandler(this->lottieId_);
    if (lottieHandler == nullptr) {
        return;
    }
    auto layerName = layer;

    if (endColorLen == 0) {
        auto length = startColorLen;
        std::vector<float> color;
        for (int i = 0; i < length; i++) {
            auto num = startColor[i];
            color.push_back(num);
        }
        lottieHandler->ChangeColor(layerName, color);
    } else if (endColorLen > 0) {
        auto startLenth = startColorLen;
        auto endLenth = endColorLen;
        std::vector<float> startColor;
        std::vector<float> endColor;
        for (int i = NUM_0; i < startLenth; i++) {
            auto num = startColor[i];
            startColor.push_back(num);
        }
        for (int i = NUM_0; i < endLenth; i++) {
            auto num = endColor[i];
            endColor.push_back(num);
        }
        lottieHandler->ChangeColor(layerName, startColor, endColor);
    }
    return;
}


void LottieControllerBridge::UpdateLottieConfig(LottieDataConfig config,
                                                std::shared_ptr<LottieConfigBridge>& configData,
                                                std::shared_ptr<LottieHandler>& lottieHandler)
{
    //std::lock_guard lock_guard(locker);
    //处理 resManager 字段 -- 
    //cj 的 ResourceManager 对象传不到 c代码层，改成在 cj 直接处理资源，转为 json 字符串或者 Byte 数组？？？

    //处理 loop 字段
    /**
     * 动画播放结束后, 是否循环播放。默认值 -1, 值为 -1 时代表无限循环播放, 值 >=1 时为设置重复播放的次数
     * 定为 Int64 数据类型，< 0 表示无限循环播放；= 0 表示 不循环播放；> 0 为设置重复播放的次数。
     */
    std::variant<bool, int> loop{false};

    if (config.loop < 0) {
        loop = true;
    } else if (config.loop == 0) {
        loop = false;
    } else {//(config.loop > 0
        loop = (int)config.loop;
    }
    lottieHandler->GetLottieConfig()->SetLoop(loop);


    bool autoplay = config.autoplay;
    lottieHandler->GetLottieConfig()->SetAutoplay(autoplay);

    std::string path = config.path;
    //暂时不做 path 字段兼容 Resource 类型。

    if (!path.empty()) {
        lottieHandler->GetLottieConfig()->SetPath(path);
    }

    AnimationSegment initialSegment;

    if (config.initialSegment[0] != config.initialSegment[1]) {
        initialSegment.initFrame = config.initialSegment[0];
        initialSegment.endFrame = config.initialSegment[1];
        lottieHandler->GetLottieConfig()->SetInitialSegment(initialSegment);
    }


    std::string contentMode = config.contentMode;
    if (!contentMode.empty()) {
        lottieHandler->GetLottieConfig()->SetContentMode(contentMode);
    }

    double frameRate = config.frameRate;
    constexpr int maxFrameRate = 120;
    if (frameRate > 0 && frameRate <= maxFrameRate) {
        lottieHandler->SetFrameRate(frameRate);
    }

    // FFI 边界先行限长（评审 info）：animationData 是 char* 入参，超长数据在
    // std::string 隐式拷贝（构造即分配整块内存）之前用 strnlen 拦截，
    // 与 InitFromJson 的 MAX_JSON_SIZE_BYTES 校验形成双层防线，消除调用点处的内存峰值
    const size_t animationDataLen =
        config.animationData == nullptr ? 0 : strnlen(config.animationData, MAX_JSON_SIZE_BYTES + 1);
    if (animationDataLen > MAX_JSON_SIZE_BYTES) {
        DRAWING_LOGE("UpdateLottieConfig: animationData exceeds MAX_JSON_SIZE_BYTES, skip, id: %{public}s",
                     this->lottieId_.c_str());
    } else {
        std::string animationData(config.animationData == nullptr ? "" : config.animationData, animationDataLen);
        if (!animationData.empty() ||
            animationData.length() != lottieHandler->GetLottieConfig()->GetAnimationData().length()) {
            lottieHandler->GetLottieConfig()->SetAnimationData(animationData);
        }
    }

    auto &imgAssets = const_cast<ImageAssetDelegateType &>(lottieHandler->
                      GetLottieConfig()->GetImageAssetDelegate());
    imgAssets->clear();

    // FFI 边界不信任外部数量值：限制资源替换条目上限（MAX_FFI_ARRAY_LENGTH，
    // 与 PlaySegments/ChangeColor 共享同源常量，评审 info），防止恶意/错误长度驱动越界读取
    if (config.setImageAssetDelegateSize > 0 && config.setImageAssetDelegate != nullptr &&
        config.setImageAssetDelegateSize <= MAX_FFI_ARRAY_LENGTH &&
        lottieHandler->dataManager_ != nullptr) {
        // 循环变量与 size 同为宽类型，避免窄化比较口径不一致（评审 info）
        int64_t skippedEntries = 0;
        for (int64_t index = 0; index < config.setImageAssetDelegateSize; index++) {
            auto rst = config.setImageAssetDelegate[index];
            // FFI 字符串限长（评审 warning）：refId/fileName 隐式构造 std::string 依赖
            // strlen，未终止/超长指针会越界读取；fileName 可能是 data:base64 图片或长 URL，
            // 按图片数据上限单独校验（评审 #16）
            if (!validFFIString(rst.refId) || !validFFIImageString(rst.fileName)) {
                skippedEntries++;
                continue;
            }
            // refId 与 fileName 均为空串的条目属无效数据（评审 #17）：validFFIString 允许空串通过，
            // 故此处以首字符判空；原 nullptr 判断已被上一条检查拦截、不可达
            if (rst.refId[0] == '\0' && rst.fileName[0] == '\0') {
                skippedEntries++;
                continue;
            }
            ImageAssetDelegate iad = ImageAssetDelegate();
            iad.refId = rst.refId;
            iad.fileName = rst.fileName;

            imgAssets->emplace_back(iad);  // 更高效的方式
        }
        if (skippedEntries > 0) {
            DRAWING_LOGE("UpdateLottieConfig: skipped %{public}lld invalid image asset entr"
                         "y(ies) (null/oversized/empty fields).",
                         static_cast<long long>(skippedEntries));
        }

        lottieHandler->dataManager_->SetImageAssetDelegate(imgAssets);
    } else if (config.setImageAssetDelegateSize > 0) {
        // 资源替换配置被丢弃时留痕（空指针/超限/数据管理器缺失），
        // 否则线上难以定位配置未生效原因（评审 info）
        DRAWING_LOGE("UpdateLottieConfig: skip setImageAssetDelegate, size: %{public}lld, limit: %{public}lld, "
                     "ptrNull: %{public}d",
                     static_cast<long long>(config.setImageAssetDelegateSize),
                     static_cast<long long>(MAX_FFI_ARRAY_LENGTH),
                     config.setImageAssetDelegate == nullptr ? 1 : 0);
    }
}



void LottieControllerBridge::ReLoad(LottieDataConfig config)
{
    //std::lock_guard lock_guard(locker);
    auto configData = std::make_shared<LottieConfigBridge>(config);
    auto lottieHandler = GetValidLottieHandler(this->lottieId_);
    if (lottieHandler == nullptr) {
        return;
    }
    // 更新配置
    UpdateLottieConfig(config, configData, lottieHandler);

    // 执行重载任务
    TaskPoolLocal::GetInstance().PushTask(
        [](std::shared_ptr<LottieHandler> handler) {
            if (handler->isDestroy_) {
                return;
            }
            handler->Reload();
            if (handler->updateContentMode) {
                handler->updateContentMode();
            }
            if (handler->GetLottieConfig()->GetAutoplay()) {
                handler->Play();
            } else if (handler->renderAndAdvanceFrame) {
                handler->renderAndAdvanceFrame();
            }
        },
        lottieHandler);

    return;
}

void LottieControllerBridge::SetContentMode(char *contentModeNew)
{
    //std::lock_guard lock_guard(locker);
    auto lottieHandler = GetValidLottieHandler(this->lottieId_);
    if (lottieHandler == nullptr) {
        return;
    }
    std::string contentMode = contentModeNew;
    lottieHandler->GetLottieConfig()->SetContentMode(contentMode);
    if (lottieHandler->updateContentMode) {
        lottieHandler->updateContentMode();
    }
    if (lottieHandler->renderCurrentFrame) {
        lottieHandler->renderCurrentFrame();
    }
    return;
}

void LottieControllerBridge::SetFrameRate(double frameRateNew)
{
    //std::lock_guard lock_guard(locker);
    constexpr int frameRateLimits = 120;

    // 拒绝 NaN/Inf：NaN 能穿透下面所有比较，最终 static_cast<uint32_t>(NaN) 属未定义行为
    if (!std::isfinite(frameRateNew)) {
        DRAWING_LOGE("LottieControllerBridge::SetFrameRate: invalid frame rate value.");
        return;
    }
    double frameRate = frameRateNew;

    // 成员函数内 this 恒非空，原 if (this != nullptr) 包裹属冗余（评审 #20）
    auto lottieHandler = GetValidLottieHandler(this->lottieId_);
    if (lottieHandler != nullptr) {
        float maxFrameRate = lottieHandler->GetLottieFileTotalFrameRate();
        // maxFrameRate 来自解析数据（未加载/数据异常时可为 0、负数或 NaN，评审 warning）：
        // 赋给 frameRate 后 static_cast<uint32_t>(负数/NaN) 属未定义行为，
        // 0 会生成 min=max=expected=0 的非法帧率区间并以 0 帧率继续 Play（下游除零）；
        // 文件源帧率已在 Reload/InitializeAnimationParameters 钳制到 [MIN, MAX]，此处兜底
        if (!std::isfinite(maxFrameRate) || maxFrameRate <= 0) {
            DRAWING_LOGE("LottieControllerBridge::SetFrameRate: invalid file frame rate, id: %{public}s",
                         this->lottieId_.c_str());
            return;
        }
        if (frameRate == 0 || (maxFrameRate < frameRate && frameRate < frameRateLimits) ||
            (maxFrameRate < frameRateLimits && frameRate >= frameRateLimits)) {
            frameRate = maxFrameRate;
        } else if (frameRate <= 0) {
            return;
        } else if (frameRate >= frameRateLimits && maxFrameRate >= frameRateLimits) {
            frameRate = frameRateLimits;
        }
        // 与 handler 侧 MIN_FRAME_RATE_LIMIT 口径一致（评审 critical #10 的下界延伸）：
        // (0,1) 的残余帧率会使 animator 得到 {0,0,0} 非法区间、且被 LottieHandler::SetFrameRate
        // 的正下界拒绝，两侧状态不一致，统一在此拒绝
        if (frameRate < MIN_FRAME_RATE_LIMIT) {
            DRAWING_LOGE("LottieControllerBridge::SetFrameRate: frame rate below MIN_FRAME_RATE_LIMIT, "
                         "id: %{public}s",
                         this->lottieId_.c_str());
            return;
        }
        ArkUI_ExpectedFrameRateRange expectFrameRateRange = {.min = static_cast<uint32_t>(frameRate),
                                                             .max = static_cast<uint32_t>(frameRate),
                                                             .expected = static_cast<uint32_t>(frameRate)};
        lottieHandler->Pause();
        lottieHandler->SetFrameRate(frameRate);
        lottieHandler->animator_->SetFrameRateRange(expectFrameRateRange);
        lottieHandler->animator_->UpdateFrameRateRange();
        lottieHandler->Play();
    }
    return;
}


//----------------------------------------------------------------------------------------------------------------
//----------------------------------------------------------------------------------------------------------------
//----------------------------------------------------------------------------------------------------------------
// Set 和 Get 方法不应该给LottieControllerBridge设值或取值，而是从对应的C++实现类里面取


void LottieControllerBridge::SetId(char *lottieId)
{
    //std::lock_guard lock_guard(locker);
    this->lottieId_ = lottieId;
}

CJBytesArray LottieControllerBridge::GetId()
{
    //std::lock_guard lock_guard(locker);
    if (this != nullptr) {
        std::string str = this->lottieId_.c_str();
        CJBytesArray lottieId = stringToCJBytesArray(str);
        return lottieId;
    }
    return {size: 0};
}

CJBoolStruct LottieControllerBridge::GetLoaded()
{
    //std::lock_guard lock_guard(locker);
    auto lottieHandler = GetValidLottieHandler(this->lottieId_);
    if (lottieHandler != nullptr) {
        bool isLoaded = lottieHandler->GetIsLoaded();
        return {res: isLoaded, callResult: true};
    }

    return {callResult: false};
}

CJFloat64Struct LottieControllerBridge::GetFirstFrame()
{
    //std::lock_guard lock_guard(locker);
    auto lottieHandler = GetValidLottieHandler(this->lottieId_);
    if (lottieHandler != nullptr) {
        float firstFrame = lottieHandler->GetFirstFrame();
        return {res: firstFrame, callResult: true};
    }
    return {callResult: false};
}

void LottieControllerBridge::SetCurrentFrame(float currentFrame)
{
    //std::lock_guard lock_guard(locker);
    // 拒绝 NaN/Inf 帧值，避免 currentFrame_ 变为 NaN 后向渲染链传播
    if (!std::isfinite(currentFrame)) {
        DRAWING_LOGE("LottieControllerBridge::SetCurrentFrame: invalid frame value.");
        return;
    }
    auto lottieHandler = GetValidLottieHandler(this->lottieId_);
    if (lottieHandler != nullptr) {
        lottieHandler->SetCurrentFrame(currentFrame);
        //DRAWING_LOGD("SetCurrentFrame %{public}f", currentFrame);
    }

    return;
}

CJFloat64Struct LottieControllerBridge::GetCurrentFrame()
{
    //std::lock_guard lock_guard(locker);
    auto lottieHandler = GetValidLottieHandler(this->lottieId_);
    if (lottieHandler != nullptr) {
        // 目前不支持子帧插值，只考虑返回整数值
        float currentFrame = lottieHandler->GetCurrentFrame();
        return {res: currentFrame, callResult: true};
    }
    return {callResult: false};
}

void LottieControllerBridge::SetCurrentRawFrame(float currentRawFrame)
{
    //std::lock_guard lock_guard(locker);
    // 拒绝 NaN/Inf 帧值，避免 currentRawFrame_ 变为 NaN 后向渲染链传播
    if (!std::isfinite(currentRawFrame)) {
        DRAWING_LOGE("LottieControllerBridge::SetCurrentRawFrame: invalid frame value.");
        return;
    }
    auto lottieHandler = GetValidLottieHandler(this->lottieId_);
    if (lottieHandler != nullptr) {
        lottieHandler->SetCurrentFrame(currentRawFrame);
        //DRAWING_LOGD("SetCurrentRawFrame %{public}d", currentRawFrame);
    }
    return;
}

CJFloat64Struct LottieControllerBridge::GetCurrentRawFrame()
{
    //std::lock_guard lock_guard(locker);
    auto lottieHandler = GetValidLottieHandler(this->lottieId_);
    if (lottieHandler != nullptr) {
        float currentRawFrame = lottieHandler->GetCurrentRawFrame();
        return {res: currentRawFrame, callResult: true};
    }
    return {callResult: false};
}

CJFloat64Struct LottieControllerBridge::GetTotalFrames()
{
    //std::lock_guard lock_guard(locker);
    auto lottieHandler = GetValidLottieHandler(this->lottieId_);
    if (lottieHandler != nullptr) {
        float totalFrames = lottieHandler->GetTotalFrames();
        return {res: totalFrames, callResult: true};
    }
    return {callResult: false};
}

CJFloat64Struct LottieControllerBridge::GetDataFrameRate()
{
    //std::lock_guard lock_guard(locker);
    auto lottieHandler = GetValidLottieHandler(this->lottieId_);
    if (lottieHandler != nullptr) {
        double frameRate = lottieHandler->GetFrameRate();
        return {res: frameRate, callResult: true};
    }
    return {callResult: false};
}

CJFloat64Struct LottieControllerBridge::GetFrameMult()
{
    //std::lock_guard lock_guard(locker);
    constexpr float persent = 1000.0;
    auto lottieHandler = GetValidLottieHandler(this->lottieId_);
    if (lottieHandler != nullptr) {
        double frameMult = lottieHandler->GetFrameRate() / persent;
        return {res: frameMult, callResult: true};
    }
    return {callResult: false};
}

CJInt64Struct LottieControllerBridge::GetPlayCount()
{
    //std::lock_guard lock_guard(locker);
    auto lottieHandler = GetValidLottieHandler(this->lottieId_);
    if (lottieHandler != nullptr) {
        int playCount = lottieHandler->GetPlayCount();
        return {res: playCount, callResult: true};
    }
    return {callResult: false};
}

CJBoolStruct LottieControllerBridge::GetIsPaused()
{
    //std::lock_guard lock_guard(locker);
    auto lottieHandler = GetValidLottieHandler(this->lottieId_);
    if (lottieHandler != nullptr) {
        bool isPaused = lottieHandler->GetIsPaused();
        return {res: isPaused, callResult: true};
    }
    return {callResult: false};
}

CJBoolStruct LottieControllerBridge::GetAutoPlay()
{
    //std::lock_guard lock_guard(locker);
    auto lottieHandler = GetValidLottieHandler(this->lottieId_);
    if (lottieHandler != nullptr) {
        bool autoplay = lottieHandler->GetLottieConfig()->GetAutoplay();
        return {res: autoplay, callResult: true};
    }
    return {callResult: false};
}

CJInt64Struct LottieControllerBridge::GetLoop()
{
    //std::lock_guard lock_guard(locker);
    /**
     * 动画播放结束后, 是否循环播放。默认值 -1, 值为 -1 时代表无限循环播放, 值 >=1 时为设置重复播放的次数
     * 定为 Int64 数据类型，< 0 表示无限循环播放；= 0 表示 不循环播放；> 0 为设置重复播放的次数。
     */
    auto loopNum = 0;
    auto lottieHandler = GetValidLottieHandler(this->lottieId_);
    if (lottieHandler != nullptr) {
        auto loopValue = lottieHandler->GetLottieConfig()->GetLoop();
        if (std::holds_alternative<bool>(loopValue)) {
            auto flag = std::get<bool>(loopValue);
            if (flag) {
                loopNum = -1;
            }
        } else if (std::holds_alternative<int>(loopValue)) {
            loopNum = std::get<int>(loopValue);
        }
    } else {
        return {callResult: false};
    }
    return {res: loopNum, callResult: true};
}

CJFloat64Struct LottieControllerBridge::GetTimeCompleted()
{
    //std::lock_guard lock_guard(locker);
    auto lottieHandler = GetValidLottieHandler(this->lottieId_);
    if (lottieHandler != nullptr) {
        float timeCompleted = lottieHandler->GetTimeCompleted();
        return {res: timeCompleted, callResult: true};
    }
    return {callResult: false};
}

CJInt64Struct LottieControllerBridge::GetSegmentPos()
{
    //std::lock_guard lock_guard(locker);
    auto lottieHandler = GetValidLottieHandler(this->lottieId_);
    if (lottieHandler != nullptr) {
        int segmentPos = static_cast<int32_t>(lottieHandler->GetSegmentPos());
        return {res: segmentPos, callResult: true};
    }
    return {callResult: false};
}

CJBoolStruct LottieControllerBridge::GetIsSubframeEnabled()
{
    //std::lock_guard lock_guard(locker);
    auto lottieHandler = GetValidLottieHandler(this->lottieId_);
    if (lottieHandler != nullptr) {
        bool isSubframeEnabled = lottieHandler->GetIsSubframeEnabled();
        return {res: isSubframeEnabled, callResult: true};
    }
    return {callResult: false};
}

CJFloat64Struct LottieControllerBridge::GetDuration(bool inFrames)
{
    //std::lock_guard lock_guard(locker);
    auto lottieHandler = GetValidLottieHandler(this->lottieId_);
    if (lottieHandler != nullptr) {
        double duration = inFrames ? lottieHandler->GetTotalFrames()
                                  : lottieHandler->GetTotalFrames() / lottieHandler->GetLottieFileTotalFrameRate();
        return {res: duration, callResult: true};
    }
    return {callResult: false};
}

CJFloat64Struct LottieControllerBridge::GetPlaySpeed()
{
    //std::lock_guard lock_guard(locker);
    auto lottieHandler = GetValidLottieHandler(this->lottieId_);
    if (lottieHandler != nullptr) {
        double playSpeed = lottieHandler->GetPlaySpeed();
        return {res: playSpeed, callResult: true};
    }
    return {callResult: false};
}

CJInt64Struct LottieControllerBridge::GetPlayDirection()
{
    //std::lock_guard lock_guard(locker);
    auto lottieHandler = GetValidLottieHandler(this->lottieId_);
    if (lottieHandler != nullptr) {
        long long direction = static_cast<int32_t>(lottieHandler->GetDirection());
        return {res: direction, callResult: true};
    }
    //动画播放方向，1 正向播放；-1 反向播放，0 获取播放方向失败。
    return {callResult: false};
}

CJAnimationSegmentArray LottieControllerBridge::GetSegments()
{
    //std::lock_guard lock_guard(locker);
    auto lottieHandler = GetValidLottieHandler(this->lottieId_);
    if (lottieHandler == nullptr) {
        return {size: 0};
    }
    auto segments = lottieHandler->GetSegments(); //std::vector<AnimationSegment>
    int64_t len = segments.size();
    AnimationSegment *result = new AnimationSegment[len];
    for (size_t i = 0; i < len; i++) {
        auto segment = segments[i];
        AnimationSegment element = AnimationSegment();
        element.initFrame = segment.initFrame;
        element.endFrame = segment.endFrame;
        result[i] = element;
    }
    return CJAnimationSegmentArray{len, result};
}

void LottieControllerBridge::SetLottieId(std::string lottieId)
{
    //std::lock_guard lock_guard(locker);
    this->lottieId_ = lottieId;
}

};
};
