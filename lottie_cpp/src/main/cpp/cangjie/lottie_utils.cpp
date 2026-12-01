/*
 * Copyright (c) Huawei Technologies Co., Ltd. 2025-2025. All rights reserved.
 */

#include "lottie_utils.h"
#include "common/common.h"
#include <cstring>


namespace LottieTurbo {

// 文件内静态链接（评审 info）：safe_copy 无跨语言契约（仓颉侧无 FFI 声明、未标
// CJ_FFI_API、全仓唯一调用点为下方 stringToCJBytesArray，已检索确认），
// 移出 extern "C" 并收编为内部辅助函数，防止未来被误当作 FFI 导出使用。
// 返回 true 表示拷贝完成；false 表示参数非法（空指针）或容量不足
//（dest_size < src_size），未发生越界写。[[nodiscard]] 强制调用方处理失败结果
[[nodiscard]] static bool safe_copy(void *dest, uint32_t dest_size, const void *src, uint32_t src_size)
{
    if (!dest || !src) {
        // FFI 边界的辅助函数不得抛出 C++ 异常（异常穿越 extern "C" 边界为未定义行为），参数非法时返回失败
        DRAWING_LOGE("safe_copy: null dest/src pointer.");
        return false;
    }
    if (dest_size < src_size) {
        DRAWING_LOGE("safe_copy: dest buffer too small, dest_size:%{public}u, src_size:%{public}u", dest_size, src_size);
        return false;
    }
    uint8_t *dest_ptr = static_cast<uint8_t *>(dest);
    const uint8_t *src_ptr = static_cast<const uint8_t *>(src);
    // 块拷贝：当前唯一调用点 stringToCJBytesArray 为独立 malloc 缓冲区（不重叠），
    // 但 safe_copy 语义上不限制调用方传重叠缓冲区，用 memmove 保证重叠时行为仍正确（评审 #25）
    if (src_size > 0) {
        std::memmove(dest_ptr, src_ptr, src_size);
    }
    return true;
}

extern "C" {

CJBytesArray stringToCJBytesArray(const std::string &str)
{
    CJBytesArray result;
    if (str.empty()) {
        return {0, nullptr};
    }
    // FFI 边界的拷贝尺寸参数为 uint32：超长输入截断会导致上报长度与实际拷贝
    // 字节数不一致（尾部为未初始化内存），直接拒绝
    constexpr size_t maxFfiStrSize = 0xFFFFFFFF;
    if (str.size() > maxFfiStrSize) {
        DRAWING_LOGE("stringToCJBytesArray: string too large (%{public}zu)", str.size());
        return {0, nullptr};
    }
    result.size = static_cast<int64_t>(str.size());
    result.buf = static_cast<uint8_t *>(malloc(result.size));
    if (result.buf == nullptr) {
        // 分配失败返回空结果，由调用方按 size==0 处理；不得抛 bad_alloc 穿越 FFI 边界
        return {0, nullptr};
    }
    if (!safe_copy(result.buf, static_cast<uint32_t>(result.size), str.data(), static_cast<uint32_t>(result.size))) {
        // 拷贝失败（正常不应发生：大小一致），释放缓冲返回空结果，由调用方按 size==0 处理
        free(result.buf);
        return {0, nullptr};
    }
    return result;
}

}
}