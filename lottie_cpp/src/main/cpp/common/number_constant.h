/*
 * Copyright (C) 2025 Huawei Device Co., Ltd.
 * Licensed under the Apache License, Version 2.0 (the 'License');
 * you may not use this file except in compliance with the License.
 * You may obtain a copy of the License at
 *
 *     http://www.apache.org/licenses/LICENSE-2.0
 *
 * Unless required by applicable law or agreed to in writing, software
 * distributed under the License is distributed on an 'AS IS' BASIS,
 * WITHOUT WARRANTIES OR CONDITIONS OF ANY KIND, either express or implied.
 * See the License for the specific language governing permissions and
 * limitations under the License.
 */

#ifndef LOTTIETURBO_NUMBER_CONSTANT_H
#define LOTTIETURBO_NUMBER_CONSTANT_H
#include <cstddef>
#include <cstdint>
namespace LottieTurbo {

constexpr int NUM_0 = 0;
constexpr int NUM_1 = 1;
constexpr int NUM_2 = 2;
constexpr int NUM_3 = 3;
constexpr int NUM_4 = 4;
constexpr int NUM_5 = 5;
constexpr int NUM_6 = 6;
constexpr int NUM_7 = 7;
constexpr int NUM_8 = 8;
constexpr int NUM_9 = 9;
constexpr int NUM_10 = 10;
constexpr int NUM_11 = 11;
constexpr int NUM_100 = 100;
constexpr int RGBNUM = 3;
constexpr int RGBANUM = 4;
constexpr int PIXEL_OFFSET = 1;
constexpr int CENTER_DIVISOR = 2;
constexpr int MAX_8BIT_COLOR = 255;
constexpr float MAX_8BIT_COLOR_FLOAT = 255.0f;
/* JSON/缓存数据单次读取的分配上限（128MB）：超出按解析失败处理，
   防止超大文件或损坏缓存的 bad_alloc 穿越 FFI 边界（issues #78/#79） */
constexpr uint64_t MAX_JSON_SIZE_BYTES = 128ULL * 1024 * 1024;
/* renderToImage 单维度像素上限（8192）：FFI 入口缓冲区分配与渲染侧 imageinfo/行跨度
   必须引用同一常量，避免两处独立定义在分辨率调整时失配 */
constexpr int32_t MAX_RENDER_DIMENSION = 8192;
/* 播放速度量级上限：极端有限值（如 1e300）在帧推进乘法中溢出为 inf 会污染帧计算 */
constexpr double MAX_SPEED_LIMIT = 100.0;
/* FFI 边界单次数组长度上限：资源替换条目（UpdateLottieConfig / LottieConfigDataBridge）
   与播放段（PlaySegments）共用同一口径，防止两处独立硬编码漂移（评审 info）。
   取值依据：真实动画的播放段数 <10、资源替换条目 <100，1024 覆盖业务上限并留 10 倍余量 */
constexpr int64_t MAX_FFI_ARRAY_LENGTH = 1024;
/* FFI 边界字符串入参长度上限：strnlen 校验用，超长/未终止的 FFI 指针
   不得进入隐式 strlen 的无界读取（评审 warning） */
constexpr size_t MAX_FFI_STRING_LENGTH = 256;
/* 图片资源 fileName 入参长度上限（16MB）：fileName 可能是 data:base64 图片数据
   或 http(s) 长 URL，不能用 MAX_FFI_STRING_LENGTH 的短串口径（评审 #16） */
constexpr size_t MAX_FFI_IMAGE_DATA_LENGTH = 16ULL * 1024 * 1024;
/* 帧率上限（1000）：SetFrameRate 拒绝 0（elapsedTime 除零）与超大有限值
   （帧推进乘法溢出为 inf），上限取远高于实际源帧率的量级（评审 #28） */
constexpr double MAX_FRAME_RATE_LIMIT = 1000.0;
/* 帧率正下界（1.0，与上限对称）：AdvanceFrame 的 elapsedTime = 1000/frameRate_，
   AdvanceTime 收敛 while 循环的最坏迭代数随 1/frameRate 线性放大——1e-300 级入参
   可使循环近似挂死（loop=true 时 frame 每轮仅减 totalFrames_，评审 critical）；
   低于 1fps 已无动画语义，同时把最坏收敛迭代压到 ~1e4 量级（speed=100、源帧率 120、总帧数 1） */
constexpr double MIN_FRAME_RATE_LIMIT = 1.0;
/* 播放速度正下界：|speed| < MIN_SPEED_LIMIT 一律按 0 处理（统一走 Pause 分支）。
   极小非零速度经 UpdateFrameModifier 的 float 收窄下溢为 0，动画处于「播放中」
   状态但帧永不推进，与显式 speed==0 的 Pause 路径语义不一致（评审 warning） */
constexpr double MIN_SPEED_LIMIT = 1e-6;
/* zip 包解压预算：条目数上限与解压总量上限（zip 炸弹防护），
   与单 JSON 条目上限（MAX_JSON_SIZE_BYTES）解耦，便于独立调整（评审 #30） */
constexpr int MAX_ZIP_ENTRY_COUNT = 1024;
constexpr uint64_t MAX_ZIP_TOTAL_UNCOMPRESSED_BYTES = 128ULL * 1024 * 1024;
} // namespace LottieTurbo
#endif // LOTTIETURBO_NUMBER_CONSTANT_H
