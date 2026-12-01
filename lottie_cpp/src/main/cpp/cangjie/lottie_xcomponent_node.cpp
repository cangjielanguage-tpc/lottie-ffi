/*
 * Copyright (c) Huawei Technologies Co., Ltd. 2025-2025. All rights reserved.
 */

#include "lottie_xcomponent_node.h"

#include "node/lottie_manager.h"
#include "task_pool/task_pool.h"
#include <arkui/native_interface.h>
#include "lottie_listener.h"
#include <cassert>
#include <cstdint>


namespace LottieTurbo {
extern "C" { // cangjie [LottieXcomponentNode] ffi



}


LottieXcomponentNode::LottieXcomponentNode(std::string xcomponentId, float radius)
{
    this->CreateXcomponentNode(xcomponentId, radius);
}

LottieXcomponentNode::~LottieXcomponentNode()
{
    // 先置停止标志，再主动停止 animator（幂等）：尽早掐断帧源。
    // 回调捕获的是 weak_ptr，即使仍有在途帧回调也会因 lock 失败直接返回
    status_ = 1;
    if (lottieHandler_ && lottieHandler_->animator_) {
        lottieHandler_->animator_->Stop();
    }
}

void LottieXcomponentNode::CreateXcomponentNode(std::string xcomponentId, float radius)
{
    if (xcomponentId.length() <= 0) {
        DRAWING_LOGE("LottieXcomponentNode::CreateXcomponentNode lottieId(%{public}s): Error xcomponentId NULL",
                     !lottieHandler_ ? "" : lottieHandler_->GetLottieId().c_str());
        return;
    }

    LottieManagerMap::getInstance().Add(xcomponentId);
    lottieRender_ = std::make_shared<LottieRender>();
}

void LottieXcomponentNode::SetAnimator()
{
    if (!lottieHandler_) {
        DRAWING_LOGE("LottieXcomponentNode::SetAnimator lottieId(%{public}s): Error Init params NULL",
                     !lottieHandler_ ? "" : lottieHandler_->GetLottieId().c_str());
        return;
    }
    lottieHandler_->SetAnimator();
}

void LottieXcomponentNode::SetHandler(std::shared_ptr<LottieHandler> lottieHandler)
{
    if (!lottieHandler) {
        DRAWING_LOGE("LottieXcomponentNode::SetHandle lottieId(%{public}s): Error Init params NULL",
                     !lottieHandler ? "" : lottieHandler->GetLottieId().c_str());
        return;
    }
    lottieHandler_ = lottieHandler;
}

void LottieXcomponentNode::Init()
{
    status_ = 0;
    int32_t width = 0;
    int32_t height = 0;
    if (!lottieHandler_) {
        DRAWING_LOGE("LottieXcomponentNode::Init lottieId(%{public}s): Error Init params NULL",
                     !lottieHandler_ ? "" : lottieHandler_->GetLottieId().c_str());
        return;
    }

    // 回调一律弱引用捕获自身：animator 帧回调可能在节点析构后仍被触发
    //（Stop 之后已排队/在途的帧回调不检查状态），裸 this 会解引用已释放内存
    //（cppcrash 20:39：SIGSEGV@0x30，RenderAndAdvanceFrame 读 lottieHandler_ 得 0x8）
    // weak_from_this() 生效前提是本对象已被 shared_ptr 持有（enable_shared_from_this）。
    // 实例统一由 init.cpp 的 make_shared 创建，此处断言拦截未来的 new/栈对象误用路径
    //（否则所有回调因 lock 失败静默失效、动画永不渲染，极难排查）；
    // Release 构建下 NDEBUG 使断言为空操作，仅 Debug 留痕（评审 info）
    assert(weak_from_this().lock() != nullptr);
    std::weak_ptr<LottieXcomponentNode> weakSelf = weak_from_this();
    lottieHandler_->SetRenderCallBack([weakSelf]() {
        if (auto self = weakSelf.lock()) {
            self->RenderCurrentFrame();
        }
    });
    lottieHandler_->SetAnimatorCallBack([weakSelf]() {
        if (auto self = weakSelf.lock()) {
            self->RenderAndAdvanceFrame();
        }
    });
    lottieHandler_->SetContentModeUpdateCallback([weakSelf]() {
        if (auto self = weakSelf.lock()) {
            self->OnUpdateContentMode();
        }
    });
    LottieManagerMap::getInstance().SetHandleById(lottieHandler_->GetLottieId(), lottieHandler_);
    LottieManagerMap::getInstance().GetRectById(lottieHandler_->GetLottieId(), width, height);

    if (width != 0 && height != 0) {
        lottieHandler_->SetLottieSize(width, height);
        if (lottieHandler_->updateContentMode) {
            lottieHandler_->updateContentMode();
        }
        if (lottieHandler_->GetLottieConfig()->GetAutoplay()) {
            lottieHandler_->Play();
        } else if (lottieHandler_->renderAndAdvanceFrame) {
            lottieHandler_->renderAndAdvanceFrame();
        }
    }
}

void LottieXcomponentNode::RenderCurrentFrame()
{
    if (!lottieHandler_ || !lottieHandler_->dataManager_ || !lottieHandler_->lottieListener_ ||
        lottieHandler_->dataManager_->GetPlayer() == nullptr) {
        DRAWING_LOGE("LottieXcomponentNode::RenderCurrentFrame lottieId(%{public}s): Error OnDraw params NULL",
                     !lottieHandler_ ? "" : lottieHandler_->GetLottieId().c_str());
        return;
    }
    float absoluteFrameToPlay = static_cast<float>(lottieHandler_->GetAbsoluteFrameToPlay());
    if (!lottieHandler_->GetIsSubframeEnabled()) {
        absoluteFrameToPlay = std::round(absoluteFrameToPlay);
    }
    uint32_t lottieFileTotalFrame = static_cast<uint32_t>(lottieHandler_->GetLottieFileTotalFrames());
    DRAWING_LOGD("OnDraw, absoluteFrameToPlay: %{public}f, lottieFileTotalFrame: %{public}d", absoluteFrameToPlay, lottieFileTotalFrame);
    int64_t current = lottieHandler_->currentIndex_++;
    // 绝对帧大于动画文件总帧数时不绘制
    if (absoluteFrameToPlay < lottieFileTotalFrame) {
        ScheduleRenderTask(absoluteFrameToPlay, current);
    }
}

void LottieXcomponentNode::ScheduleRenderTask(float absoluteFrameToPlay, int64_t current)
{
    auto func = [](std::shared_ptr<LottieHandler> handler, CalculatePosition position,
                   std::shared_ptr<LottieRender> render, float ab, int64_t current) {
        /*
         * 这里添加丢帧逻辑，规则如下
         * 1. 当前需要渲染的帧和最新的一帧相差超过10帧，则开启丢帧模式
         * 2. 为了保证动画的连续性，丢帧时保证连续丢帧不超过N帧
         * 3. 通过总帧数 / 20 计算出来, N最大为3帧
         */
        auto loss = handler->GetTotalFrames() / handler->skipFrameBase;
        if (loss > handler->skipFrameLimits) {
            loss = handler->skipFrameLimits;
        }
        if (abs(current - handler->currentIndex_) >= handler->lossFrameLimits && handler->skip_ < loss) {
            handler->skip_++;
            return;
        }
        handler->skip_ = 0;

        if (handler->isDestroy_) {
            return;
        }

        // 渲染任务执行时动画数据可能尚未加载完成或已加载失败（player 为空）：
        // Reload 失败后 lottieFileTotalFrames_ 保留旧值，RenderCurrentFrame 仍会持续调度本任务，
        // 必须在执行点判空跳过，否则对空 unique_ptr 调用 renderTree 即空指针崩溃
        //（cppcrash: SIGSEGV(SEGV_MAPERR)@0x0，rlottie Animation::renderTree 内 d-> 解引用）。
        // 判空与解引用之间还可能被 Reload 并发替换/置空（TOCTOU，评审 #1/#83）：
        // 统一经 GetPlayer() 原子取快照，持有期间生命周期由引用计数保障，撕裂读窗口一并消除
        std::shared_ptr<rlottie::Animation> playerSnapshot =
            (handler->dataManager_ != nullptr) ? handler->dataManager_->GetPlayer() : nullptr;
        if (playerSnapshot == nullptr) {
            // 日志节流：Reload 失败后本任务按帧率持续调度，逐帧打日志会刷屏、
            // 淹没真实异常，仅首次进入空转状态时留痕
            if (!handler->MarkPlayerNullLogged()) {
                DRAWING_LOGE("ScheduleRenderTask lottieId(%{public}s): dataManager or player is null, skip render.",
                             handler->GetLottieId().c_str());
            }
            return;
        }
        // player 恢复非空时自愈复位节流标志（评审 info）：复位逻辑收敛在本文件，
        // 不依赖 Reload/InitializeAnimationParameters 等各加载成功路径跨文件置位，
        // 任何成功路径发布 player 后，下一帧渲染任务即在此复位，后续失败可再次留痕
        if (handler->ResetPlayerNullLoggedIfSet()) {
            DRAWING_LOGD("ScheduleRenderTask lottieId(%{public}s): player recovered, resume render.",
                         handler->GetLottieId().c_str());
        }

        if (handler->GetPlayState() == LottieHandler::PlayState::STOP ||
            handler->GetPlayState() == LottieHandler::PlayState::PAUSE) {
            handler->SetPlayState(LottieHandler::PlayState::END);
        }

        auto lotLayerNode = playerSnapshot->renderTree(
                                ab, position.width, position.height, position.keepAspectRatio);
        render->RenderTree(handler->GetLottieId(), lotLayerNode, (LottieTurbo::CalculatePosition *)&position);
        // 注：此处原先每帧 new 一个 TriggerData 但从未派发/释放（逐帧泄漏），已移除
    };
    TaskPoolLocal::GetInstance().PushTask(func, lottieHandler_, position_, lottieRender_, absoluteFrameToPlay, current);
}

void LottieXcomponentNode::RenderAndAdvanceFrame()
{
    // 停止标志必须最先判断：原实现位于 lottieHandler_ 解引用之后，
    // 非首帧路径会先读成员再做状态判断，守护实际失效（cppcrash 20:39 反汇编可见）
    if (status_) {
        return;
    }
    if (firstFrame_) {
        firstFrame_ = false;
    } else if (lottieHandler_ && lottieHandler_->dataManager_) {
        if (lottieHandler_->dataManager_->GetVisible() == false) {
            lottieHandler_->ResetLastTimeStamp();
            return;
        }
    }
    // 注：此处原先存在未判空的 lottieHandler_ 解引用与未使用的 TriggerData 泄漏，已移除该死代码块

    if (lottieHandler_ && lottieHandler_->animator_ &&
        (lottieHandler_->animator_->GetStatus() == LottieTurbo::Animator::AnimatorStatus::PLAY ||
         lottieHandler_->animator_->GetStatus() == LottieTurbo::Animator::AnimatorStatus::INIT)) {
        this->RenderCurrentFrame();
        lottieHandler_->AdvanceFrame();
    }
}

void LottieXcomponentNode::OnUpdateContentMode()
{
    size_t animWidth;
    size_t animHeight;
    std::string contentMode = lottieHandler_->GetLottieConfig()->GetContentMode();
    lottieHandler_->dataManager_->GetSize(animWidth, animHeight);
    int componentWidth = lottieHandler_->GetLottieSize().width;
    int componentHeight = lottieHandler_->GetLottieSize().height;
    float animAspectRatio = static_cast<float>(animWidth) / animHeight;
    float componentAspectRatio = static_cast<float>(componentWidth) / componentHeight;

    // 初始化位置
    position_.x = 0;
    position_.y = 0;
    position_.width = componentWidth;
    position_.height = componentHeight;

    // 根据contentMode设置缩放和对齐方式
    if (contentMode == "Contain") {
        position_.keepAspectRatio = true;
    } else if (contentMode == "Fill") {
        position_.keepAspectRatio = false;
    } else if (contentMode == "Cover") {
        bool useWidthScale = (animAspectRatio <= componentAspectRatio);
        float scale = useWidthScale ?
            static_cast<float>(componentWidth) / animWidth :
            static_cast<float>(componentHeight) / animHeight;

        if (useWidthScale) {
            position_.height = static_cast<int>(animHeight * scale);
            position_.y = -(position_.height - componentHeight + PIXEL_OFFSET) / CENTER_DIVISOR;
        } else {
            position_.width = static_cast<int>(animWidth * scale);
            position_.x = -(position_.width - componentWidth + PIXEL_OFFSET) / CENTER_DIVISOR;
        }
    } else if (contentMode == "Top" || contentMode == "Bottom") {
        bool useWidthScale = (animAspectRatio >= componentAspectRatio);
        float scale = useWidthScale ?
            static_cast<float>(componentWidth) / animWidth :
            static_cast<float>(componentHeight) / animHeight;

        if (useWidthScale) {
            position_.height = static_cast<int>(animHeight * scale);
            if (contentMode == "Bottom") {
                position_.y = componentHeight - position_.height;
            }
        } else {
            position_.width = static_cast<int>(animWidth * scale);
            if (contentMode == "Bottom") {
                position_.x = componentWidth - position_.width;
            }
        }
    } else {
        position_.keepAspectRatio = true;
    }
    lottieHandler_->dataManager_->InitRect(position_.width, position_.height);
}

void LottieXcomponentNode::RenderOnSurfaceChanged(void *window, std::string lottieId, uint64_t surfaceWidth, uint64_t surfaceHeight, bool isOnSurfaceCreated)
{

    const char* idStr = lottieId.c_str();
    if (!idStr) {
        DRAWING_LOGE("LottieXcomponentNode::RenderOnSurfaceChanged: Error GetXComponentId Failed");
        return;
    }

    uint64_t width = surfaceWidth;
    uint64_t height = surfaceHeight;
    if (width <= 0 || height <= 0) {
        DRAWING_LOGE("LottieXcomponentNode::RenderOnSurfaceChanged: Error GetXComponentSize Failed");
        return;
    }

    if (isOnSurfaceCreated) {
        LottieManagerMap::getInstance().SetWindowById(idStr, window);
    }
    
    LottieManagerMap::getInstance().SetRectById(idStr, width, height);
    auto lottieHandler = LottieManagerMap::getInstance().GetHandleById(idStr);
    if (lottieHandler != nullptr) {
        lottieHandler->SetLottieSize(width, height);
        if (lottieHandler->updateContentMode) {
            lottieHandler->updateContentMode();
        }
        if (isOnSurfaceCreated && lottieHandler->GetLottieConfig()->GetAutoplay()) {
            lottieHandler->Play();
        } else if (!isOnSurfaceCreated && lottieHandler->renderCurrentFrame && lottieHandler->GetIsPaused()) {
            lottieHandler->renderCurrentFrame();
        } else if (lottieHandler->renderAndAdvanceFrame) {
            lottieHandler->renderAndAdvanceFrame();
        }
    } else {
        DRAWING_LOGW("LottieXcomponentNode::RenderOnSurfaceChanged: Warning LottieHandler not find");
    }
}

void LottieXcomponentNode::OnSurfaceCreated(void *window, std::string lottieId, uint64_t surfaceWidth, uint64_t surfaceHeight)
{
    DRAWING_LOGD("OnSurfaceCreated");
    RenderOnSurfaceChanged(window, lottieId, surfaceWidth, surfaceHeight, true);
}

void LottieXcomponentNode::OnSurfaceChanged(void *window, std::string lottieId, uint64_t surfaceWidth, uint64_t surfaceHeight)
{
    DRAWING_LOGD("OnSurfaceChanged");
    RenderOnSurfaceChanged(window, lottieId, surfaceWidth, surfaceHeight, false);
}

void LottieXcomponentNode::destroy()
{
    lottieRender_->destroy(lottieHandler_->GetLottieId(), (LottieTurbo::CalculatePosition *)&position_);
}


}
