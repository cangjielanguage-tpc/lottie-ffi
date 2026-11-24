/*
 * Copyright (c) Huawei Technologies Co., Ltd. 2025-2025. All rights reserved.
 */

#ifndef RLOTTIE510828_LOTTIE_DATA_CONFIG_H
#define RLOTTIE510828_LOTTIE_DATA_CONFIG_H

#include <stdint.h>  // 提供 uint8_t 的定义
#include <cstddef>   // 提供 offsetof（FFI 布局契约校验）

#include "dataManager/lottie_config_data.h"

#include "cangjie/lottie_utils.h"

namespace LottieTurbo {

struct LottieDataConfig {

    /**
     * 应用内的唯一id
     * lottieId 用作控制动画的核心参数，默认可不设置，设置时要唯一，建议使用纯字母和数字
     */
    char *lottieId;

    /**
     * 应用内的动画数据文件路径, 仅限json格式
     * path 路径支持本地文件和网络资源
     * @example path: path: json 文件的 uri 下载链接
     */
    char *path;

    /**
     * json格式的动画数据, 仅限json字符串格式
     */
    char *animationData;

    /**
     * 动画播放结束后, 是否循环播放。默认值 -1, 值为 -1 时代表无限循环播放, 值 >=1 时为设置重复播放的次数
     * 定为 Int64 数据类型，< 0 表示无限循环播放；= 0 表示 不循环播放；> 0 为设置重复播放的次数。
     */
    long long loop;

    /**
     * 自动播放设置
     */
    bool autoplay = false;

    /**
     * 初始化动画资源播放时的整体帧范围
     */
    double initialSegment[2];

    /**
     * 动画填充模式 支持填充模式：Fill, Top, Cover, Bottom, Contain  默认模式是：Contain
     */
    char *contentMode = "Contain";

    /**
     * 设置 animator 的刷帧率，范围 1 ~ 120
     */
    uint8_t frameRate = 30;

    /**
     * 当动画不可见时，是否跳过绘制：设为true则跳过绘制，设为false则不跳过绘制(即无条件绘制)，默认值为true
     */
    bool autoSkip = true;

    /**
     * 控制动画操作
     */
    /* LottieController 对应的 c 端 CJLottieController 对象的指针值。*/
    int64_t controller = 0;

    /**
     * 监听事件
     */
    LottieListenerConfig listener;

    /**
     * FFI 边界的图像资源结构：必须与仓颉侧 @C struct ImageAssetDelegate 布局一致
     * （两个 CString 指针，共 16 字节）。不可直接复用内部含 std::string 成员的
     * ImageAssetDelegate（每元素 64 字节），否则 C 侧按错误步长读取数组，
     * 造成越界与类型混淆（垃圾字节被当 std::string 拷贝）。
     */
    struct CJImageAssetDelegate {
        char *refId;
        char *fileName;
    };
    // 编译期锁定 FFI 布局契约：与仓颉侧 @C struct ImageAssetDelegate 布局一致。
    // 校验总尺寸、对齐与成员偏移，任一不符即编译失败，避免跨语言按错误步长读取数组。
    // 注意：本断言仅能锁定 C 侧自身布局（评审 info）——仓颉侧定义位于
    // lottie/src/main/cangjie/lottie_data_config.cj 的 @C struct ImageAssetDelegate
    //（语言无 static_assert，无法编译期互锁），任一侧增删字段必须人工同步两侧注释互指。
    // 生命周期约定：refId/fileName 指向的内存由仓颉侧（LibC.mallocCString）持有并在
    // FFI 调用期间保持有效；C 侧只在调用期间拷贝为内部 std::string，不持有指针本身。
    static_assert(sizeof(CJImageAssetDelegate) == 2 * sizeof(void *),
                  "FFI layout mismatch with cangjie ImageAssetDelegate");
    static_assert(alignof(CJImageAssetDelegate) == alignof(void *),
                  "FFI alignment mismatch with cangjie ImageAssetDelegate");
    static_assert(offsetof(CJImageAssetDelegate, refId) == 0,
                  "FFI offset mismatch: refId");
    static_assert(offsetof(CJImageAssetDelegate, fileName) == sizeof(void *),
                  "FFI offset mismatch: fileName");

    /**
     * 设置待替换的图像资源(url/base64)
     */
    CJImageAssetDelegate *setImageAssetDelegate;
    long long setImageAssetDelegateSize;
    

    /**
     * 当前设备的屏幕密度
     */
    double density;

    /**
     * 设置是否使用缓存，默认为 true
     */
    bool useCache = true;

    /**
     * cangjie 端利用 @ohos.animator 和 c 交互，c 端 Animator 对象的指针值。
     */
    int64_t animator;

};
};

#endif //RLOTTIE510828_LOTTIE_DATA_CONFIG_H
