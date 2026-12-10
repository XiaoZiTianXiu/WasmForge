// Copyright Epic Games, Inc. All Rights Reserved.
// Use of this file is governed by the Unreal Engine End User License Agreement in LICENSE.txt (https://www.unrealengine.com/eula), unless a custom license from Epic governs your use.

#include "ApvDecoder.h"
#include "ApvMediaLog.h"
#include "HAL/IConsoleManager.h"
#include "Templates/UniquePtr.h"

// Tile destinations are mapped GPU upload memory, which is write-combined. The APV
// decoder writes a tile 8x8 block at a time, a quarter of a cache line per store with
// a stride jump between block rows, so every store there becomes a partial-line bus
// transaction and three quarters of the write bandwidth it consumes is wasted. With
// this enabled the decoder stages each tile component in a packed per-worker buffer
// and copies it out in one block instead, which is sequential full-line writes.
//
// Output is identical either way, so this is purely a performance choice, and it only
// pays where memory bandwidth is the constraint: measured 2.2-3.0x faster tile decode
// on a 2-channel desktop and neutral on an 8-channel server whose baseline already
// matched the desktop's staged result. Off in the decoder by default; ApvMedia opts in
// because it always writes to upload memory. Set 0 to measure the direct path.
// Latched when the decoder is created, so a change takes effect on the next clip.
static TAutoConsoleVariable<int32> CVarTmvApvStageTileOutput(
	TEXT("r.TmvMedia.ApvStageTileOutput"),
	1,
	TEXT("If 1 (default), the APV decoder stages each tile component in a packed buffer ")
	TEXT("and copies it to the destination in one block; if 0, it writes each 8x8 block ")
	TEXT("straight there. Staging avoids partial cache-line writes to write-combined ")
	TEXT("upload memory and is worth 2.2-3.0x on tile decode where memory bandwidth is ")
	TEXT("the constraint, and neutral where it is not. Output is identical either way. ")
	TEXT("Latched at decoder creation."),
	ECVF_Default);

namespace UE::ApvMedia
{
	const TCHAR* GetApvErrorString(int32 InError)
	{
		switch (InError)
		{
		case OAPV_ERR:
			return TEXT("Generic Error");
		case OAPV_ERR_INVALID_ARGUMENT:
			return TEXT("Invalid argument");
		case OAPV_ERR_OUT_OF_MEMORY:
			return TEXT("Out of memory");
		case OAPV_ERR_REACHED_MAX:
			return TEXT("reached max");
		case OAPV_ERR_UNSUPPORTED:
			return TEXT("Unsupported operation");
		case OAPV_ERR_UNEXPECTED:
			return TEXT("Unexpected error");
		case OAPV_ERR_UNSUPPORTED_COLORSPACE:
			return TEXT("Unsupported color space");
		case OAPV_ERR_MALFORMED_BITSTREAM:
			return TEXT("Malformed bitstream");
		case OAPV_ERR_OUT_OF_BS_BUF:
			return TEXT("Bitstream buffer too small");
		case OAPV_ERR_NOT_FOUND:
			return TEXT("Not found");
		case OAPV_ERR_FAILED_SYSCALL:
			return TEXT("System call failed");
		case OAPV_ERR_INVALID_PROFILE:
			return TEXT("Invalid profile");
		case OAPV_ERR_INVALID_LEVEL:
			return TEXT("Invalid level");
		case OAPV_ERR_INVALID_BAND:
			return TEXT("Invalid band");
		case OAPV_ERR_INVALID_WIDTH:
			return TEXT("Invalid width");
		case OAPV_ERR_INVALID_HEIGHT:
			return TEXT("Invalid height");
		case OAPV_ERR_INVALID_FPS:
			return TEXT("Invalid or missing frame rate");
		case OAPV_ERR_INVALID_QP:
			return TEXT("Invalid QP");
		case OAPV_ERR_INVALID_FAMILY:
			return TEXT("Invalid Family Number");
		default:
			return TEXT("Unknown error");
		}
	}

	FApvImageBitmap::FApvImageBitmap()
		: ReferenceCount(0)
	{
		FMemory::Memset(this, 0, sizeof(oapv_imgb_t));
	}

