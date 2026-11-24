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
#include "dataManager/data_parse.h"
#include "boundscheck/securec.h"
#include "dataManager//data_manager.h"
#include "cache/file_cache.h"
#include "cache/generator_key.h"
#include "cache/memory_cache.h"
#include "common/common.h"
#include "common/number_constant.h"
#include "rlottie/src/lottie/zip/zip.h"
#include <filesystem>
#include <resourcemanager/ohresmgr.h>
#include <sys/stat.h>

namespace LottieTurbo {

JsonData::JsonData()
{
    std::filesystem::path tmpPath = FileCache::GetInstance()->GetTmpDirectoryPath().c_str();
    if (!std::filesystem::exists(tmpPath)) {
        std::filesystem::create_directories(tmpPath);
    }
}

bool JsonData::CheckIsZipHead(std::shared_ptr<uint8_t> data)
{
    const int head[] = {0x50, 0x4B, 0x03, 0x04};
    int size = sizeof(head) / sizeof(head[0]);
    for (int i = 0; i < size; i++) {
        if (data.get()[i] != head[i]) {
            return false;
        }
    }
    return true;
}

bool JsonData::GetMemoryData()
{
    // 如果内存缓存有，直接取内存数据
    auto memoryData = MemoryCache::GetInstance()->GetData(key_, true);
    if (memoryData != nullptr) {
        size_ = memoryData->fileSize;
        jsonData_ = memoryData->data;
        resourcePath_ = memoryData->fileResourcePath;
        return true;
    }
    return false;
}

bool JsonData::SaveDataToMemory()
{
    if (!useCache_) {
        return false;
    }
    // 缓存数据到内存
    auto dataInfo = std::make_shared<MemoryCache::LottieDataInfo>();
    dataInfo->fileSize = size_;
    dataInfo->data = jsonData_;
    dataInfo->mark = true;
    MemoryCache::GetInstance()->Put(key_, dataInfo);
    return true;
}

// MAX_JSON_SIZE_BYTES 已上移至 common/number_constant.h（缓存读取路径共用，issue #79）

/*
 * 预扫描 zip 流中全部条目的声明尺寸，存在超过分配上限的条目时返回 true。
 * zip_stream_extract 会把所有条目落盘解压，仅靠 ExtractJsonFromZip 内的尺寸检查
 * 拦不住超大条目对磁盘的消耗，须在落盘之前拒绝（评审意见 #2，issue #79）。
 * 防护覆盖两类 zip 炸弹：单条目超限（>128MB），以及多条目总量超限
 * （如 100×100MB：单条目均通过但解压总量可写满磁盘，须累计声明尺寸做总预算）。
 */
static bool HasOversizedZipEntry(const uint8_t *data, uint64_t size)
{
    ::zip_t *zip = ::zip_stream_open(reinterpret_cast<const char *>(data), size, 0, 'r');
    if (zip == nullptr) {
        // 无法解析的流交由后续正常解析路径报错，不在此处拦截
        return false;
    }
    bool oversize = false;
    const int total = ::zip_entries_total(zip);
    // 条目数上限与总解压预算（评审 #2/#30：单条目限制不足以防多条目炸弹；
    // 预算常量与 JSON 单条目上限解耦，见 common/number_constant.h）
    if (total > MAX_ZIP_ENTRY_COUNT) {
        oversize = true;
    } else {
        uint64_t totalUncompressed = 0;
        for (int i = 0; i < total; i++) {
            if (::zip_entry_openbyindex(zip, i) < 0) {
                continue;
            }
            const uint64_t entrySize = ::zip_entry_size(zip);
            ::zip_entry_close(zip);
            // 单条目独立上限 + 累加前防溢出（评审 info）：两个声明尺寸接近 2^63 的畸形条目
            // 可使 uint64 累加回绕，从而绕过总预算检查（声明尺寸来自不可信 zip 头）
            if (entrySize > MAX_ZIP_TOTAL_UNCOMPRESSED_BYTES ||
                entrySize > MAX_ZIP_TOTAL_UNCOMPRESSED_BYTES - totalUncompressed) {
                oversize = true;
                break;
            }
            totalUncompressed += entrySize;
        }
    }
    ::zip_close(zip);
    return oversize;
}

bool JsonData::ExtractJsonFromZip(const std::string& tmpPath, uint8_t*& data, uint64_t& bytes)
{
    ::zip_t *zip = ::zip_stream_open((char *)jsonData_.get(), size_, 0, 'r');
    if (zip == nullptr) {
        // 打开失败直接返回，避免 zip_entries_total(nullptr) 空指针解引用
        return false;
    }
    int total = ::zip_entries_total(zip);
    bool flag = false;

    for (int i = 0; i < total; i++) {
        if (::zip_entry_openbyindex(zip, i) < 0) {
            continue;
        }
        std::string name = ::zip_entry_name(zip);
        int ret = name.find("MACOS");
        if (ret >= 0) {
            continue;
        }
        ret = name.find(".json");
        if (ret < 0) {
            continue;
        }
        size_t size = ::zip_entry_size(zip);
        if (size == 0 || size > MAX_JSON_SIZE_BYTES) {
            // 空条目或声明尺寸超上限（zip 炸弹防护），先复位 entry 状态再跳过该条目
            ::zip_entry_close(zip);
            continue;
        }
        // zip_entry_read 由库内部分配缓冲区（miniz 的 MZ_MALLOC），
        // 返回的 data 必须用 free 释放；此处不得预分配 new[]，否则分配器错配
        ssize_t bytesRead = ::zip_entry_read(zip, (void **)&data, &size);
        if (bytesRead < 0 || data == nullptr) {
            // 解包失败，先复位 entry 状态再尝试下一个条目（open 后未 close 会污染 miniz 内部状态）
            bytes = 0;
            ::zip_entry_close(zip);
            continue;
        }
        bytes = static_cast<uint64_t>(bytesRead);
        int index = name.find_last_of("/");
        resourcePath_ = tmpPath;
        int j;
        for (j = 0; j < index; j++) {
            resourcePath_ += name[j];
        }
        if (j >= index) {
            resourcePath_ += "/";
        }
        ::zip_entry_close(zip);
        flag = true;
        break;
    }
    ::zip_close(zip);
    return flag;
}

std::pair<std::shared_ptr<uint8_t>, uint64_t> JsonData::GetData()
{
    const int minSize = 4;
    uint8_t *data = nullptr;
    uint64_t bytes = 0;
    if (size_ < minSize) {
        return std::pair<std::shared_ptr<uint8_t>, uint64_t>(jsonData_, size_);
    }
    if (CheckIsZipHead(jsonData_) && resourcePath_ == "") {
        std::string tmp = FileCache::GetInstance()->GetTmpDirectoryPath() + key_ + "/";
        if (!FileCache::GetInstance()->IsExistTempDir(tmp)) {
            // 落盘解压前预扫描全部条目的声明尺寸：超大条目（zip 炸弹）在写盘前拒绝
            if (HasOversizedZipEntry(jsonData_.get(), size_)) {
                DRAWING_LOGE("JsonData::GetData: zip entry size exceeds limit, refuse to extract.");
                return std::pair<std::shared_ptr<uint8_t>, uint64_t>(jsonData_, size_);
            }
            ::zip_stream_extract((char *)jsonData_.get(), size_, tmp.c_str(), nullptr, nullptr);
        }
        FileCache::GetInstance()->AddTempDir(tmp);
        filePath_ = tmp;
        if (ExtractJsonFromZip(tmp, data, bytes)) {
            // zip_entry_read 分配的缓冲区由 miniz MZ_MALLOC 创建，必须用 free 释放
            std::shared_ptr<uint8_t> ptr(data, [](uint8_t *data) { free(data); });
            return std::pair<std::shared_ptr<uint8_t>, uint64_t>(std::move(ptr), bytes);
        }
    }
    return std::pair<std::shared_ptr<uint8_t>, uint64_t>(jsonData_, size_);
}

std::string JsonData::GetResourcePath()
{
    return resourcePath_;
}

std::string JsonData::GetFilePath()
{
    return filePath_;
}

void JsonData::SetUseCache(bool useCache)
{
    useCache_ = useCache;
}

bool CommonParse::Resolve()
{
    if (type_ != ResourcesType::COMMON) {
        return false;
    }
    if (useCache_ && GetMemoryData()) {
        return true;
    }
    if (LoadJsonFromCommon()) {
        SaveDataToMemory();
        return true;
    }
    return false;
}

CommonParse::CommonParse(std::string path)
{
    path_ = path;
    type_ = ResourcesType::COMMON;
    key_ = GeneratorKey(path_);
}

CommonParse::~CommonParse()
{
}

bool CommonParse::LoadJsonFromCommon()
{
    int ret = path_.find("/data/storage");
    if (ret == 0) {
        return LoadJsonFromSandbox();
    }
    return LoadJsonFromNetwork();
}

bool CommonParse::LoadJsonFromSandbox()
{
    struct stat fileStat;
    int ret = stat(path_.c_str(), &fileStat);
    if (ret == -1) {
        return false;
    }

    FILE *fd = fopen(path_.c_str(), "r");
    if (fd == nullptr) {
        return false;
    }

    if (fileStat.st_size <= 0 || static_cast<uint64_t>(fileStat.st_size) > MAX_JSON_SIZE_BYTES) {
        // 空文件或超过分配上限，避免超大文件导致 bad_alloc 崩溃
        fclose(fd);
        fd = nullptr;
        return false;
    }
    // nothrow 分配：失败时不再让 bad_alloc 穿透（对齐本补丁避免分配崩溃的目标），按解析失败处理
    uint8_t *buffer = new (std::nothrow) uint8_t[(fileStat.st_size + 1) * sizeof(uint8_t)];
    if (buffer == nullptr) {
        DRAWING_LOGE("CommonParse::LoadJsonFromSandbox: alloc buffer failed.");
        // 分配失败路径同样必须释放文件句柄，否则反复触发会耗尽 fd（评审意见 #3）
        fclose(fd);
        fd = nullptr;
        return false;
    }
    uint64_t length = fread(buffer, sizeof(uint8_t), fileStat.st_size, fd);
    if (fclose(fd) != 0) {
        // 由于文件数据已经读取完成，即使关闭失败也不影响后续逻辑，所以记录错误并继续执行是合理的
        DRAWING_LOGE("CommonParse::LoadJsonFromSandbox: File close error for %{public}s", path_.c_str());
    }
    fd = nullptr;
    if (length == fileStat.st_size) {
        buffer[length] = 0;
    } else {
        // 处理部分读取或失败
        DRAWING_LOGE("CommonParse::LoadJsonFromSandbox: Read file went wrong!");
        delete [] buffer;
        return false;
    }
    std::shared_ptr<uint8_t> ptr(buffer, [](uint8_t *data) {
        delete[] data;
        data = nullptr;
    });
    jsonData_ = std::move(ptr);
    size_ = length;
    return true;
}

bool CommonParse::LoadJsonFromNetwork()
{
    // 如果本地有文件緩存，直接从缓存中读取
    if (useCache_) {
        // 如果本地有文件緩存，直接从缓存中读取
        auto fileData = FileCache::GetInstance()->GetFileData(path_);
        if (fileData.second > 0) {
            size_ = fileData.second;
            jsonData_ = std::move(fileData.first);
            return true;
        }
    }

    FileDownload fileDownload;
    std::shared_ptr<uint8_t> jsonData{nullptr};
    size_t size;
    auto exec = [&jsonData, &size](Rcp_Response *data) {
        if (!data || !data->body.buffer || data->body.length == 0) {
            return;
        }
        if (data->body.length > MAX_JSON_SIZE_BYTES) {
            // 响应体超过分配上限，放弃本次下载，避免 bad_alloc 崩溃
            DRAWING_LOGE("CommonParse::LoadJsonFromNetwork: response body too large (%{public}llu)",
                static_cast<unsigned long long>(data->body.length));
            return;
        }
        // nothrow 分配：失败时不让 bad_alloc 穿透 RCP 回调线程，直接放弃本次下载
        uint8_t *buffer = new (std::nothrow) uint8_t[data->body.length];
        if (!buffer) {
            return;
        }
        errno_t result = memcpy_s(buffer, data->body.length, data->body.buffer, data->body.length);
        std::shared_ptr<uint8_t> ptr(buffer, [](uint8_t *buf) {
            delete[] buf;
            buf = nullptr;
        });
        if (result != 0) {
            DRAWING_LOGE("CommonParse::LoadJsonFromNetwork: memcpy_s failed (error %d)", result);
            return;
        }
        jsonData = std::move(ptr);
        size = data->body.length;
    };
    fileDownload.Start(path_, exec);
    fileDownload.Sync();
    if (jsonData != nullptr && size > 0) {
        size_ = size;
        jsonData_ = std::move(jsonData);
        FileCache::GetInstance()->Put(path_, jsonData_, size_);
        return true;
    }
    return false;
}

bool ResourceParse::Resolve()
{
    if (type_ != ResourcesType::RESOURCE) {
        return false;
    }
    if (GetMemoryData()) {
        return true;
    }
    if (LoadJsonFromResource()) {
        SaveDataToMemory();
        return true;
    }
    return false;
}

ResourceParse::ResourceParse(Resource resource, std::shared_ptr<NativeResourceManager> resourceManager)
{
    resource_ = resource;
    type_ = ResourcesType::RESOURCE;
    resourceManager_ = resourceManager;
    std::string keyStr = resource_.moduleName;
    keyStr += resource_.bundleName;
    keyStr += std::to_string(resource_.number);
    keyStr += std::to_string(resource_.id);
    keyStr += resource_.params;
    key_ = GeneratorKey(keyStr);
}

ResourceParse::~ResourceParse()
{
}

bool ResourceParse::LoadJsonFromResource()
{
    // errCode 必须初始化：resource_.id != -1 时下方第一个分支被跳过，
    // 否则会读取未初始化值决定控制流
    ResourceManager_ErrorCode errCode = ResourceManager_ErrorCode::ERROR_CODE_RES_ID_NOT_FOUND;
    uint8_t *buffer = nullptr;
    uint64_t length = 0;
    if (resourceManager_ == nullptr) {
        return false;
    }

    if (resource_.id == -1) {
        errCode = LoadJsonFromOtherModule(&buffer, length);
    }

    if (errCode != ResourceManager_ErrorCode::SUCCESS) {
        errCode = LoadJsonFromRawfile(&buffer, length);
    }
    std::shared_ptr<uint8_t> ptr(buffer, [](uint8_t *data) {
        free(data);
        data = nullptr;
    });

    if (errCode == ResourceManager_ErrorCode::SUCCESS && length > 0) {
        size_ = length;
        jsonData_ = std::move(ptr);
        return true;
    }
    return false;
}

ResourceManager_ErrorCode ResourceParse::LoadJsonFromOtherModule(uint8_t **buffer, uint64_t &length)
{
    const char *params = resource_.params.c_str();
    const size_t maxFileNameLength = 512;
    char fileName[maxFileNameLength] = {0};
    size_t fileLength = -1;
    size_t index = 0;
    // [modeule].xxx.json, 目前目录结构要求的格式
    for (int i = resource_.params.size() - 1; i >= 0; i--) {
        if (params[i] == ']') {
            index = i + 1 + 1;
            break;
        }
    }
    for (int i = index; i < resource_.params.size(); i++) {
        fileName[++fileLength] = params[i];
    }
    fileName[++fileLength] = 0;
    resource_.params = fileName;
    return LoadJsonFromRawfile(buffer, length);
}

ResourceManager_ErrorCode ResourceParse::LoadJsonFromRawfile(uint8_t **buffer, uint64_t &length)
{
    RawFile64 *rFile = OH_ResourceManager_OpenRawFile64(resourceManager_.get(), resource_.params.c_str());
    length = 0;
    if (rFile != nullptr) {
        uint64_t len = OH_ResourceManager_GetRawFileRemainingLength64(rFile);
        if (*buffer == nullptr) {
            *buffer = (uint8_t *)malloc((len + 1) * sizeof(uint8_t));
        }
        length = OH_ResourceManager_ReadRawFile64(rFile, *buffer, len);
        (*buffer)[length] = 0;
        OH_ResourceManager_CloseRawFile64(rFile);
        rFile = nullptr;
        if (length > 0) {
            return ResourceManager_ErrorCode::SUCCESS;
        }
    }
    return ResourceManager_ErrorCode::ERROR_CODE_RES_ID_NOT_FOUND;
}

FileDownload::FileDownload()
{
    uint32_t errCode = 0;
    rcpSession_ = HMS_Rcp_CreateSession(NULL, &errCode);
}

FileDownload::~FileDownload()
{
    Sync();
    if (rcpSession_ != nullptr) {
        HMS_Rcp_CloseSession(&rcpSession_);
        rcpSession_ = nullptr;
    }
}

bool FileDownload::Start(std::string url, std::function<void(Rcp_Response *)> func)
{
    CallbackData *callbackData = new CallbackData;
    callbackData->promise = new std::promise<std::string>();
    callbackData->func = func;
    callbackData->request = HMS_Rcp_CreateRequest(url.c_str());
    if (callbackData->request == nullptr || rcpSession_ == nullptr) {
        // 会话或请求创建失败：置位 promise 后入队，避免 Sync() 永久阻塞
        DRAWING_LOGE("FileDownload::Start: create session/request failed.");
        try {
            callbackData->promise->set_value("error");
        } catch (...) {
        }
        queque_.push(callbackData);
        return false;
    }
    callbackData->request->method = RCP_METHOD_GET;
    queque_.push(callbackData);
    // 这里不能使用局部变量，该函数为非阻塞的，考虑将地址给到callbackdata里面，后续等操作完后回收内存
    Rcp_ResponseCallbackObject *cobject = new Rcp_ResponseCallbackObject;
    cobject->callback = ResponseCallback;
    cobject->usrCtx = callbackData;
    callbackData->callbackObject = cobject;
    if (HMS_Rcp_Fetch(rcpSession_, callbackData->request, cobject) != 0) {
        // 同步失败时回调不会触发，置位 promise 避免 Sync() 永久阻塞
        DRAWING_LOGE("FileDownload::Start: HMS_Rcp_Fetch failed.");
        try {
            callbackData->promise->set_value("error");
        } catch (...) {
        }
        return false;
    }
    return true;
}

void FileDownload::ResponseCallback(void *usrCtx, Rcp_Response *response, uint32_t errCode)
{
    CallbackData *callbackData = reinterpret_cast<CallbackData *>(usrCtx);
    if (callbackData == nullptr) {
        return;
    }
    if (response != nullptr) {
        try {
            callbackData->func(response);
        } catch (...) {
            // 回调内异常不允许穿透到 RCP 线程（否则 std::terminate）
            DRAWING_LOGE("FileDownload::ResponseCallback: exception in download callback.");
        }
        response->destroyResponse(response);
    }
    try {
        callbackData->promise->set_value("ok");
    } catch (...) {
        // promise 已在同步失败路径被置位，忽略重复置位
    }
}

bool FileDownload::Sync()
{
    while (!queque_.empty()) {
        auto top = queque_.front();
        queque_.pop();
        top->promise->get_future().get();
        if (top->request != nullptr) {
            HMS_Rcp_DestroyRequest(top->request);
        }
        delete top->promise;
        top->promise = nullptr;

        delete top->callbackObject;
        top->callbackObject = nullptr;

        delete top;
        top = nullptr;
    }
    return true;
}
}