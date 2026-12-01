/*
 * Copyright (C) 2024 Huawei Device Co., Ltd.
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

#ifndef LOTTIETURBO_LOTTIEMANAGER_H
#define LOTTIETURBO_LOTTIEMANAGER_H

#include "cache/file_cache.h"
#include "common/common.h"
#include "controller/lottie_handler.h"
#include "node/lottie_manager_map.h"
#include "cangjie/lottie_xcomponent_node.h"
#include <ace/xcomponent/native_interface_xcomponent.h>
#include <arkui/native_node.h>
#include <arkui/native_type.h>
#include <map>
#include <mutex>
#include <string>
namespace LottieTurbo {

class LottieManager {
public:
    static LottieManager &GetInstance()
    {
        // 局部静态变量，只有在首次定义定义它的函数时才被构造，之后的调用都直接跳过，返回同一实例
        static LottieManager instance;
        return instance;
    }

    // 禁止拷贝构造和赋值运算符
    LottieManager(const LottieManager &) = delete;
    LottieManager &operator=(const LottieManager &) = delete;

    // 禁止移动构造和移位赋值运算符
    LottieManager(LottieManager &&) = delete;
    LottieManager &operator=(LottieManager &&) = delete;

    bool RepeatLottieId(std::string id)
    {
        std::lock_guard<std::mutex> lock(mapMutex_);
        auto it = contentHandleMap_.find(id);
        if (it != contentHandleMap_.end()) {
            DRAWING_LOGE("LottieManager::RepeatLottieId: RepeatLottieId");
            return true;
        }
        return false;
    }

    bool AddLottieNode(std::string id,
                       const std::shared_ptr<LottieXcomponentNode> &lottieXcomponentNode,
                       const std::shared_ptr<LottieHandler> &LottieHandler)
    {
        // 参数校验前置：避免先向表内写入部分初始化的脏条目后再失败返回，
        // 导致同 id 的正常重试注册被 RepeatLottieId 拒绝
        if (!lottieXcomponentNode || !LottieHandler) {
            DRAWING_LOGE("LottieManager::AddLottieNode: Error OH_ArkUI_NodeContent_AddNode params NULL");
            return false;
        }
        // 参数名 LottieHandler 遮蔽同名类型，此处用 auto 拷贝 shared_ptr
        auto handlerCopy = LottieHandler;
        {
            // 锁内仅做表操作，事件派发移到锁外，避免回调链再进本表造成死锁（对标上游锁粒度）
            std::lock_guard<std::mutex> lock(mapMutex_);
            auto it = contentHandleMap_.find(id);
            if (it != contentHandleMap_.end()) {
                DRAWING_LOGE("LottieManager::AddLottieNode: Same LottieId");
                return false;
            }
            contentHandleMap_.insert({id, std::make_unique<ContentHandle>()});
            it = contentHandleMap_.find(id);
            it->second->lottieHandler = LottieHandler;
            it->second->lottieXcomponentNode = lottieXcomponentNode;
        }

        DRAWING_LOGD("LottieManager::AddNode LottieId:%{public}s", id.c_str());
        // 组件添加完成回调（锁外派发）
        if (handlerCopy && handlerCopy->lottieListener_) {
            auto func = [](LottieListener *listener, LottieEventType type) {
                if (listener) {
                    listener->TriggerEvent(type);
                }
            };
            // unique_ptr 管理所有权：派发时 release 转移给派发方；
            // 派发前任何异常路径（构造绑定/拷贝 std::function 抛出）自动释放，避免泄漏
            auto trigger = std::make_unique<LottieHandler::TriggerData>();
            trigger->func =
                std::bind(func, handlerCopy->lottieListener_.get(), LottieEventType::ON_DOM_LOADED);
            // safeFunc_ 为空时跳过派发（trigger 由 unique_ptr 自动释放），避免调用空 std::function
            // 抛 bad_function_call（对齐 F11 修复语义）
            if (handlerCopy->safeFunc_) {
                handlerCopy->safeFunc_(trigger.release());
            }
        }
        return true;
    }

    void DisposeLottieNode(std::string id)
    {
        std::shared_ptr<LottieXcomponentNode> nodeCopy;
        std::shared_ptr<LottieHandler> handlerCopy;
        std::string tmpDir;
        {
            // 锁内完成查找、shared_ptr 快照移出与条目摘除：并发同 id 的重复 Dispose 在此互斥
            // （find 失败即返回，不会重复执行销毁流程与 ON_DESTROY 回调）；
            // 先 move 再 erase，保证 ~LottieHandler 等析构发生在锁外（防析构链再进本表死锁）
            std::lock_guard<std::mutex> lock(mapMutex_);
            auto it = contentHandleMap_.find(id);
            if (it == contentHandleMap_.end()) {
                return;
            }
            if (!it->second->lottieXcomponentNode) {
                DRAWING_LOGE("LottieManager::DisposeLottieNode:: Error OH_ArkUI_NodeContent_RemoveNode params NULL");
                // 画布为空：跳过画布销毁，但与正常路径一致地摘取 handler 并清理条目，
                // 避免提前返回时动画未停止、ManagerMap 残留脏条目、临时目录未清理、
                // ON_DESTROY 事件丢失（与下方 handler 为空分支及正常分支行为对齐）
                handlerCopy = std::move(it->second->lottieHandler);
            } else {
                nodeCopy = std::move(it->second->lottieXcomponentNode);
                if (!it->second->lottieHandler) {
                    DRAWING_LOGE("LottieManager::DisposeLottieNode:: lottieHandler is NULL");
                }
                handlerCopy = std::move(it->second->lottieHandler);
            }
            contentHandleMap_.erase(it);
        }
        if (handlerCopy == nullptr) {
            // lottieHandler 为空：仅销毁画布并清理映射表
            if (nodeCopy) {
                nodeCopy->destroy();
            }
            LottieManagerMap::getInstance().Delete(id);
            return;
        }
        if (handlerCopy->dataManager_ != nullptr) {
            tmpDir = handlerCopy->dataManager_->GetFilePath();
        } else {
            DRAWING_LOGE("LottieManager::DisposeLottieNode:: dataManager_ is NULL");
        }
        // 这里停止动画后再下树清理资源
        if (handlerCopy->animator_ != nullptr) {
            handlerCopy->animator_->Stop();
        }
        DRAWING_LOGD("LottieManager::DisposeLottieNode LottieId:%{public}s", id.c_str());

        //画布置空。
        if (nodeCopy) {
            nodeCopy->destroy();
        }

        LottieManagerMap::getInstance().Delete(id);
        // 清理组件的时候，把该组件产生的临时目录文件一起清除
        FileCache::GetInstance()->DeleteTempDir(tmpDir);
        // 组件销毁回调（锁外派发）
        if (handlerCopy->lottieListener_) {
            handlerCopy->lottieListener_->TriggerEvent(LottieEventType::ON_DESTROY);
        }
    }

    std::shared_ptr<LottieHandler> GetHandleById(const std::string &id)
    {
        std::lock_guard<std::mutex> lock(mapMutex_);
        auto it = contentHandleMap_.find(id);
        if (it != contentHandleMap_.end()) {
            if (it->second && it->second->lottieHandler) {
                return it->second->lottieHandler;
            }
        }
        return std::shared_ptr<LottieHandler>(nullptr);
    }

    std::shared_ptr<LottieXcomponentNode> GetXcomponentById(const std::string &id)
    {
        std::lock_guard<std::mutex> lock(mapMutex_);
        auto it = contentHandleMap_.find(id);
        if (it != contentHandleMap_.end()) {
            if (it->second && it->second->lottieXcomponentNode) {
                return it->second->lottieXcomponentNode;
            }
        }
        return std::shared_ptr<LottieXcomponentNode>(nullptr);
    }

    std::vector<std::shared_ptr<LottieHandler>> GetLottieHandlerList()
    {
        std::lock_guard<std::mutex> lock(mapMutex_);
        std::vector<std::shared_ptr<LottieHandler>> LottieHandlerList;
        for (auto it = contentHandleMap_.begin(); it != contentHandleMap_.end(); ++it) {
            if (it->second->lottieHandler) {
                LottieHandlerList.emplace_back(it->second->lottieHandler);
            } else {
                std::string name = it->first;
                DRAWING_LOGD("GetLottieHandlerList::Lottie handler for %{public}s is nullptr.", name.c_str());
            }
        }
        return LottieHandlerList;
    }

private:
    LottieManager()
    {
    }
    ~LottieManager()
    {
    }
    typedef struct {
        std::shared_ptr<LottieXcomponentNode> lottieXcomponentNode;
        ArkUI_NodeContentHandle contentHandle;
        std::shared_ptr<LottieHandler> lottieHandler;
    } ContentHandle;

    std::map<std::string, std::unique_ptr<ContentHandle>> contentHandleMap_;
    mutable std::mutex mapMutex_; // 保护 contentHandleMap_ 的跨线程访问（UI/FFRT/销毁线程）
};
} // namespace LottieTurbo

#endif
