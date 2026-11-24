/*
 * Copyright (c) Huawei Technologies Co., Ltd. 2025-2025. All rights reserved.
 */

#ifndef RLOTTIE510828_LOTTIE_UTILS_H
#define RLOTTIE510828_LOTTIE_UTILS_H

#include <cstddef>
#include <cstring>
#include <string>
#include "lottie_type.h"
#include "common/number_constant.h"

namespace LottieTurbo {
extern "C" {

struct LottieListenerConfig{

    void (*onDrawFrame)();
    void (*onEnterFrame)();
    void (*onLoopComplete)();
    void (*onComplete)();
    void (*onSegmentStart)();
    void (*onDestroy)();
    void (*onConfigReady)();
    void (*onDataReady)();
    void (*onDOMLoaded)();
    void (*onDataFailed)();
    void (*onLoadedImages)();

};

/* 安全拷贝已收编为 lottie_utils.cpp 文件内静态链接（评审 info）：原 extern "C" 导出
   无跨语言契约——仓颉侧无 FFI 声明、未标 CJ_FFI_API、全仓唯一调用点为同文件的
   stringToCJBytesArray（已检索确认），从链接层面固化其「内部辅助函数」定位 */
CJBytesArray stringToCJBytesArray(const std::string &str);

/* FFI 字符串入参限长校验：指针非空且长度 < MAX_FFI_STRING_LENGTH 时返回 true。
   注意：空串（""）满足条件会通过——「非空」仅指指针非空；空串的拒绝语义由调用方
   按业务处理（如 UpdateLottieConfig 的双空串条目过滤、TriggerEvent 的 map 查找失败），
   后续调用方不得假设本函数会拦截空串（评审 info）。
   FFI 边界不得对 char* 做无界 strlen（未终止/超长指针会越界读取，评审 warning），
   入口先用本函数校验，再以 (s, strnlen(s, MAX_FFI_STRING_LENGTH)) 构造 std::string */
inline bool validFFIString(const char *s)
{
    return s != nullptr && strnlen(s, MAX_FFI_STRING_LENGTH) < MAX_FFI_STRING_LENGTH;
}

/* 图片资源 fileName 入参限长校验：fileName 可能是 data:base64 图片数据或长 URL，
   上限放宽到 MAX_FFI_IMAGE_DATA_LENGTH，仍避免无界 strlen（评审 #16） */
inline bool validFFIImageString(const char *s)
{
    return s != nullptr && strnlen(s, MAX_FFI_IMAGE_DATA_LENGTH) < MAX_FFI_IMAGE_DATA_LENGTH;
}


}
}

#endif //RLOTTIE510828_LOTTIE_UTILS_H
