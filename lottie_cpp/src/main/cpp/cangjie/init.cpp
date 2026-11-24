/*
 * Copyright (c) Huawei Technologies Co., Ltd. 2025-2025. All rights reserved.
 */

#include "cache/file_cache.h"
#include "cache/memory_cache.h"
//#include "common/napi_helper.h"
#include "common/number_constant.h"
#include "cj_lottie_controller.h"
//#include "controller/lottie_controller_bridge.h"
#include "controller/lottie_handler.h"
#include "dataManager/lottie_config_data.h"
#include "hilog/log.h"
//#include "napi/native_api.h"
#include "node/lottie_manager.h"
#include "common/common.h"
#include "cangjie/lottie_xcomponent_node.h"
#include "cangjie/cj_ffi_export.h"
#include "rawfile/raw_file_manager.h"
#include "task_pool/task_pool.h"
#include <arkui/native_node_napi.h>
#include <cstdint>
#include <cmath>
#include <memory>
#include <regex>

#include <stdlib.h>  // malloc/free
#include <string.h>  // memset
#include <stdint.h>  // uint8_t等类型
#include <stddef.h>  // size_t
/*
    ets侧调用接口
*/
namespace LottieTurbo {
extern "C" {
void LottieBasicAction(const char* lottieId,
                                    std::function<void(LottieTurbo::LottieHandler *, double value)> basicActionFunc,
                                    bool requiresValue = false,double speed = 0.0 )
{

    auto &lottieManager = LottieTurbo::LottieManager::GetInstance();
    auto handleList = lottieManager.GetLottieHandlerList();

    // 如果需要处理一个 double 值，先获取该值
    double value = requiresValue ? speed : 0.0;

    if (strcmp(lottieId, "") == 0) {
        for (auto &lottieHandler : handleList) {
            if (lottieHandler != nullptr) {
                basicActionFunc(lottieHandler.get(), value);
            }
        }
        return;
    }

    std::string name = lottieId;
    auto lottieHandler = LottieTurbo::LottieManager::GetInstance().GetHandleById(name);
    if (lottieHandler != nullptr) {
        basicActionFunc(lottieHandler.get(), value);
    } else {
        DRAWING_LOGE("LottieBasicAction: Lottie handler for %{public}s is nullptr.", name.c_str());
    }
    return;
}




CJ_FFI_API void cj_LottieView_createNativeRoot(char *lottieId, LottieDataConfig lottieDataConfig)
{

    auto xcomponentId = lottieId;
    bool repeat = LottieManager::GetInstance().RepeatLottieId(xcomponentId);
    if (repeat) {
        return;
    }

    auto config = std::make_shared<LottieConfigBridge>(lottieDataConfig);
    auto node = std::make_shared<LottieXcomponentNode>(xcomponentId, config->GetRadius());

    //TODO:将 LottieXcomponentNode 实例存入到 CJLottieController 中，便于后续 onSurfaceCreated 触发，调用到 LottieXcomponentNode。
    intptr_t ptrInt = static_cast<intptr_t>(lottieDataConfig.controller);
    CJLottieController *controller = reinterpret_cast<CJLottieController *>(ptrInt);
    if (!controller) {
        OH_LOG_Print(LOG_APP, LOG_ERROR, LOG_DOMAIN, "cj_LottieView_createNativeRoot", "The CJLottieController is null.");
        return;
    }
    controller->setLottieXcomponentNode(node);

    auto handler = std::make_shared<LottieHandler>(xcomponentId, config);
    handler->lottieListener_ = std::move(config->GetLottieListener());

    handler->safeFunc_ = std::move(config->GetSafeFunction());
    
    bool ret = LottieManager::GetInstance().AddLottieNode(xcomponentId, node, handler);
    if (ret == false) {
        return;
    }
    auto task = [](std::shared_ptr<LottieHandler> handler, std::shared_ptr<LottieXcomponentNode> node) {
        if (handler && node) {
            node->SetHandler(handler);
            node->SetAnimator();

            handler->InitHandleData();
            node->Init();
        }
    };
    TaskPool::GetInstance().PushTask(ffrt_queue_priority_high, task, handler, node);
    return;
}


CJ_FFI_API void lottiePlay(const char* lottieId)
{
    return LottieBasicAction(lottieId, [](LottieTurbo::LottieHandler *handler, double value) { handler->Play(); });
}

CJ_FFI_API void lottiePause(const char* lottieId)
{
    return LottieBasicAction(lottieId, [](LottieTurbo::LottieHandler *handler, double value) { handler->Pause(); });
}

CJ_FFI_API void lottieStop(const char* lottieId)
{
    return LottieBasicAction(lottieId, [](LottieTurbo::LottieHandler *handler, double value) { handler->Stop(); });
}

CJ_FFI_API void lottieSetSpeed(double speed, const char* lottieId)
{
    if (!std::isfinite(speed)) {
        // LottieSource 全局入口与 LottieControllerBridge::SetSpeed 同标准：拒绝 NaN/Inf，
        // 防止 NaN 穿透所有比较后污染 playSpeed_ 与帧推进值（评审意见 #5）
        DRAWING_LOGE("lottieSetSpeed: reject non-finite speed");
        return;
    }
    return LottieBasicAction(
        lottieId, [](LottieTurbo::LottieHandler *handler, double speed) { handler->SetSpeed(speed); }, true, speed);
}

CJ_FFI_API void lottieSetDirection(double direction, const char* lottieId)
{
    if (!std::isfinite(direction)) {
        // 拒绝 NaN/Inf：方向值用于 double→int 转换，非法浮点转换属未定义行为（评审意见 #5）
        DRAWING_LOGE("lottieSetDirection: reject non-finite direction");
        return;
    }
    return LottieBasicAction(lottieId, [](LottieTurbo::LottieHandler *handler, double direction) {
        // 方向仅取符号语义：大值 double→int 转换（如 1e10）越界属 UB，先归一化为 ±1。
        // 映射契约：0 与旧实现一致（非负→正向）；小负值（如 -0.5）旧实现截断为 0 误判正向，
        // 归一化后正确判反向，属语义修正而非行为回归（评审 #8）
        handler->SetDirection(direction < 0 ? -1 : 1);
    }, true, direction);
}

CJ_FFI_API void lottieTogglePause(const char* lottieId)
{
    return LottieBasicAction(lottieId, [](LottieTurbo::LottieHandler *handler, double value) { handler->TogglePause(); });
}
//
CJ_FFI_API void HandleDisposeLottieNode(std::string id)
{
    auto handler = LottieManager::GetInstance().GetHandleById(id);
    if (handler == nullptr) {
        return;
    }
    if (!handler->safeFunc_) {
        // safeFunc_ 为空时直接本地销毁，避免 std::bad_function_call 穿透 FFI 边界；
        // DisposeLottieNode 内部经 LottieManager 互斥保护（容器操作加锁、析构移出锁外），
        // 在 FFI 调用线程执行同样线程安全，与正常路径仅调度时机不同。
        // 线程安全前提：safeFunc_ 仅在 handler 构造链路（Init/SetFunc）赋值一次、
        // 此后只读不被重置，本处无锁读取不构成数据竞争（评审 info）
        LottieManager::GetInstance().DisposeLottieNode(id);
        return;
    }
    auto func = [](std::string id) { LottieManager::GetInstance().DisposeLottieNode(id); };
    // 异常安全：make_unique 持有，bind 构造 std::function 抛 bad_alloc 时自动释放
    //（对齐 lottie_manager.h AddLottieNode 模式，评审 warning）
    auto trigger = std::make_unique<LottieHandler::TriggerData>();
    trigger->func = std::bind(func, id);
    handler->safeFunc_(trigger.release());
}

CJ_FFI_API void lottieDestroy(const char* lottieIds)
{
    // FFI 入参判空：strcmp 对 nullptr 解引用会直接崩溃（评审 #8）
    if (lottieIds == nullptr) {
        DRAWING_LOGE("lottieDestroy: lottieIds is null");
        return;
    }
    if (strcmp(lottieIds, "") == 0) {
        auto handleList = LottieTurbo::LottieManager::GetInstance().GetLottieHandlerList();
        for (auto &lottieHandler : handleList) {
            lottieHandler->isDestroy_ = true;
            TaskPoolLocal::GetInstance().PushTask(HandleDisposeLottieNode, lottieHandler->GetLottieId());
        }
    } else {
        std::string lottieId = lottieIds;
        auto handler = LottieTurbo::LottieManager::GetInstance().GetHandleById(lottieId);
        if (handler == nullptr) {
            return;
        }
        handler->isDestroy_ = true;
        TaskPoolLocal::GetInstance().PushTask(HandleDisposeLottieNode, lottieId);
    }
    return;
}

CJ_FFI_API void lottieSetFrameRate(double frameRate)
{
    if (!std::isfinite(frameRate) || frameRate <= 0) {
        // 拒绝 NaN/Inf：NaN 穿透全部区间比较后 static_cast<uint32_t>(NaN) 属未定义行为
        //（评审意见 #5，与 LottieControllerBridge::SetFrameRate 同标准）；
        // 拒绝非正帧率：负浮点转无符号整型同样属 UB，且 0 帧率会使区间 (1,120) 失效
        DRAWING_LOGE("lottieSetFrameRate: reject non-finite or non-positive frameRate");
        return;
    }
    auto basicActionFunc = [](LottieTurbo::LottieHandler *handler, double frameRate) {
        float maxFrameRate = handler->GetLottieFileTotalFrameRate();
        ArkUI_ExpectedFrameRateRange expectFrameRateRange;
        constexpr float frameRateLimits = 120;
        // 区间(1-----120)
        // 1. 设置帧率 = 0; 解除区间限制; 实际帧率
        // 2. 设置帧率 < 1; 区间(1-----120); frameRate = 1
        // 3. 1 < 实际帧率 < 设置帧率 < 120; 限制为源文件帧率
        // 4. 1 <= 设置帧率 <= 实际帧率 < 120;
        //      此时不需要修改，因为 frameRate 已经是用户指定的值
        // 5. 实际帧率 < 120 <= 设置帧率; 限制为源文件帧率
        // 6. 120 <= 实际帧率 <= 设置帧率 / 120 < 设置帧率 < 实际帧率; frameRate = 120
        if (frameRate == 0 || (maxFrameRate < frameRate && frameRate < frameRateLimits) ||
            (maxFrameRate < frameRateLimits && frameRate >= frameRateLimits)) {
            // 1,3,5条件
            frameRate = maxFrameRate;
        } else if (frameRate <= 0) {
            // 2条件
            return;
        } else if (frameRate >= frameRateLimits && maxFrameRate >= frameRateLimits) {
            // 6条件
            frameRate = frameRateLimits;
        }
        expectFrameRateRange = {.min = static_cast<uint32_t>(frameRate),
                                .max = static_cast<uint32_t>(frameRate),
                                .expected = static_cast<uint32_t>(frameRate)};
        //DRAWING_LOGD("lottieSetFrameRate::Final maxFrameRate : %{public}f, frameRate : %{public}f.", maxFrameRate,
        //             frameRate);
        handler->Pause();                                            // 暂停动画
        handler->SetFrameRate(frameRate);                            // 设置动画源帧率
        handler->animator_->SetFrameRateRange(expectFrameRateRange); // 设置帧率范围
        handler->animator_->UpdateFrameRateRange();                  // 更新帧率范围
        handler->Play();                                             // 播放动画
    };
    return LottieBasicAction("", basicActionFunc, true,frameRate);
}

CJ_FFI_API void lottieInitFileCache()
{
    FileCache::GetInstance()->InitFileCache();
    return;
}

CJ_FFI_API void lottieResizeFileCache(int64_t numbers, int64_t capacitys)
{
    // 负数转 size_t 会回绕为超大值，直接拒绝（评审 #11）
    if (numbers < 0 || capacitys < 0) {
        DRAWING_LOGE("lottieResizeFileCache: reject negative numbers(%{public}lld)/capacitys(%{public}lld)",
                     static_cast<long long>(numbers), static_cast<long long>(capacitys));
        return;
    }
    size_t number = static_cast<size_t>(numbers);
    size_t capacity = static_cast<size_t>(capacitys);
    FileCache::GetInstance()->SetCacheSize(number, capacity);
    return;
}

CJ_FFI_API void lottieClearFileCache(const char* url)
{

    if (url == nullptr) {
        DRAWING_LOGE("lottieClearFileCache: url is null");
        return;
    }
    std::string str_url = url;
    if (str_url.size() == 0) {
        FileCache::GetInstance()->RemoveAllFile();
    } else {
        FileCache::GetInstance()->RemoveFile(str_url);
    }
    return;
}

CJ_FFI_API void lottieResizeCache(int number, int capacity)
{

    MemoryCache::GetInstance()->SetMemoryCache(number, capacity);
    return;
}

CJ_FFI_API void lottieClearCache()
{
    MemoryCache::GetInstance()->RemoveAll();
//    return nullptr;
}

CJ_FFI_API void lottieRemoveCache(const char* path)
{
    if (path == nullptr) {
        DRAWING_LOGE("lottieRemoveCache: path is null");
        return;
    }
    std::string path_url = path;
    // 笔误修复：原条件 size() == NUM_1 仅在路径长度恰为 1 时生效，改为 !empty() 后
    // 所有非空路径都会真正执行删除/查询，属行为修正（评审 info：建议留痕说明）
    if (!path_url.empty()) {
        MemoryCache::GetInstance()->Remove(path_url);
    }
    return;
}

CJ_FFI_API bool lottieContainsCache(const char* path)
{

    bool result = false;
    if (path == nullptr) {
        return result;
    }
    std::string key = path;
    if (!key.empty()) {
        auto data = LottieTurbo::MemoryCache::GetInstance()->GetData(key);
        if (data == nullptr) {
            return result;
        }
        return true;
    }
    return result;
}

 void ConfigureCacheSize(int cacheSize)
{

    // 调用底层接口
    rlottie::configureModelCacheSize(cacheSize);

    return;
}

CJ_FFI_API void LottieSetVisible(const char* lottieIds, bool visible)
{
    // FFI 入参判空：std::string 由 nullptr 构造属未定义行为（评审 #9）
    if (lottieIds == nullptr) {
        DRAWING_LOGE("LottieSetVisible: lottieIds is null");
        return;
    }
    std::string lottieId = lottieIds;
    auto lottieHandler = LottieTurbo::LottieManager::GetInstance().GetHandleById(lottieId);
    if (lottieHandler != nullptr) {
        auto state = lottieHandler->GetPlayState();
        if (state == LottieTurbo::LottieHandler::PlayState::PLAY && visible == false) {
            lottieHandler->SetPlayState(LottieTurbo::LottieHandler::PlayState::INVISIBLE_PAUSE);
            lottieHandler->Pause();
        }
        if (state == LottieTurbo::LottieHandler::PlayState::INVISIBLE_PAUSE && visible == true) {
            lottieHandler->SetPlayState(LottieTurbo::LottieHandler::PlayState::PLAY);
            lottieHandler->Play();
        }
        lottieHandler->dataManager_->SetVisible(visible);
        //OH_LOG_Print(LOG_APP, LOG_DEBUG, LOG_DOMAIN, "LottieSetVisible",
        //             "LottieId = %{public}s, cacheSize = %{public}d", lottieId.c_str(), visible);
    }
    return;
}


typedef struct {
    uint32_t* data;
    size_t size;
} ArrayBuffer;
// Resource c侧无法处理
CJ_FFI_API ArrayBuffer renderToImage(const char* lottie,double frameNum,double width,double height) {
    ArrayBuffer result = {nullptr, 0};
    // extern "C" 边界异常屏障：JSON 解析、make_shared、string 构造等仍可能抛异常（bad_alloc 等），
    // 异常穿越 C 边界属未定义行为并可能直接终止进程（口径对齐 safe_copy/stringToCJBytesArray）；
    // 位图已由 unique_ptr 托管，catch 路径自动释放
    try {
        if (lottie == nullptr || lottie[0] == '\0') {
            DRAWING_LOGE("Lottie::RenderToImage, lottie data is null.");
            return result;
        }
        // 帧号与宽高校验：拒绝 NaN/Inf/负帧号/非正数，避免浮点转整 UB 与异常分配（评审 #9：负帧号一并拒绝）
        if (!std::isfinite(frameNum) || frameNum < 0 || !std::isfinite(width) || !std::isfinite(height) ||
            width <= 0 || height <= 0) {
            DRAWING_LOGE("Lottie::RenderToImage, invalid frameNum/width/height.");
            return result;
        }
        // 宽高统一整数化并限制单维度安全范围（[1, MAX_RENDER_DIMENSION]，共享常量见
        // common/number_constant.h，与渲染侧 RenderToImage 引用同一上限）：分配字节数、imageinfo、
        // ReadPixels 行跨度与 result.size 必须全部由同一组整数 w/h 推导。此前渲染侧行跨度
        // 按浮点 width 计算，非整数宽高（如 100.5）下行跨度大于 floor(w)*4，末行写出缓冲区
        // 造成堆越界写；且仅校验像素乘积拦不住 width=1e10、height=1e-6 之类的极值组合
        //（浮点转整越界属 UB 且 pixels=0）。
        if (width < 1.0 || height < 1.0 || width > static_cast<double>(MAX_RENDER_DIMENSION) ||
            height > static_cast<double>(MAX_RENDER_DIMENSION)) {
            DRAWING_LOGE("Lottie::RenderToImage, width/height exceeds limit [1, %{public}d].", MAX_RENDER_DIMENSION);
            return result;
        }
        const int32_t w = static_cast<int32_t>(width);
        const int32_t h = static_cast<int32_t>(height);
        // 位图内存上限（256MiB），与仓颉侧 LottieSource.renderToImage 的像素上限（64M 像素）保持一致
        const double maxBitmapBytes = 256.0 * 1024.0 * 1024.0;
        if (static_cast<double>(w) * static_cast<double>(h) * RGBANUM > maxBitmapBytes) {
            DRAWING_LOGE("Lottie::RenderToImage, bitmap size exceeds limit.");
            return result;
        }
        const size_t pixels = static_cast<size_t>(w) * static_cast<size_t>(h);
        // 输入长度上限（issue #79）：先有界测量再构造 string，避免超长/未终止输入
        // 直接 strlen + 全量拷贝造成过量分配；超过上限按非法入参拒绝
        if (strnlen(lottie, static_cast<size_t>(MAX_JSON_SIZE_BYTES) + 1) > MAX_JSON_SIZE_BYTES) {
            DRAWING_LOGE("Lottie::RenderToImage, lottie data exceeds size limit (%{public}zu).",
                         static_cast<size_t>(MAX_JSON_SIZE_BYTES));
            return result;
        }
        std::string lottieId = lottie;
        std::shared_ptr<DataManager> dataManager = std::make_shared<DataManager>();
        dataManager->InitFromJson(lottieId);
        // player 读取统一走原子快照（评审 #1/#83），本函数为同步 FFI 路径，
        // 快照可防御与其他线程（同 dataManager 极少发生，此处为口径统一）的并发读写
        std::shared_ptr<rlottie::Animation> playerSnapshot = dataManager->GetPlayer();
        if (playerSnapshot == nullptr) {
            dataManager->InitFromFile(lottieId);
            playerSnapshot = dataManager->GetPlayer();
        }

        if (playerSnapshot == nullptr) {
            DRAWING_LOGE("Lottie::RenderToImage, dataManager->player Null.");
            return result;
        }
        // 帧号上限校验：renderTree 内部将 frameNum 转整型使用，超大有限值（如 1e300）
        // 转换属未定义行为，与宽高浮点转整 UB 同类（评审 warning）；
        // 以动画实际总帧数为上界，越界帧号按渲染末帧语义拒绝
        if (frameNum >= static_cast<double>(playerSnapshot->totalFrame())) {
            DRAWING_LOGE("Lottie::RenderToImage, frameNum %{public}f exceeds total frames %{public}zu.",
                         frameNum, playerSnapshot->totalFrame());
            return result;
        }
        auto renderTree = playerSnapshot->renderTree(frameNum, w, h);
        if (renderTree == nullptr) {
            return result;
        }
        std::shared_ptr<LottieRender> lottieRender = std::make_shared<LottieRender>();
        // unique_ptr 托管位图：成功路径 release() 转移所有权给调用方（见下方契约注释），
        // 失败/异常路径（catch 屏障）自动释放，杜绝 bad_alloc/解析异常穿越 extern "C" 边界时的泄漏
        std::unique_ptr<void, void (*)(void *)> bitmap(malloc(pixels * RGBANUM), [](void *p) { free(p); });
        if (!bitmap) {
            DRAWING_LOGE("Lottie::RenderToImage, malloc bitmap failed.");
            return result;
        }

        if (lottieRender->RenderToImage(renderTree, w, h, bitmap.get())) {
            DRAWING_LOGD("Lottie::RenderToImage000, RenderTree width:%{public}f,height:%{public}f", width, height);
            // 所有权契约（评审 #10）：成功返回后 result.data 指向的位图内存归调用方所有，
            // 仓颉侧必须释放（LottieSource.renderToImage 已在 finally 中 LibC.free(src.data)）
            result.data = reinterpret_cast<uint32_t *>(bitmap.release());
            result.size = pixels;
            return result;
        }
        // 渲染失败时释放位图，避免泄漏
        return result;
    } catch (const std::exception &e) {
        // 尽量保留异常类型与消息（评审 info）：解析失败/分配失败等具体原因随日志留痕
        DRAWING_LOGE("Lottie::RenderToImage, exception at FFI boundary: %{private}s", e.what());
        return result;
    } catch (...) {
        DRAWING_LOGE("Lottie::RenderToImage, unknown exception caught at FFI boundary.");
        return result;
    }
}


CJ_FFI_API void LottieClearTmpResource()
{
    // 检查是否存在动画句柄,如果存在则有可能正在使用tmp中的资源，这里不进行清除临时文件，避免异常
    if (LottieManager::GetInstance().GetLottieHandlerList().size() == 0) {
        FileCache::GetInstance()->ClearTmpFile();
    }
    return;
//    return nullptr;
}
}
}

