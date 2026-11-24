/*
 * Copyright (c) Huawei Technologies Co., Ltd. 2025-2025. All rights reserved.
 */

#ifndef LOTTIE4CJ_CJ_FFI_EXPORT_H
#define LOTTIE4CJ_CJ_FFI_EXPORT_H

// 仓颉 FFI 桥接符号导出控制。
// Release 构建下 liblottie_cpp.so 启用 -fvisibility=hidden 做符号收敛加固，
// 仓颉侧 liblottie.so 通过动态符号表解析的 extern "C" 接口必须显式恢复
// default 可见性；否则符号不进 dynsym，运行期 PLT 解析失败会直接跳到
// 未重定位的 GOT 初值导致启动闪退（SIGSEGV）。
#if defined(__GNUC__) || defined(__clang__)
#define CJ_FFI_API __attribute__((visibility("default")))
#else
#define CJ_FFI_API
#endif

#endif // LOTTIE4CJ_CJ_FFI_EXPORT_H