	// Adapted from imgb_create in oapv_app_util.
	oapv_imgb_t* FApvImageBitmap::Create(int InWidth, int InHeight, int InColorSpace, bool bInAllocate)
	{
		TUniquePtr<FApvImageBitmap> ImageBitmap = MakeUnique<FApvImageBitmap>();		
		if (ImageBitmap->Init(InWidth, InHeight, InColorSpace, bInAllocate))
		{
			return ImageBitmap.Release();
		}
		return nullptr;
	}

	bool FApvImageBitmap::Init(int InWidth, int InHeight, int InColorSpace, bool bInAllocate)
	{
		int bd = OAPV_CS_GET_BYTE_DEPTH(InColorSpace); /* byte unit */

		w[0] = InWidth;
		h[0] = InHeight;
		switch(OAPV_CS_GET_FORMAT(InColorSpace))
		{
		case OAPV_CF_YCBCR400:
			w[1] = w[2] = InWidth;
			h[1] = h[2] = InHeight;
			np = 1;
			break;
		case OAPV_CF_YCBCR420:
			w[1] = w[2] = (InWidth + 1) >> 1;
			h[1] = h[2] = (InHeight + 1) >> 1;
			np = 3;
			break;
		case OAPV_CF_YCBCR422:
			w[1] = w[2] = (InWidth + 1) >> 1;
			h[1] = h[2] = InHeight;
			np = 3;
			break;
		case OAPV_CF_YCBCR444:
			w[1] = w[2] = InWidth;
			h[1] = h[2] = InHeight;
			np = 3;
			break;
		case OAPV_CF_YCBCR4444:
			w[1] = w[2] = w[3] = InWidth;
			h[1] = h[2] = h[3] = InHeight;
			np = 4;
			break;
		case OAPV_CF_PLANAR2:
			w[1] = InWidth;
			h[1] = InHeight;
			np = 2;
			break;
		default:
			UE_LOGF(LogApvMedia, Error, "FApvImageBitmap: unsupported color format");
			return false;
		}

		for(int i = 0; i < np; i++)
		{
			// width and height need to be aligned to macroblock size
			aw[i] = Align(w[i], OAPV_MB_W);
			s[i] = aw[i] * bd;
			ah[i] = Align(h[i], OAPV_MB_H);
			e[i] = ah[i];

			bsize[i] = s[i] * e[i];

			if (bInAllocate)
			{
				a[i] = baddr[i] = FMemory::Malloc(bsize[i]);
				FMemory::Memset(a[i], 0, bsize[i]);	// TODO: check if we can remove this memset.
			}
		}

		cs = InColorSpace;
		addref = FApvImageBitmap::AddRef;
		getref = FApvImageBitmap::GetRef;
		release = FApvImageBitmap::Release;
		addref(this); /* increase reference count */

		return true;
	}

	
	int FApvImageBitmap::ReleaseImpl()
	{
		const int RefCount = DecRefImpl();
		if(RefCount == 0)
		{
			for(int i = 0; i < OAPV_MAX_CC; i++)
			{
				if(baddr[i])
				{
					FMemory::Free(baddr[i]);
				}
			}
				
			delete this;
		}
		return RefCount;
	}

	void* ApvMallocHandler(void* /*InUserData*/, unsigned int InSize)
	{
		return FMemory::Malloc(InSize);
	}

	void* ApvCallocHandler(void* /*InUserData*/, unsigned int InCount, unsigned int InSize)
	{
		return FMemory::MallocZeroed(static_cast<SIZE_T>(InCount) * static_cast<SIZE_T>(InSize));
	}

	void* ApvReallocHandler(void* /*InUserData*/, void* InBlock, unsigned int InSize)
	{
		return FMemory::Realloc(InBlock, InSize);
	}

	void ApvFreeHandler(void* /*InUserData*/, void* InBlock)
	{
		FMemory::Free(InBlock);
	}

	const oapv_ops_mem_t* GetApvMemoryOps()
	{
		static const oapv_ops_mem_t MemoryOps =
		{
			OAPV_OPS_MAGIC_CODE_MEM,
			ApvMallocHandler,
			ApvCallocHandler,
			ApvReallocHandler,
			ApvFreeHandler,
			nullptr
		};
		return &MemoryOps;
	}

