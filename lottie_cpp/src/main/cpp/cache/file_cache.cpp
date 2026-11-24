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
#include "cache/file_cache.h"
#include "cache//generator_key.h"
#include "cache/memory_cache.h"
#include "common/common.h"
#include "common/number_constant.h"
#include "task_pool/task_pool.h"
#include <cstdio>
#include <dirent.h>
#include <filesystem>
#include <queue>
#include <stdexcept>
#include <sys/stat.h>

namespace LottieTurbo {
FileCache *FileCache::GetInstance(void)
{
    // C++11 局部静态指针：线程安全初始化，消除懒加载 check-then-act 竞态（SEC-M5/F8）；
    // 堆对象有意不释放（泄漏式单例）：进程退出阶段静态析构顺序不可控，
    // 后台写盘任务可能在实例析构后仍访问它，以进程回收替代析构保证生命周期覆盖全程
    static FileCache *instance = new FileCache();
    return instance;
}

FileCache::FileCache()
{
    try {
        std::filesystem::path fileCachePath = defaultFileCachePath_.c_str();
        if (!std::filesystem::exists(fileCachePath)) {
            std::filesystem::create_directories(fileCachePath);
        }
    } catch (const std::runtime_error &) {
        // 目录探测/创建失败不抛异常穿透（对齐上游），后续 Put 写盘时自然失败
    }
}

FileCache::~FileCache()
{
    // 有意泄漏的单例（static 指针指向堆对象、永不 delete）：进程退出时本析构不会执行，
    // 以进程回收兜底，规避退出期静态析构顺序不可控导致的悬垂访问；禁止自删除（原 if(delete this) 为递归栈溢出隐患）
}

bool FileCache::SetCacheSize(size_t size, size_t memorySize)
{
    maxSize_ = size;
    maxMemory_ = memorySize;
    if (size == 0 || memorySize == 0) {
        isForbidden_ = true;
    } else {
        isForbidden_ = false;
    }
    // 改变了cache大小，需要刷新下cache，推个空数据触发刷新lru
    Put("", nullptr, 0);
    return true;
}

bool FileCache::Put(const std::string &fileName, std::shared_ptr<uint8_t> data, uint64_t size)
{
    if (isForbidden_) {
        return false;
    }

    std::string key = GeneratorKey(fileName);
    if (cache_.Contain(key)) {
        return true;
    }

    // 淘汰循环：限制最多完成一轮尝试，防止尾部条目长期处于 WRITING/READING/DELETING
    // 且无条目可删时原地自旋（100% CPU 挂死）
    const size_t maxEvictAttempts = cache_.Size() + 1;
    size_t evictAttempts = 0;
    // 空容器保护：SetCacheSize(0) 或内存计数异常时防止对空缓存取尾元素（UB）。
    // 注：Size()→GetTail() 虽为两次调用，但 GetTail 在 LottieCaches 内部锁内完成
    // 非空判断与取值，空容器返回 { "", nullptr }，下方判空即覆盖并发删除窗口（评审 #3 复核结论）
    while (cache_.Size() > 0 && (currentMemory_ >= maxMemory_ || cache_.Size() >= maxSize_) &&
           evictAttempts < maxEvictAttempts) {
        evictAttempts++;
        std::shared_ptr<FileInfo> value = cache_.GetTail().second;
        if (value == nullptr) {
            break;
        }
        if (value->state == FileState::IDLE && value->fileName != "") {
            RemoveFile(value->fileName);
        }
    }
    // 循环结束后仍超限即留痕告警：无论淘汰尝试是否耗尽（评审 info）。
    // 覆盖两类场景：①条目长期处于 WRITING/READING/DELETING 导致无可淘汰项；
    // ②cache_ 已空但 currentMemory_ 账目仍超限（计数异常，恰是最需要日志的观测盲区）
    if (currentMemory_ >= maxMemory_ || cache_.Size() >= maxSize_) {
        DRAWING_LOGW("FileCache::Put: cache still over limit after evict, memory %{public}zu/%{public}zu"
                     ", entries %{public}zu/%{public}zu",
                     static_cast<size_t>(currentMemory_.load()), maxMemory_, cache_.Size(), maxSize_);
    }
    if (fileName == "") {
        return false;
    }
    std::shared_ptr<FileInfo> fileInfo = std::make_shared<FileInfo>();
    fileInfo->fileName = fileName;
    fileInfo->fileSize = size;
    fileInfo->state = FileState::WRITING;
    cache_.Put(key, fileInfo);
    currentMemory_ += size;
    // 这里可以开线程，能优化掉写文件的时间
    WriteDataToDisk(data, fileInfo);
    return true;
}

static void TaskWriteCallback(std::string path, std::shared_ptr<uint8_t> data,
                              std::shared_ptr<FileCache::FileInfo> fileInfo)
{
    FILE *fp = fopen(path.c_str(), "wb");
    if (fp == nullptr) {
        DRAWING_LOGE("TaskWriteCallback: open file failed");
        // 状态必须复位，否则条目永久卡在 WRITING，后续读取与淘汰均会被跳过
        fileInfo->state = FileCache::FileState::IDLE;
        return;
    }
    uint64_t length = fwrite(data.get(), sizeof(char), fileInfo->fileSize, fp);

    if (fclose(fp) != 0) {
        DRAWING_LOGE("TaskWriteCallback: Failed to close file: %{public}s", path.c_str());
        // 虽然文件关闭失败，但数据已读取，可以继续处理
    }
    fp = nullptr;
    if (length != fileInfo->fileSize) {
        DRAWING_LOGE("TaskWriteCallback: write file failed");
        // 同上，失败路径必须复位状态，避免条目永久卡在 WRITING
        fileInfo->state = FileCache::FileState::IDLE;
        return;
    }
    fileInfo->state = FileCache::FileState::IDLE;
}

bool FileCache::WriteDataToDisk(std::shared_ptr<uint8_t> data, std::shared_ptr<FileInfo> fileInfo)
{
    std::string key = GeneratorKey(fileInfo->fileName);
    std::string path = defaultFileCachePath_ + key;
    TaskPool::GetInstance().PushTask(ffrt_queue_priority_low, TaskWriteCallback, path, data, fileInfo);
    return true;
}

std::pair<std::shared_ptr<uint8_t>, uint32_t> FileCache::GetFileData(std::string &fileName)
{
    if (isForbidden_) {
        return std::make_pair(nullptr, 0);
    }

    std::string key = GeneratorKey(fileName);
    if (!cache_.Contain(key)) {
        return std::make_pair(nullptr, 0);
    }

    std::string path = defaultFileCachePath_ + key;
    std::shared_ptr<FileInfo> info = cache_.Get(key);
    // Contain→Get 两步非原子（评审 #3）：并发 RemoveFile/淘汰可在两步之间删除条目，
    // Get 返回 nullptr 时不得解引用 info->state
    if (info == nullptr) {
        return std::make_pair(nullptr, 0);
    }
    if (info->state == FileState::WRITING || info->state == FileState::DELETING) {
        return std::make_pair(nullptr, 0);
    }
    // 读取分配的校验与 nothrow 分配前置到状态机变更（READING/count++）之前：
    // 失败路径不触碰状态，条目不会卡死（评审 #1，修复与 TaskWriteCallback 同类的状态机漏洞）
    if (info->fileSize == 0) {
        // 0kb 文件是下载失败或写失败的残留，保留原有清理语义（此时尚未进入 READING，
        // RemoveFile 的状态检查可通过），避免脏文件永久滞留在缓存目录
        RemoveFile(fileName);
        return std::make_pair(nullptr, 0);
    }
    // 上限定为 128MB（常量名沿用 JSON 语义的历史命名）：实际为全部缓存文件类型的
    // 单次读取分配上限（当前缓存仅存动画 JSON），后续若接入图片等资源缓存，
    // 该上限同样适用，届时可更名为 MAX_CACHE_FILE_SIZE_BYTES（评审 info）
    if (info->fileSize > MAX_JSON_SIZE_BYTES) {
        DRAWING_LOGE("FileCache::GetFileData: file size exceeds limit: %{public}llu",
                     static_cast<unsigned long long>(info->fileSize));
        return std::make_pair(nullptr, 0);
    }
    uint8_t *buffer = new (std::nothrow) uint8_t[info->fileSize];
    if (buffer == nullptr) {
        DRAWING_LOGE("FileCache::GetFileData: alloc buffer failed.");
        return std::make_pair(nullptr, 0);
    }
    std::shared_ptr<uint8_t> ptr(buffer, [](uint8_t *buffer) {
        delete[] buffer;
        buffer = nullptr;
    });

    info->state = FileState::READING;
    info->count++;
    FILE *fp = fopen(path.c_str(), "rb");
    if (fp == nullptr) {
        // 失败路径回退读取状态与计数（与成功路径的复位口径一致），避免条目永久卡死 READING
        info->count--;
        if (info->count <= 0) {
            info->state = FileState::IDLE;
        }
        return std::make_pair(nullptr, 0);
    }
    uint64_t length = fread(buffer, sizeof(uint8_t), info->fileSize, fp);
    if (fclose(fp) != 0) {
        DRAWING_LOGE("FileCache::GetFileData: Failed to close file: %s", path.c_str());
        // 虽然文件关闭失败，但数据已读取，可以继续处理
    }
    fp = nullptr;
    if (length != info->fileSize) {
         // 处理部分读取或失败：同样回退状态与计数，避免条目永久卡死 READING
        DRAWING_LOGE("FileCache::GetFileData: Read file went wrong!");
        info->count--;
        if (info->count <= 0) {
            info->state = FileState::IDLE;
        }
        return std::make_pair(nullptr, 0);
    }
    info->count--;
    if (info->count <= 0) {
        info->state = FileState::IDLE;
    }

    auto memoryPtr = std::make_shared<MemoryCache::LottieDataInfo>();
    memoryPtr->fileSize = info->fileSize;
    memoryPtr->data = ptr;
    memoryPtr->mark = info->mark;
    MemoryCache::GetInstance()->Put(info->fileName, std::move(memoryPtr));
    return std::make_pair(ptr, info->fileSize);
}

// 缓存键白名单校验：磁盘缓存文件名由 GeneratorKey 生成，恒为 SHA256
// 十六进制（64 位小写）。回退分支只允许此类键进入路径拼接，
// 拒绝携带路径成分（'/'、'..' 等）的外部输入逃逸缓存目录（SEC-M6 纵深防御）
// 缓存键契约：GeneratorKey（generator_key.cpp）恒定输出 64 位小写十六进制 SHA256。
// 本白名单与该契约强耦合：若 GeneratorKey 的输出格式变化，此处放行规则需同步调整，
// 否则历史缓存条目将被误判为非法而跳过状态检查（删除路径静默失效）。
static bool IsPlainCacheKey(const std::string &key)
{
    if (key.size() != 64) {
        return false;
    }
    for (char c : key) {
        if (!((c >= '0' && c <= '9') || (c >= 'a' && c <= 'f'))) {
            return false;
        }
    }
    return true;
}

bool FileCache::RemoveFile(std::string &fileName)
{
    if (isForbidden_) {
        return false;
    }

    std::string key = GeneratorKey(fileName);
    if (!cache_.Contain(key)) {
        // 这里如果非空，说明这个文件是之前内存缓存的文件,因为初始化读取目录的文件是没有原本的fileName的,只能读取key
        // 回退键必须是合法缓存键格式（64 位十六进制）方可拼路径，防止路径穿越删除任意文件
        if (!IsPlainCacheKey(fileName) || !cache_.Contain(fileName)) {
            return true;
        }
        key = fileName;
    }
    std::shared_ptr<FileInfo> info = cache_.Get(key);
    // Contain→Get 窗口内条目被并发删除：键已不在表中，目标已达成，
    // 与「键不存在」分支统一按成功返回 true，避免调用方把幂等结果误判为失败
    if (info == nullptr) {
        return true;
    }
    if (info->state == FileState::WRITING || info->state == FileState::READING) {
        return false;
    }
    if (info->state == FileState::DELETING) {
        return true;
    }

    std::string path = defaultFileCachePath_ + key;
    info->state = FileState::DELETING;
    try {
        std::filesystem::remove(path);
    } catch (const std::runtime_error &) {
        // filesystem 异常（权限/IO 错误）不得穿透 extern "C" 边界；继续完成缓存表项清理
    }
    currentMemory_ -= info->fileSize;
    cache_.Remove(key);
    return true;
}

bool FileCache::RemoveAllFile(void)
{
    if (isForbidden_) {
        return false;
    }
    int count = 0;
    int max = cache_.Size();
    std::shared_ptr<FileInfo> info = nullptr;
    while ((info = cache_.GetTail().second) != nullptr && count < max) {
        RemoveFile(info->fileName);
        count++;
    }
    return true;
}

void FileCache::InitFileCache()
{
    if (isInitCache_) {
        return;
    }
    struct dirent *entry;
    struct stat statbuf;
    // RAII 管理目录句柄：任何退出路径（含未来新增的提前返回/异常）都能释放
    std::unique_ptr<DIR, int (*)(DIR *)> dirGuard(opendir(defaultFileCachePath_.c_str()), closedir);
    if (dirGuard.get() == nullptr) {
        return;
    }
    while ((entry = readdir(dirGuard.get())) != nullptr) {
        if (stat((defaultFileCachePath_ + entry->d_name).c_str(), &statbuf) == -1) {
            continue;
        }
        if (S_ISDIR(statbuf.st_mode)) {
            continue;
        }
        std::string key = entry->d_name;
        std::shared_ptr<FileInfo> info = std::make_shared<FileInfo>();
        info->fileName = entry->d_name;
        info->state = FileState::IDLE;
        info->fileSize = statbuf.st_size;
        info->mark = true;
        cache_.Put(key, info);
        currentMemory_ += info->fileSize;
        MemoryCache::GetInstance()->ReadMemoryFromFileCache(info);
    }
    // 目录句柄由 dirGuard RAII 释放（closedir 作为删除器）
    isInitCache_ = true;
}
const std::string FileCache::GetFileCachePath() const
{
    return defaultFileCachePath_;
}
const std::string FileCache::GetTmpDirectoryPath() const
{
    return defaultTempPath_;
}
void FileCache::DeleteTempDir(std::string tmpDir)
{
    if (tmpDir.empty()) {
        // 空路径无对应临时目录，直接返回（避免对缓存根目录误操作）
        return;
    }
    std::lock_guard<std::mutex> lock(tmpDirMutex_);
    auto it = tmpDirRecods.find(tmpDir);
    if (it == tmpDirRecods.end()) {
        return;
    }
    if (it->second > 1) {
        it->second--;
        return;
    }
    // 引用计数归零：目录的物理删除必须在锁内完成。若移到锁外，
    // 窗口期内其它线程可经 AddTempDir 对同目录重新插入计数并开始使用该目录，
    // 随后的删除会把使用中的临时目录连同资源整体移除（TOCTOU），破坏引用计数保护语义；
    // 临时目录小且清理低频，锁内文件 IO 的开销可接受
    tmpDirRecods.erase(it);
    try {
        std::filesystem::remove_all(tmpDir);
    } catch (const std::runtime_error &) {
        // 忽略清理失败（对齐上游），残留目录留待下次清理
    }
}
void FileCache::AddTempDir(std::string tmpDir)
{
    std::lock_guard<std::mutex> lock(tmpDirMutex_);
    auto it = tmpDirRecods.find(tmpDir);
    if (it == tmpDirRecods.end()) {
        tmpDirRecods.insert({tmpDir, 1});
    } else {
        it->second++;
    }
}

bool FileCache::IsExistTempDir(std::string tmpDir)
{
    std::lock_guard<std::mutex> lock(tmpDirMutex_);
    auto it = tmpDirRecods.find(tmpDir);
    if (it == tmpDirRecods.end()) {
        return false;
    }
    return true;
}

void FileCache::ClearTmpFile()
{
    // 这里提供清除临时文件的接口，避免异常退出时，没有及时清理文件，导致越积越多
    // 如果在动画正在使用资源文件时调用，会被系统函数abort，确保没有动画渲染时调用
    try {
        if (std::filesystem::exists(FileCache::GetInstance()->GetTmpDirectoryPath())) {
            std::filesystem::remove_all(FileCache::GetInstance()->GetTmpDirectoryPath());
        }
    } catch (const std::runtime_error &) {
        // filesystem 异常不得穿透 extern "C" 边界（对齐上游 TempdirClearCallback 模式）
    }
}

}