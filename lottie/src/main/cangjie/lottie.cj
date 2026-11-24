package lottie
import std.collection.ArrayList

// 渲染位图输出上限：64M 像素（RGBA 每像素 4 字节，共 256MiB），
// 与 C 侧 init.cpp renderToImage 的位图内存上限（256MiB）保持一致
const MAX_RENDER_PIXELS: Int64 = 64 * 1024 * 1024

public class LottieSource {

    public func play(lottieId!: String = ""): Unit {
        unsafe {
            let str = LibC.mallocCString(lottieId)
            lottiePlay(str)
            LibC.free(str)
        }
    }

    public func pause(lottieId!: String = ""): Unit {
        unsafe {
            let str = LibC.mallocCString(lottieId)
            lottiePause(str)
            LibC.free(str)
        }
    }

    public func stop(lottieId!: String = ""): Unit {
        unsafe {
            let str = LibC.mallocCString(lottieId)
            lottieStop(str)
            LibC.free(str)
        }
    }

    public func setSpeed(speed: Float64,lottieId!: String = ""): Unit {
        unsafe {
            let str = LibC.mallocCString(lottieId)
            lottieSetSpeed(speed,str)
            LibC.free(str)
        }
    }

    //AnimationDirection 先使用Float64代替
    public func setDirection(direction: Float64,lottieId!: String = ""): Unit {
        unsafe {
            let str = LibC.mallocCString(lottieId)
            lottieSetDirection(direction,str)
            LibC.free(str)
        }
    }

    public func togglePause(lottieId!: String = ""): Unit {
        unsafe {
            let str = LibC.mallocCString(lottieId)
            lottieTogglePause(str)
            LibC.free(str)
        }
    }

    public func destroy(lottieId!: String = ""): Unit {
        unsafe {
            let str = LibC.mallocCString(lottieId)
            lottieDestroy(str)
            LibC.free(str)
        }
    }

    public func setFrameRate(frameRate: Float64): Unit {
        unsafe {
            lottieSetFrameRate(frameRate)
        }
    }

    public func clearFileCache(url!: String = ""): Unit {
        unsafe {
            let str = LibC.mallocCString(url)
            lottieClearFileCache(str)
            LibC.free(str)
        }
    }

    public func resizeFileCache(size: Int64, capacity: Int64): Unit {
        unsafe {
            lottieResizeFileCache(size,capacity)
        }
    }

    public func resizeCache(size: Int64, capacity: Int64): Unit {
        unsafe {
            lottieResizeCache(size,capacity)
        }
    }

    public func clearCache(): Unit {
        unsafe {
            lottieClearCache()
        }
    }

    public func removeCache(lottieId: String): Unit {
        unsafe {
            let str = LibC.mallocCString(lottieId)
            lottieRemoveCache(str)
            LibC.free(str)
        }
    }


    public func renderToImage(lottie: String,frameNum: Float64, width: Float64, height: Float64): Array<UInt8> {
        unsafe {
            let str = LibC.mallocCString(lottie)
            // try/finally 统一释放口径（与 reload/createNativeRoot/setId 对齐，语句式嵌套同 createNativeRoot）：
            // 释放逻辑不依赖「FFI 调用永不抛异常」的隐含假设
            try {
                let src = renderToImage(str,frameNum,width,height)
                // C 侧参数校验失败/渲染失败时返回 {NULL, 0}，直接返回空数组；
                // 空指针分支无需释放（避免 free(NULL) 冗余调用），仅有效指针在异常上限分支释放
                if (src.data.isNull()) {
                    return Array<UInt8>()
                }
                if (src.size <= 0) {
                    LibC.free(src.data)
                    return Array<UInt8>()
                }
                // 限制输出数组不超过 MAX_RENDER_PIXELS 像素（256MiB，与 C 侧上限一致），
                // 防止异常大图导致仓颉侧分配失败崩溃
                if (src.size > MAX_RENDER_PIXELS) {
                    LibC.free(src.data)
                    return Array<UInt8>()
                }
                // 异常安全：Array 分配（最大 256MiB）与像素拷贝可能抛出异常（如内存不足），
                // 任何退出路径都必须释放原生位图，否则单次失败泄漏最多 256MiB（issue #78 要求 try/finally）
                try {
                    let results: Array<UInt8> = Array<UInt8>(src.size * 4,repeat: 0)
                    for (i in 0..src.size) {
                        let data = src.data.read(i)

                        results[i*4] = UInt8(data & 0xFF)
                        results[i*4 + 1] = UInt8((data >> 8) & 0xFF )
                        results[i*4 + 2] = UInt8((data >> 16) & 0xFF )
                        results[i*4 + 3] = UInt8((data >> 24) & 0xFF )

                    }
                    return results
                } finally {
                    LibC.free(src.data)
                }
            } finally {
                LibC.free(str)
            }
        }
    }


}

@FastNative
foreign {

    func lottiePlay(lottieId: CString): Unit
    func lottiePause(lottieId: CString): Unit
    func lottieStop(lottieId: CString): Unit
    func lottieSetSpeed(speed: Float64,lottieId: CString): Unit
    func lottieSetDirection(direction: Float64,lottieId: CString): Unit
    func lottieTogglePause(lottieId: CString): Unit
//    func HandleDisposeLottieNode(lottieId: CString): Unit

    func lottieDestroy(lottieId: CString): Unit
    func lottieSetFrameRate(frameRate: Float64): Unit
    func lottieResizeFileCache(size: Int64, capacity: Int64): Unit
    func lottieResizeCache(size: Int64, capacity: Int64): Unit
    func lottieClearFileCache(url: CString): Unit
    func lottieClearCache(): Unit
    func lottieRemoveCache(lottieId: CString): Unit
    func LottieSetVisible(lottieId: CString, visible: Bool): Unit
    func renderToImage(lottie: CString,frameNum: Float64, width: Float64, height: Float64): ArrayBuffer
}

@C // see ffi_define_struct.h
public struct ArrayBuffer {
    public let data: CPointer<UInt32>
    public let size: Int64

     public init(data: CPointer<UInt32>, size: Int64) {
        this.data = data
        this.size = size
    }
}