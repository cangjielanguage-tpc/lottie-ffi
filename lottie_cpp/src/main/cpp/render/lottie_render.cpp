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

#include "render/lottie_render.h"
#include "canvas.h"
#include "common/common.h"
#include "common/number_constant.h"
#include "native_drawing/drawing_gpu_context.h"
#include "native_drawing/drawing_surface.h"
#include "node/lottie_manager_map.h"
#include "task_pool/task_pool.h"
#include <cmath>
#include <cstdint>
#include <native_buffer/native_buffer.h>

namespace LottieTurbo {

LottieRender::LottieRender()
{
    lottieRenderLayer_ = std::make_shared<LottieRenderLayer>();
    canvas_ = std::make_shared<drawing::Canvas>();
}

LottieRender::~LottieRender()
{
    if (gpuContext_ != nullptr) {
        auto func = [](OH_Drawing_GpuContext *gpuContext) {
            if (gpuContext != nullptr) {
                OH_Drawing_GpuContextDestroy(gpuContext);
                gpuContext = nullptr;
            }
        };
        TaskPoolLocal::GetInstance().PushTask(func, gpuContext_);
    }
}

void LottieRender::RenderTree(const std::string xcomponentId, const LOTLayerNode *rootNode,
                              CalculatePosition *calculatePosition)
{
    if (!rootNode || calculatePosition->width <= 0 || calculatePosition->height <= 0) {
        DRAWING_LOGE("Invalid parameters for RenderTree");
        return;
    }
    auto window = LottieManagerMap::getInstance().GetWindowById(xcomponentId);
    if (!window) {
        DRAWING_LOGE("Failed to get window for xcomponentId: %s", xcomponentId.c_str());
        return;
    }
    if (gpuContext_ == nullptr) {
        gpuContext_ = OH_Drawing_GpuContextCreate();
    }
    int32_t width = 0;
    int32_t height = 0;
    lottieRenderLayer_->SetSize(calculatePosition->width, calculatePosition->height);
    LottieManagerMap::getInstance().GetRectById(xcomponentId, width, height);
    if (width == 0 || height == 0) {
        return;
    }
    OH_Drawing_Image_Info imageinfo = {static_cast<int32_t>(width), static_cast<int32_t>(height),
                                       COLOR_FORMAT_RGBA_8888, ALPHA_FORMAT_PREMUL};
    surface_ = OH_Drawing_SurfaceCreateOnScreen(gpuContext_, imageinfo, window);
    canvas_ = std::make_shared<drawing::Canvas>(OH_Drawing_SurfaceGetCanvas(surface_));
    this->HandleCanvas(canvas_, calculatePosition);

    // 处理根层节点
    lottieRenderLayer_->RenderLayer(canvas_, rootNode);
    lottieRenderLayer_->PrintRenderInfo();
    OH_Drawing_SurfaceFlush(surface_);
    OH_Drawing_SurfaceDestroy(surface_);
}

bool LottieRender::RenderToImage(const LOTLayerNode *rootNode, float width, float height, void *bitmap)
{
    // NaN 与区间校验：NaN 使 width <= 0 恒为 false 而穿透，随后 static_cast<int32_t>(NaN)
    // 属未定义行为；超大宽度经 RGBANUM 乘法转 uint32 会回绕成巨值传入 ReadPixels
    if (rootNode == nullptr || bitmap == nullptr || !std::isfinite(width) || !std::isfinite(height) ||
        width <= 0 || height <= 0 || width > MAX_RENDER_DIMENSION || height > MAX_RENDER_DIMENSION) {
        DRAWING_LOGE("LottieRender::RenderToImage, Input Error: w: %{public}f, h: %{public}f", width, height);
        return false;
    }
    // 截断后的整数宽高是唯一数据源：imageinfo 与行跨度均由同一组局部整型派生，
    // 不再各自对浮点 width 二次截断，杜绝后续改动造成行跨度与缓冲区分配失配；
    // (0,1) 区间浮点截断为 0 时直接拒绝，不依赖底层 ReadPixels 对 rowBytes=0 的容错
    const int32_t intWidth = static_cast<int32_t>(width);
    const int32_t intHeight = static_cast<int32_t>(height);
    if (intWidth <= 0 || intHeight <= 0) {
        DRAWING_LOGE("LottieRender::RenderToImage, truncated dimension invalid: %{public}d x %{public}d", intWidth,
                     intHeight);
        return false;
    }
    OH_Drawing_Image_Info imageinfo = {intWidth, intHeight, COLOR_FORMAT_RGBA_8888, ALPHA_FORMAT_PREMUL};
    OH_Drawing_GpuContext *offScreenGpuContext_ = OH_Drawing_GpuContextCreate();
    OH_Drawing_Surface *offScreenSurface_ =
        OH_Drawing_SurfaceCreateFromGpuContext(offScreenGpuContext_, false, imageinfo);
    if (offScreenSurface_ == nullptr) {
        DRAWING_LOGE("LottieRender::RenderToImage, Surface Null");
        return false;
    }
    auto offScreenCanvas_ = std::make_shared<drawing::Canvas>(OH_Drawing_SurfaceGetCanvas(offScreenSurface_));
    if (offScreenCanvas_ == nullptr) {
        DRAWING_LOGE("LottieRender::RenderToImage, Canvas Null");
        return false;
    }
    lottieRenderLayer_->RenderLayer(offScreenCanvas_, rootNode);
    // 行跨度由 intWidth（唯一数据源）派生，与 imageinfo.width、调用方按 floor(w)*h*4 的
    // 缓冲区分配天然一致，末行不会写出缓冲区
    // 编译期固化跨文件常量约定：intWidth * RGBANUM 的 32 位乘法不溢出依赖此上限取值
    static_assert(MAX_RENDER_DIMENSION > 0 && static_cast<int64_t>(MAX_RENDER_DIMENSION) * RGBANUM <= INT32_MAX,
                  "MAX_RENDER_DIMENSION * RGBANUM must fit in int32 to keep rowBytes math overflow-free");
    const uint32_t rowBytes = static_cast<uint32_t>(intWidth * RGBANUM);
    bool ret = offScreenCanvas_->ReadPixels(&imageinfo, bitmap, rowBytes, 0, 0);
    if (offScreenSurface_ != nullptr) {
        OH_Drawing_SurfaceDestroy(offScreenSurface_);
        offScreenSurface_ = nullptr;
    }
    if (offScreenGpuContext_ != nullptr) {
        OH_Drawing_GpuContextDestroy(offScreenGpuContext_);
        offScreenGpuContext_ = nullptr;
    }
    return ret;
}

void LottieRender::HandleCanvas(std::shared_ptr<drawing::Canvas> canvas, CalculatePosition *calculatePosition)
{
    if (canvas == nullptr) {
        return;
    }
    // 使用透明清除画布内容
    canvas->Clear(drawing::Color::SetArgb(0, 0, 0, 0));
    // 应用偏移
    if (calculatePosition->x != 0 || calculatePosition->y != 0) {
        canvas->Translate(static_cast<float>(calculatePosition->x), static_cast<float>(calculatePosition->y));
    }
}

void LottieRender::destroy(const std::string xcomponentId, CalculatePosition *calculatePosition)
{
    if (calculatePosition->width <= 0 || calculatePosition->height <= 0) {
        DRAWING_LOGE("Invalid parameters for RenderTree");
        return;
    }
    auto window = LottieManagerMap::getInstance().GetWindowById(xcomponentId);
    if (!window) {
        DRAWING_LOGE("Failed to get window for xcomponentId: %s", xcomponentId.c_str());
        return;
    }
    if (gpuContext_ == nullptr) {
        gpuContext_ = OH_Drawing_GpuContextCreate();
    }
    int32_t width = 0;
    int32_t height = 0;
    lottieRenderLayer_->SetSize(calculatePosition->width, calculatePosition->height);
    LottieManagerMap::getInstance().GetRectById(xcomponentId, width, height);
    if (width == 0 || height == 0) {
        return;
    }
    OH_Drawing_Image_Info imageinfo = {static_cast<int32_t>(width), static_cast<int32_t>(height),
                                       COLOR_FORMAT_RGBA_8888, ALPHA_FORMAT_PREMUL};
    surface_ = OH_Drawing_SurfaceCreateOnScreen(gpuContext_, imageinfo, window);
    canvas_ = std::make_shared<drawing::Canvas>(OH_Drawing_SurfaceGetCanvas(surface_));
    this->HandleCanvas(canvas_, calculatePosition);

    OH_Drawing_SurfaceFlush(surface_);
    OH_Drawing_SurfaceDestroy(surface_);
}


} // namespace LottieTurbo