	void ApvLogHandler(const char* message, int verbosity, void* userdata)
	{
		switch (verbosity)
		{
		case OAPV_LOG_ERROR:
			UE_LOGF(LogApvMedia, Error, "OpenApv: %ls", StringCast<TCHAR>(message).Get());
			break;
		case OAPV_LOG_WARNING:
			UE_LOGF(LogApvMedia, Warning, "OpenApv: %ls", StringCast<TCHAR>(message).Get());
			break;
		case OAPV_LOG_INFO:
			UE_LOGF(LogApvMedia, Log, "OpenApv: %ls", StringCast<TCHAR>(message).Get());
			break;
		case OAPV_LOG_DEBUG:
			UE_LOGF(LogApvMedia, Verbose, "OpenApv: %ls", StringCast<TCHAR>(message).Get());
			break;
		}
	}

	void ApvInstallLogHandler()
	{
		static bool bIsInstalled = false;
		if (!bIsInstalled)
		{
			oapv_set_logging_callback(ApvLogHandler, nullptr);
			oapv_set_logging_verbosity(OAPV_LOG_WARNING);	// Don't output stat info unless profiling or troublehsooting.
			bIsInstalled = true;	// don't call this again.

		}
	}

#if CPUPROFILERTRACE_ENABLED
	void ApvCpuTraceBegin(const char* InName, const char* InFile, int InLine)
	{
		FCpuProfilerTrace::OutputBeginDynamicEvent(InName, InFile, InLine);
	}
	
	void ApvCpuTraceEnd()
	{
		FCpuProfilerTrace::OutputEndEvent();
	}
	
	void ApvInstallCpuTraceHandlers()
	{
		static bool bIsInstalled = false;	// todo: manage this more globally.
		if (!bIsInstalled)
		{
			oapv_cputrace_callbacks_t ApvCpuTraceCallbacks;
			FMemory::Memzero(&ApvCpuTraceCallbacks, sizeof(ApvCpuTraceCallbacks));
			ApvCpuTraceCallbacks.begin_event = ApvCpuTraceBegin;
			ApvCpuTraceCallbacks.end_event = ApvCpuTraceEnd;
			if (oapv_set_cputrace_callbacks(&ApvCpuTraceCallbacks) != OAPV_OK)
			{
				UE_LOGF(LogApvMedia, Error, "ApvDecoder: Failed to install APV cpu trace callback handlers.");
			}
			bIsInstalled = true;	// Don't call this again.
		}
	}
#endif

	void InstallApvGlobalCallbacks()
	{
		ApvInstallLogHandler();
#if CPUPROFILERTRACE_ENABLED
		ApvInstallCpuTraceHandlers();
#endif
	}

	FApvDecoderContext::FApvDecoderContext(int32 InNumDecodeThreads)
	{
		oapvd_cdesc_t DecoderDescriptor;
		FMemory::Memzero(&DecoderDescriptor, sizeof(oapvd_cdesc_t));
		DecoderDescriptor.threads = InNumDecodeThreads;
		DecoderDescriptor.ops_mem = GetApvMemoryOps();
		DecoderDescriptor.stage_tile_output = CVarTmvApvStageTileOutput.GetValueOnAnyThread() != 0 ? 1 : 0;

		int Err = 0;
		did = oapvd_create(&DecoderDescriptor, &Err);
		if (did == nullptr)
		{
			UE_LOGF(LogApvMedia, Error, "ApvDecoderContext: cannot create OpenApv decoder (err=%d)", Err);
		}
		else
		{
			UE_LOGF(LogApvMedia, Log,
				"ApvDecoderContext: created OpenApv decoder (v%ls) with %d worker threads, staged tile output %ls",
				StringCast<TCHAR>(oapv_version(nullptr)).Get(), DecoderDescriptor.threads, DecoderDescriptor.stage_tile_output ? TEXT("on") : TEXT("off"));
		}
	}
		
	FApvDecoderContext::~FApvDecoderContext()
	{
		if (did != nullptr)
		{
			oapvd_delete(did);
			did = nullptr;
		}
	}
}
