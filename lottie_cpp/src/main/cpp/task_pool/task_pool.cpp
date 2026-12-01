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

#include "task_pool/task_pool.h"
#include "common/common.h"
#include <ffrt/queue.h>
#include <ffrt/task.h>
#include <ffrt/type_def.h>
#include <cxxabi.h>
#include <cstdlib>
#include <exception>
#include <typeinfo>
namespace LottieTurbo {

// 统一的安全执行封装：异常吞掉并记录日志，避免穿透 FFRT/工作线程导致 std::terminate；
// caller 为任务来源标识，便于日志定位是哪个执行入口抛出的异常
static void RunTaskSafe(const std::function<void()> &task, const char *caller)
{
    try {
        task();
    } catch (const std::exception &e) {
        // 异常消息可能包含文件路径/URL 等敏感信息，按隐私规范用 private 输出（评审 #26）；
        // 异常类型名经 __cxa_demangle 解码后输出（mangled 名可读性差且随编译器实现变化），
        // 解码失败时回退输出 mangled 名，保证任何情况下都有类型线索
        int demangleStatus = 0;
        char *demangled = abi::__cxa_demangle(typeid(e).name(), nullptr, nullptr, &demangleStatus);
        const char *typeName = (demangleStatus == 0 && demangled != nullptr) ? demangled : typeid(e).name();
        DRAWING_LOGE("TaskPool: task exception in %{public}s [%{public}s]: %{private}s", caller, typeName, e.what());
        std::free(demangled);
    } catch (...) {
        DRAWING_LOGE("TaskPool: task unknown exception in %{public}s.", caller);
    }
}
TaskPool TaskPool::instance_;

typedef struct {
    ffrt_function_header_t header;
    ffrt_function_t func;
    ffrt_function_t afterFunc;
    void *arg;
} C_FUNCTION_T;

static inline void FfrtExecFunctionWrapper(void *t)
{
    C_FUNCTION_T *f = (C_FUNCTION_T *)(t);
    if (f && f->func) {
        f->func(f->arg);
    }
}

static inline void FfrtDestroyFunctionWrapper(void *t)
{
    C_FUNCTION_T *f = (C_FUNCTION_T *)(t);
    if (f && f->afterFunc) {
        f->afterFunc(f->arg);
    }
}

#define FFRT_STATIC_ASSERT(cond, msg) int x(int static_assertion_##msg[(cond) ? 1 : -1])
ffrt_function_header_t *FfrtCreateFunctionWrapper(ffrt_function_t func, ffrt_function_t afterFunc, void *arg)
{
    FFRT_STATIC_ASSERT(sizeof(C_FUNCTION_T) <= ffrt_auto_managed_function_storage_size,
                       size_of_function_must_be_less_than_ffrt_auto_managed_function_storage_size);

    C_FUNCTION_T *f = (C_FUNCTION_T *)ffrt_alloc_auto_managed_function_storage_base(ffrt_function_kind_queue);
    f->header.exec = FfrtExecFunctionWrapper;
    f->header.destroy = FfrtDestroyFunctionWrapper;
    f->func = func;
    f->afterFunc = afterFunc;
    f->arg = arg;
    return (ffrt_function_header_t *)f;
}

void TaskPool::ExecFunction(void *data)
{
    auto asyncData = (AsyncData *)data;
    if (asyncData) {
        // FFRT 线程内异常不允许穿透到运行时（否则 std::terminate 终止进程），失败记录日志
        RunTaskSafe(asyncData->func, "ExecFunction");
    }
}

void TaskPool::AfterExecFunction(void *data)
{
    auto asyncData = (AsyncData *)(data);
    if (asyncData) {
        if (asyncData->handle) {
            ffrt_task_handle_destroy(asyncData->handle);
            asyncData->handle = nullptr;
        }
        delete asyncData;
        asyncData = nullptr;
    }
}

TaskPool::TaskPool()
{
    (void)ffrt_queue_attr_init(&queueAttr_);
    ffrt_queue_attr_set_max_concurrency(&queueAttr_, defaultMaxRunningTask_);
    queue_ = ffrt_queue_create(ffrt_queue_concurrent, queueName_.c_str(), &queueAttr_);

    serialQueue_ = ffrt_queue_create(ffrt_queue_serial, serialQueueName_.c_str(), nullptr);
}

TaskPool::~TaskPool()
{
    if (queue_ != nullptr) {
        ffrt_queue_destroy(queue_);
        queue_ = nullptr;
    }
    ffrt_queue_attr_destroy(&queueAttr_);

    if (serialQueue_ != nullptr) {
        ffrt_queue_destroy(serialQueue_);
        serialQueue_ = nullptr;
    }
}

TaskPool &TaskPool::GetInstance()
{
    return instance_;
}

void TaskPool::SetConcurrencyLevel(size_t number)
{
    if (number < 1) {
        number = 1;
    }
    if (number > maxRunningLimits_) {
        number = maxRunningLimits_;
    }
    maxRunningTask_ = number;
    ffrt_queue_attr_set_max_concurrency(&queueAttr_, maxRunningTask_);
}

TaskPoolLocal TaskPoolLocal::instance_;
TaskPoolLocal &TaskPoolLocal::GetInstance()
{
    return instance_;
}

TaskPoolLocal::TaskPoolLocal() : stop_(false)
{
    threads_ = std::thread([this] {
        while (!stop_.load()) {
            std::function<void()> task;
            {
                std::unique_lock<std::mutex> lock(mutex_);
                condition_.wait(lock, [&] { return stop_.load() || !queue_.empty(); });
                if (stop_.load() && queue_.empty()) {
                    return;
                }
                task = std::move(queue_.front());
                queue_.pop();
            }
            // 工作线程内异常不允许穿透（否则 std::terminate 终止进程），失败记录日志
            RunTaskSafe(task, "Worker");
        }
    });
}

TaskPoolLocal::~TaskPoolLocal()
{
    stop_.store(true);
    condition_.notify_one();
    if (threads_.joinable()) {
        threads_.join();
    }
}

}