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
#include "node/lottie_manager_map.h"
#include "common/common.h"

namespace LottieTurbo {

LottieManagerMap::LottieManagerMap()
{
}

LottieManagerMap &LottieManagerMap::getInstance()
{
    static LottieManagerMap instance;
    return instance;
}

std::shared_ptr<LottieHandler> LottieManagerMap::GetHandleById(const std::string &id)
{
    std::lock_guard<std::mutex> lock(mapMutex_);
    auto it = lottieHandlerMap_.find(id);
    if (it != lottieHandlerMap_.end()) {
        if (it->second->lottieHandler) {
            return it->second->lottieHandler;
        }
    }
    return std::shared_ptr<LottieHandler>(nullptr);
}

bool LottieManagerMap::SetHandleById(const std::string &id, std::shared_ptr<LottieHandler> handle)
{
    std::shared_ptr<LottieHandler> oldHandler;
    bool found = false;
    {
        std::lock_guard<std::mutex> lock(mapMutex_);
        auto it = lottieHandlerMap_.find(id);
        if (it != lottieHandlerMap_.end()) {
            // 先移出旧 handler 再赋值，保证最后持有者的析构发生在锁外：
            // 析构链可能回调进本表，锁内析构会自死锁（评审 #29，对齐 Delete 模式）
            oldHandler = std::move(it->second->lottieHandler);
            it->second->lottieHandler = std::move(handle);
            found = true;
        }
    }
    // oldHandler 在此（锁外）析构
    return found;
}

bool LottieManagerMap::SetRectById(const std::string &id, int32_t width, int32_t height)
{
    std::lock_guard<std::mutex> lock(mapMutex_);
    auto it = lottieHandlerMap_.find(id);
    if (it != lottieHandlerMap_.end()) {
        it->second->width = width;
        it->second->height = height;
        return true;
    }
    return false;
}

bool LottieManagerMap::GetRectById(const std::string &id, int32_t &width, int32_t &height)
{
    std::lock_guard<std::mutex> lock(mapMutex_);
    auto it = lottieHandlerMap_.find(id);
    if (it != lottieHandlerMap_.end()) {
        width = it->second->width;
        height = it->second->height;
        return true;
    }
    return false;
}

bool LottieManagerMap::SetWindowById(const std::string &id, void *window)
{
    std::lock_guard<std::mutex> lock(mapMutex_);
    auto it = lottieHandlerMap_.find(id);
    if (it != lottieHandlerMap_.end()) {
        it->second->window = window;
        return true;
    }
    return false;
}

void *LottieManagerMap::GetWindowById(const std::string &id)
{
    std::lock_guard<std::mutex> lock(mapMutex_);
    auto it = lottieHandlerMap_.find(id);
    if (it != lottieHandlerMap_.end()) {
        if (it->second->window) {
            return it->second->window;
        }
    }
    return nullptr;
}

bool LottieManagerMap::Add(const std::string &id)
{
    if (id.empty()) {
        return false;
    }
    // mem 在锁作用域外构造/析构（评审 warning）：重复 id 时 insert 会丢弃新值，
    // 若 mem 位于锁内析构，未来 contentHandle 析构链演化可能锁内重入本表
    //（对齐 Delete/SetHandleById 的锁外析构纪律）
    auto mem = std::make_unique<contentHandle>();
    mem->width = 0;
    mem->height = 0;
    mem->window = nullptr;
    mem->lottieHandler = nullptr;
    {
        std::lock_guard<std::mutex> lock(mapMutex_);
        // std::unordered_map::insert/emplace 对已存在 key 不覆盖（保留旧条目，
        // 供后续 SetHandleById 走锁外析构的覆盖路径）；显式返回 false 并留痕，
        // 避免调用方误以为已重建条目（评审 warning：原实现对重复 id 静默返回 true）
        if (!lottieHandlerMap_.emplace(id, std::move(mem)).second) {
            DRAWING_LOGE("LottieManagerMap::Add: id already exists, keep old entry, id: %{public}s", id.c_str());
            return false;
        }
    }
    return true;
}

void LottieManagerMap::Delete(const std::string &id)
{
    std::shared_ptr<LottieHandler> handlerCopy;
    {
        std::lock_guard<std::mutex> lock(mapMutex_);
        auto it = lottieHandlerMap_.find(id);
        if (it == lottieHandlerMap_.end()) {
            return;
        }
        // erase 前先移出 shared_ptr，保证最后持有者的析构发生在锁外（析构链可能回调进本表）
        handlerCopy = std::move(it->second->lottieHandler);
        lottieHandlerMap_.erase(it);
    }
    // handlerCopy 在此（锁外）析构
}

} // namespace LottieTurbo
