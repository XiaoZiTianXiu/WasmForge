// Copyright Epic Games, Inc. All Rights Reserved.
// Use of this file is governed by the Unreal Engine End User License Agreement in LICENSE.txt (https://www.unrealengine.com/eula), unless a custom license from Epic governs your use.

#include "SharedMemoryMediaPlatformMetal.h"

#include "Containers/Map.h"
#include "Containers/StringConv.h"
#include "CoreGlobals.h"
#include "DynamicRHI.h"
#include "HAL/CriticalSection.h"
#include "HAL/PlatformMisc.h"
#include "HAL/PlatformProcess.h"
#include "HAL/PlatformTime.h"
#include "IMetalDynamicRHI.h"
#include "Misc/CString.h"
#include "Misc/ScopeExit.h"
#include "Misc/ScopeLock.h"
#include "PixelFormat.h"
#include "RenderingThread.h"
#include "RHICommandList.h"
#include "RHIResources.h"

#include "SharedMemoryMediaModule.h"
#include "SharedMemoryMediaTypes.h"

THIRD_PARTY_INCLUDES_START
#include <CoreVideo/CoreVideo.h>
#include <IOSurface/IOSurfaceRef.h>
#include <dispatch/dispatch.h>
#include <mach/mach.h>
#include <mach/mach_error.h>
#include <servers/bootstrap.h>
#include <unistd.h>
THIRD_PARTY_INCLUDES_END

// This should run when the module starts and register the creation function for this rhi platform.
bool FSharedMemoryMediaPlatformMetal::bRegistered = FSharedMemoryMediaPlatformFactory::Get()->RegisterPlatformForRhi(
	ERHIInterfaceType::Metal, &FSharedMemoryMediaPlatformMetal::CreateInstance);

namespace UE::SharedMemoryMediaMetal::Private
{
	/** What a receiver needs to ask the sender for a texture's IOSurface and to wrap it in an identical texture */
	struct FSharedTextureInfo
	{
		// SMMT - Shared Memory Media meTal
		static constexpr uint32 MAGIC = 0x534D4D54;
		static constexpr uint32 CurrentVersion = 1;

		/** Written last by the sender, cleared when the texture is released */
		uint32 Magic = 0;
		uint32 Version = CurrentVersion;

		/** Process whose bootstrap service hands out the IOSurface, see GetServiceName */
		uint32 SenderProcessId = 0;

		/** EPixelFormat of the texture */
		uint32 PixelFormat = PF_Unknown;

		/** Whether the captured texture was sRGB */
		uint32 bSrgb = 0;

		/** MTLPixelFormat that both processes view the IOSurface with, see GetSharedMetalPixelFormat */
		uint32 MetalPixelFormat = 0;

		uint32 Width = 0;
		uint32 Height = 0;
	};

	/** Mach message ids of a request for a texture's IOSurface (SMMR) and of its reply (SMMS) */
	constexpr mach_msg_id_t RequestMessageId = 0x534D4D52;
	constexpr mach_msg_id_t ReplyMessageId = 0x534D4D53;

	/**
	 * How long a receiver waits for the sender to take its request, and then for the reply. It waits on the game thread,
	 * and a sender answers within a millisecond unless it is suspended.
	 */
	constexpr mach_msg_timeout_t RequestTimeoutMs = 100;

	/** How long a receiver waits before it asks again a sender that did not give it a texture, instead of at every frame */
	constexpr double RequestRetrySeconds = 2.0;

	/** Asks for the IOSurface of a texture. The reply port travels as a send-once right in the header. */
	struct FSurfaceRequest
	{
		mach_msg_header_t Header;
		uint32 TextureGuid[4];
	};

	/** Carries a send right for the IOSurface, or MACH_PORT_NULL when the texture is not shared with the requester */
	struct FSurfaceReply
	{
		mach_msg_header_t Header;
		mach_msg_body_t Body;
		mach_msg_port_descriptor_t Surface;
	};

	/** A received request and the trailer the kernel appends to it */
	struct FSurfaceRequestBuffer
	{
		FSurfaceRequest Request;
		mach_msg_max_trailer_t Trailer;
	};

	/** A received reply and the trailer the kernel appends to it */
	struct FSurfaceReplyBuffer
	{
		FSurfaceReply Reply;
		mach_msg_max_trailer_t Trailer;
	};

	/** A request sent, and the reply received in its place */
	union FSurfaceRequestMessage
	{
		FSurfaceRequest Request;
		FSurfaceReplyBuffer Reply;
	};

	/** Bootstrap name of the service that hands out the IOSurfaces of a sender process */
	void GetServiceName(uint32 ProcessId, name_t OutName)
	{
		const FString Name = FString::Printf(TEXT("com.epicgames.SharedMemoryMediaMetal.%u"), ProcessId);
		FCStringAnsi::Strncpy(OutName, StringCast<ANSICHAR>(*Name).Get(), sizeof(name_t));
	}

	/**
	 * Hands the IOSurfaces of this process's shared textures to the receivers that ask for them. The bootstrap service is
	 * checked in at the first texture and kept for the life of the process, so that its name is never reused, and its
	 * requests are answered on a dispatch queue.
	 */
	class FSurfaceService
	{
	public:

		/** Never destroyed, since the dispatch source can run until the process exits */
		static FSurfaceService& Get()
		{
			static FSurfaceService* Instance = new FSurfaceService();
			return *Instance;
		}

		/** Starts handing out the texture's IOSurface. False if the service is not available. */
		bool Add(const FGuid& TextureGuid, IOSurfaceRef Surface)
		{
			FScopeLock Lock(&CriticalSection);

			if (!StartServiceLocked())
			{
				return false;
			}

			// The send right holds a use of the IOSurface until it is deallocated.
			const mach_port_t SurfacePort = IOSurfaceCreateMachPort(Surface);

			if (!MACH_PORT_VALID(SurfacePort))
			{
				UE_LOGF(LogSharedMemoryMedia, Error, "IOSurfaceCreateMachPort failed for shared texture %ls.", *TextureGuid.ToString());
				return false;
			}

			SurfacePorts.Add(TextureGuid, SurfacePort);
			return true;
		}

		/** Stops handing out the texture's IOSurface. Receivers that have it keep it. */
		void Remove(const FGuid& TextureGuid)
		{
			FScopeLock Lock(&CriticalSection);

			mach_port_t SurfacePort = MACH_PORT_NULL;

			if (SurfacePorts.RemoveAndCopyValue(TextureGuid, SurfacePort))
			{
				mach_port_deallocate(mach_task_self(), SurfacePort);
			}
		}

	private:

		/** Checks in the bootstrap service and starts answering it, once */
		bool StartServiceLocked()
		{
			if (MACH_PORT_VALID(ServicePort))
			{
				return true;
			}

			if (bServiceFailed)
			{
				return false;
			}

			name_t ServiceName;
			GetServiceName(FPlatformProcess::GetCurrentProcessId(), ServiceName);

			// An unsandboxed process may check in a name that no launchd job declares, as Chromium's Mach port rendezvous does.
			mach_port_t NewServicePort = MACH_PORT_NULL;
			const kern_return_t Result = bootstrap_check_in(bootstrap_port, ServiceName, &NewServicePort);

			if (Result != KERN_SUCCESS)
			{
				UE_LOGF(LogSharedMemoryMedia, Error, "bootstrap_check_in(%s) failed with %d (%s), so this process cannot share textures under Metal.",
					ServiceName, int32(Result), bootstrap_strerror(Result));

				bServiceFailed = true;
				return false;
			}

			ServicePort = NewServicePort;

			Queue = dispatch_queue_create("com.epicgames.SharedMemoryMediaMetal", DISPATCH_QUEUE_SERIAL);
			Source = dispatch_source_create(DISPATCH_SOURCE_TYPE_MACH_RECV, static_cast<uintptr_t>(ServicePort), 0, Queue);
			dispatch_set_context(Source, this);
			dispatch_source_set_event_handler_f(Source, &FSurfaceService::OnRequestsPending);
			dispatch_resume(Source);

			return true;
		}

		static void OnRequestsPending(void* Context)
		{
			static_cast<FSurfaceService*>(Context)->AnswerRequests();
		}

		/** Dispatch queue. Answers every request waiting on the service port. */
		void AnswerRequests()
		{
			while (true)
			{
				FSurfaceRequestBuffer Buffer;
				FMemory::Memzero(Buffer);

				const mach_msg_return_t ReceiveResult = mach_msg(&Buffer.Request.Header,
					MACH_RCV_MSG | MACH_RCV_TIMEOUT | MACH_RCV_TRAILER_TYPE(MACH_MSG_TRAILER_FORMAT_0) | MACH_RCV_TRAILER_ELEMENTS(MACH_RCV_TRAILER_SENDER),
					0, static_cast<mach_msg_size_t>(sizeof(Buffer)), ServicePort, 0, MACH_PORT_NULL);

				// The kernel destroyed a message too large for the buffer, look at the next one.
				if (ReceiveResult == MACH_RCV_TOO_LARGE)
				{
					continue;
				}

				// MACH_RCV_TIMED_OUT once no request is left
				if (ReceiveResult != MACH_MSG_SUCCESS)
				{
					return;
				}

				AnswerRequest(Buffer);
			}
		}

		/** Dispatch queue. Replies with a send right for the texture's IOSurface if the requester may have it. */
		void AnswerRequest(FSurfaceRequestBuffer& Buffer)
		{
			mach_msg_header_t& RequestHeader = Buffer.Request.Header;

			const bool bWellFormed = RequestHeader.msgh_id == RequestMessageId
				&& (RequestHeader.msgh_bits & MACH_MSGH_BITS_COMPLEX) == 0
				&& RequestHeader.msgh_size == sizeof(FSurfaceRequest)
				&& MACH_MSGH_BITS_REMOTE(RequestHeader.msgh_bits) == MACH_MSG_TYPE_PORT_SEND_ONCE
				&& MACH_PORT_VALID(RequestHeader.msgh_remote_port);

			if (!bWellFormed)
			{
				mach_msg_destroy(&RequestHeader);
				return;
			}

			const FGuid TextureGuid(Buffer.Request.TextureGuid[0], Buffer.Request.TextureGuid[1], Buffer.Request.TextureGuid[2], Buffer.Request.TextureGuid[3]);

			// Bootstrap names are per user session already, this also turns away processes of other users that look it up.
			const mach_msg_security_trailer_t* Trailer = reinterpret_cast<const mach_msg_security_trailer_t*>(
				reinterpret_cast<const uint8*>(&RequestHeader) + round_msg(RequestHeader.msgh_size));
			const bool bSameUser = Trailer->msgh_trailer_size >= sizeof(mach_msg_security_trailer_t) && Trailer->msgh_sender.val[0] == geteuid();

			UE_CLOGF(!bSameUser, LogSharedMemoryMedia, Warning, "Refused shared texture %ls to a process of another user.", *TextureGuid.ToString());

			FSurfaceReply Reply;
			FMemory::Memzero(Reply);
			Reply.Header.msgh_bits = MACH_MSGH_BITS(MACH_MSG_TYPE_MOVE_SEND_ONCE, 0) | MACH_MSGH_BITS_COMPLEX;
			Reply.Header.msgh_size = static_cast<mach_msg_size_t>(sizeof(FSurfaceReply));
			Reply.Header.msgh_remote_port = RequestHeader.msgh_remote_port;
			Reply.Header.msgh_local_port = MACH_PORT_NULL;
			Reply.Header.msgh_id = ReplyMessageId;
			Reply.Body.msgh_descriptor_count = 1;
			Reply.Surface.name = MACH_PORT_NULL;
			Reply.Surface.disposition = MACH_MSG_TYPE_COPY_SEND;
			Reply.Surface.type = MACH_MSG_PORT_DESCRIPTOR;

			// Held until the reply is sent, so that Remove cannot deallocate the port while the kernel copies it.
			FScopeLock Lock(&CriticalSection);

			if (bSameUser)
			{
				if (const mach_port_t* SurfacePort = SurfacePorts.Find(TextureGuid))
				{
					Reply.Surface.name = *SurfacePort;
				}
			}

			// A send-once right takes the message without waiting.
			const mach_msg_return_t SendResult = mach_msg(&Reply.Header, MACH_SEND_MSG | MACH_SEND_TIMEOUT,
				static_cast<mach_msg_size_t>(sizeof(FSurfaceReply)), 0, MACH_PORT_NULL, 0, MACH_PORT_NULL);

			// The requester stopped waiting. The reply still holds the rights it carried, as in mach_msg_server_once.
			if (SendResult == MACH_SEND_INVALID_DEST || SendResult == MACH_SEND_TIMED_OUT)
			{
				mach_msg_destroy(&Reply.Header);
			}
		}

		FCriticalSection CriticalSection;

		/** Send rights for the IOSurfaces of the shared textures */
		TMap<FGuid, mach_port_t> SurfacePorts;

		/** Receive right of the bootstrap service, once checked in */
		mach_port_t ServicePort = MACH_PORT_NULL;

		/** The check in failed, it is not tried again */
		bool bServiceFailed = false;

		dispatch_queue_t Queue = nullptr;
		dispatch_source_t Source = nullptr;
	};

	/** Asks a sender process for the IOSurface of one of its textures. Returns a retained surface, or nullptr and why. */
	IOSurfaceRef RequestSurface(uint32 SenderProcessId, const FGuid& TextureGuid, FString& OutError)
	{
		name_t ServiceName;
		GetServiceName(SenderProcessId, ServiceName);

		mach_port_t ServicePort = MACH_PORT_NULL;
		kern_return_t Result = bootstrap_look_up(bootstrap_port, ServiceName, &ServicePort);

		if (Result != KERN_SUCCESS)
		{
			OutError = FString::Printf(TEXT("bootstrap_look_up(%s) failed with %d (%s). The sender must be a process of the same user session."),
				ANSI_TO_TCHAR(ServiceName), int32(Result), ANSI_TO_TCHAR(bootstrap_strerror(Result)));

			return nullptr;
		}

		ON_SCOPE_EXIT
		{
			mach_port_deallocate(mach_task_self(), ServicePort);
		};

		mach_port_t ReplyPort = MACH_PORT_NULL;
		Result = mach_port_allocate(mach_task_self(), MACH_PORT_RIGHT_RECEIVE, &ReplyPort);

		if (Result != KERN_SUCCESS)
		{
			OutError = FString::Printf(TEXT("mach_port_allocate failed with %d."), int32(Result));
			return nullptr;
		}

		// A reply that arrives after the wait gave up is destroyed with the port.
		ON_SCOPE_EXIT
		{
			mach_port_mod_refs(mach_task_self(), ReplyPort, MACH_PORT_RIGHT_RECEIVE, -1);
		};

		FSurfaceRequestMessage Message;
		FMemory::Memzero(Message);
		Message.Request.Header.msgh_bits = MACH_MSGH_BITS(MACH_MSG_TYPE_COPY_SEND, MACH_MSG_TYPE_MAKE_SEND_ONCE);
		Message.Request.Header.msgh_size = static_cast<mach_msg_size_t>(sizeof(FSurfaceRequest));
		Message.Request.Header.msgh_remote_port = ServicePort;
		Message.Request.Header.msgh_local_port = ReplyPort;
		Message.Request.Header.msgh_id = RequestMessageId;
		Message.Request.TextureGuid[0] = TextureGuid.A;
		Message.Request.TextureGuid[1] = TextureGuid.B;
		Message.Request.TextureGuid[2] = TextureGuid.C;
		Message.Request.TextureGuid[3] = TextureGuid.D;

		const mach_msg_return_t MessageResult = mach_msg(&Message.Request.Header, MACH_SEND_MSG | MACH_RCV_MSG | MACH_SEND_TIMEOUT | MACH_RCV_TIMEOUT,
			static_cast<mach_msg_size_t>(sizeof(FSurfaceRequest)), static_cast<mach_msg_size_t>(sizeof(FSurfaceReplyBuffer)), ReplyPort, RequestTimeoutMs, MACH_PORT_NULL);

		if (MessageResult != MACH_MSG_SUCCESS)
		{
			OutError = FString::Printf(TEXT("the sender did not answer: mach_msg failed with 0x%x (%s)."),
				uint32(MessageResult), ANSI_TO_TCHAR(mach_error_string(MessageResult)));

			return nullptr;
		}

		FSurfaceReply& Reply = Message.Reply.Reply;

		const bool bWellFormed = Reply.Header.msgh_id == ReplyMessageId
			&& (Reply.Header.msgh_bits & MACH_MSGH_BITS_COMPLEX) != 0
			&& Reply.Body.msgh_descriptor_count == 1
			&& Reply.Surface.type == MACH_MSG_PORT_DESCRIPTOR;

		if (!bWellFormed)
		{
			mach_msg_destroy(&Reply.Header);
			OutError = TEXT("the sender answered with an unexpected message.");
			return nullptr;
		}

		const mach_port_t SurfacePort = Reply.Surface.name;

		if (!MACH_PORT_VALID(SurfacePort))
		{
			OutError = TEXT("the sender does not share it with this process.");
			return nullptr;
		}

		// The surface holds its own reference, the send right is not needed after the lookup.
		IOSurfaceRef Surface = IOSurfaceLookupFromMachPort(SurfacePort);
		mach_port_deallocate(mach_task_self(), SurfacePort);

		if (!Surface)
		{
			OutError = TEXT("IOSurfaceLookupFromMachPort failed.");
		}

		return Surface;
	}

	/**
	 * Metal pixel format of a shared texture: the RHI's, in its sRGB variant for an sRGB capture where there is one, so
	 * that the copies in and out of sRGB textures stay plain blits. MTL::PixelFormatInvalid for formats that cannot be shared.
	 */
	MTL::PixelFormat GetSharedMetalPixelFormat(EPixelFormat Format, bool bSrgb)
	{
		if (Format == PF_Unknown || Format >= PF_MAX || !GPixelFormats[Format].Supported
			|| GPixelFormats[Format].BlockSizeX != 1 || GPixelFormats[Format].BlockSizeY != 1)
		{
			return MTL::PixelFormatInvalid;
		}

		const MTL::PixelFormat MetalPixelFormat = static_cast<MTL::PixelFormat>(GPixelFormats[Format].PlatformFormat);

		if (bSrgb)
		{
			switch (MetalPixelFormat)
			{
			case MTL::PixelFormatRGBA8Unorm: return MTL::PixelFormatRGBA8Unorm_sRGB;
			case MTL::PixelFormatBGRA8Unorm: return MTL::PixelFormatBGRA8Unorm_sRGB;
			default: break;
			}
		}

		return MetalPixelFormat;
	}

	/**
	 * CoreVideo pixel format of the IOSurface behind a shared texture of this Metal format, with the same layout, which
	 * CoreVideo requires to make the Metal texture. 0 if CoreVideo has none, e.g. for RGB10A2 and the integer formats.
	 */
	OSType GetCoreVideoPixelFormat(MTL::PixelFormat MetalPixelFormat)
	{
		switch (MetalPixelFormat)
		{
		case MTL::PixelFormatBGRA8Unorm:
		case MTL::PixelFormatBGRA8Unorm_sRGB:	return kCVPixelFormatType_32BGRA;
		case MTL::PixelFormatRGBA8Unorm:
		case MTL::PixelFormatRGBA8Unorm_sRGB:	return kCVPixelFormatType_32RGBA;
		// The default Mac editor viewport uses packed 10-bit BGR with two alpha bits.
		case MTL::PixelFormatBGR10A2Unorm:		return kCVPixelFormatType_ARGB2101010LEPacked;
		case MTL::PixelFormatRGBA16Float:		return kCVPixelFormatType_64RGBAHalf;
		case MTL::PixelFormatRGBA16Unorm:		return kCVPixelFormatType_64RGBALE;
		case MTL::PixelFormatRGBA32Float:		return kCVPixelFormatType_128RGBAFloat;
		case MTL::PixelFormatR8Unorm:			return kCVPixelFormatType_OneComponent8;
		case MTL::PixelFormatR16Unorm:			return kCVPixelFormatType_OneComponent16;
		case MTL::PixelFormatR16Float:			return kCVPixelFormatType_OneComponent16Half;
		case MTL::PixelFormatR32Float:			return kCVPixelFormatType_OneComponent32Float;
		case MTL::PixelFormatRG8Unorm:			return kCVPixelFormatType_TwoComponent8;
		case MTL::PixelFormatRG16Unorm:			return kCVPixelFormatType_TwoComponent16;
		case MTL::PixelFormatRG16Float:			return kCVPixelFormatType_TwoComponent16Half;
		case MTL::PixelFormatRG32Float:			return kCVPixelFormatType_TwoComponent32Float;
		default:								return 0;
		}
	}

	/** One CoreVideo texture cache on the RHI's device, kept for the life of the process */
	CVMetalTextureCacheRef GetTextureCache()
	{
		static CVMetalTextureCacheRef TextureCache = []()
		{
			CVMetalTextureCacheRef NewTextureCache = nullptr;
			const CVReturn Result = CVMetalTextureCacheCreate(kCFAllocatorDefault, nullptr, (__bridge id<MTLDevice>)GetIMetalDynamicRHI()->RHIGetDevice(),
				nullptr, &NewTextureCache);

			UE_CLOGF(Result != kCVReturnSuccess, LogSharedMemoryMedia, Error, "CVMetalTextureCacheCreate failed with %d.", int32(Result));
			return NewTextureCache;
		}();

		return TextureCache;
	}

	/** Attributes of a pixel buffer that Metal can use, backed by a new IOSurface */
	CFDictionaryRef CreatePixelBufferAttributes()
	{
		CFDictionaryRef SurfaceProperties = CFDictionaryCreate(kCFAllocatorDefault, nullptr, nullptr, 0,
			&kCFTypeDictionaryKeyCallBacks, &kCFTypeDictionaryValueCallBacks);

		const void* Keys[] = { kCVPixelBufferIOSurfacePropertiesKey, kCVPixelBufferMetalCompatibilityKey };
		const void* Values[] = { SurfaceProperties, kCFBooleanTrue };

		CFDictionaryRef Attributes = CFDictionaryCreate(kCFAllocatorDefault, Keys, Values, CFIndex(UE_ARRAY_COUNT(Keys)),
			&kCFTypeDictionaryKeyCallBacks, &kCFTypeDictionaryValueCallBacks);

		CFRelease(SurfaceProperties);
		return Attributes;
	}

	/** Attributes of the Metal texture of a pixel buffer: copied by the RHI, and viewable as sRGB or linear for copies between the two */
	CFDictionaryRef CreateTextureAttributes()
	{
		const int64 Usage = int64(MTL::TextureUsageShaderRead | MTL::TextureUsagePixelFormatView);
		CFNumberRef UsageNumber = CFNumberCreate(kCFAllocatorDefault, kCFNumberSInt64Type, &Usage);

		const void* Keys[] = { kCVMetalTextureUsage };
		const void* Values[] = { UsageNumber };

		CFDictionaryRef Attributes = CFDictionaryCreate(kCFAllocatorDefault, Keys, Values, CFIndex(UE_ARRAY_COUNT(Keys)),
			&kCFTypeDictionaryKeyCallBacks, &kCFTypeDictionaryValueCallBacks);

		CFRelease(UsageNumber);
		return Attributes;
	}

	/** Wraps the IOSurface of a pixel buffer in an RHI texture. Render thread. The RHI keeps the surface while the GPU uses it. */
	FTextureRHIRef CreateRHITexture(CVPixelBufferRef PixelBuffer, const FSharedTextureInfo& Info, FString& OutError)
	{
		check(IsInRenderingThread());

		CVMetalTextureCacheRef TextureCache = GetTextureCache();

		if (!TextureCache)
		{
			OutError = TEXT("there is no CoreVideo texture cache.");
			return nullptr;
		}

		// Lets the cache let go of the textures of surfaces released since.
		CVMetalTextureCacheFlush(TextureCache, 0);

		CFDictionaryRef TextureAttributes = CreateTextureAttributes();
		CVMetalTextureRef MetalTexture = nullptr;

		const CVReturn Result = CVMetalTextureCacheCreateTextureFromImage(kCFAllocatorDefault, TextureCache, PixelBuffer, TextureAttributes,
			static_cast<MTLPixelFormat>(Info.MetalPixelFormat), Info.Width, Info.Height, 0, &MetalTexture);

		CFRelease(TextureAttributes);

		if (Result != kCVReturnSuccess || !MetalTexture)
		{
			OutError = FString::Printf(TEXT("CVMetalTextureCacheCreateTextureFromImage failed with %d for MTLPixelFormat %u."), int32(Result), Info.MetalPixelFormat);
			return nullptr;
		}

		// A texture in the sRGB variant of the RHI's format is marked sRGB, as the RHI marks its own.
		ETextureCreateFlags Flags = TexCreate_DisableSRVCreation;

		if (Info.MetalPixelFormat != GPixelFormats[Info.PixelFormat].PlatformFormat)
		{
			Flags |= TexCreate_SRGB;
		}

		// The RHI retains the CoreVideo texture, and releases it once the GPU is done with it.
		FTextureRHIRef Texture = GetIMetalDynamicRHI()->RHICreateTexture2DFromCVMetalTexture(EPixelFormat(Info.PixelFormat), Flags, FClearValueBinding::None, MetalTexture);
		CFRelease(MetalTexture);

		return Texture;
	}

	/** Name of the region with a texture's FSharedTextureInfo, from a Guid derived from the texture's */
	FString GetTextureInfoRegionName(const FGuid& TextureGuid)
	{
		return UE::SharedMemoryMedia::GetSharedMemoryRegionName(FGuid(TextureGuid.A ^ FSharedTextureInfo::MAGIC, TextureGuid.B, TextureGuid.C, TextureGuid.D));
	}

	/** Reads the info a sender published for a texture. False if there is none, e.g. the sender does not use Metal. */
	bool ReadSharedTextureInfo(const FGuid& TextureGuid, FSharedTextureInfo& OutInfo)
	{
#if !NO_LOGGING
		// Not finding the region is an expected outcome, don't let LogHAL warn about it.
		const ELogVerbosity::Type LogHALVerbosity = LogHAL.GetVerbosity();
		LogHAL.SetVerbosity(ELogVerbosity::Error);
#endif // !NO_LOGGING

		FPlatformMemory::FSharedMemoryRegion* Region = FPlatformMemory::MapNamedSharedMemoryRegion(
			GetTextureInfoRegionName(TextureGuid), false /* bCreate */, FPlatformMemory::ESharedMemoryAccess::Read, sizeof(FSharedTextureInfo));

#if !NO_LOGGING
		LogHAL.SetVerbosity(LogHALVerbosity);
#endif // !NO_LOGGING

		if (!Region)
		{
			return false;
		}

		FMemory::Memcpy(&OutInfo, Region->GetAddress(), sizeof(FSharedTextureInfo));
		FPlatformMemory::UnmapNamedSharedMemoryRegion(Region);

		return OutInfo.Magic == FSharedTextureInfo::MAGIC && OutInfo.Version == FSharedTextureInfo::CurrentVersion;
	}
}

TSharedPtr<FSharedMemoryMediaPlatform> FSharedMemoryMediaPlatformMetal::CreateInstance()
{
	return MakeShared<FSharedMemoryMediaPlatformMetal>();
}

FSharedMemoryMediaPlatformMetal::~FSharedMemoryMediaPlatformMetal()
{
	for (uint32 BufferIdx = 0; BufferIdx < UE::SharedMemoryMedia::SenderNumBuffers; ++BufferIdx)
	{
		ReleaseSharedTexture(BufferIdx);
	}
}

FTextureRHIRef FSharedMemoryMediaPlatformMetal::CreateSharedTexture(EPixelFormat Format, bool bSrgb, int32 Width, int32 Height, const FGuid& Guid, uint32 BufferIdx, bool bCrossGpu)
{
	using namespace UE::SharedMemoryMediaMetal::Private;

	check(IsInRenderingThread());
	check(BufferIdx < UE::SharedMemoryMedia::SenderNumBuffers);
	check(!TextureInfoRegions[BufferIdx]);

	const MTL::PixelFormat MetalPixelFormat = GetSharedMetalPixelFormat(Format, bSrgb);
	const OSType CoreVideoPixelFormat = GetCoreVideoPixelFormat(MetalPixelFormat);

	if (CoreVideoPixelFormat == 0 || Width <= 0 || Height <= 0)
	{
		UE_LOGF(LogSharedMemoryMedia, Error, "Metal textures of EPixelFormat %d (MTLPixelFormat %u) cannot be shared with other processes (%dx%d).",
			int32(Format), static_cast<uint32>(MetalPixelFormat), Width, Height);

		return nullptr;
	}

	FSharedTextureInfo Info;
	Info.SenderProcessId = FPlatformProcess::GetCurrentProcessId();
	Info.PixelFormat = Format;
	Info.bSrgb = bSrgb ? 1 : 0;
	Info.MetalPixelFormat = static_cast<uint32>(MetalPixelFormat);
	Info.Width = uint32(Width);
	Info.Height = uint32(Height);

	CFDictionaryRef PixelBufferAttributes = CreatePixelBufferAttributes();
	CVPixelBufferRef PixelBuffer = nullptr;
	const CVReturn Result = CVPixelBufferCreate(kCFAllocatorDefault, Info.Width, Info.Height, CoreVideoPixelFormat, PixelBufferAttributes, &PixelBuffer);
	CFRelease(PixelBufferAttributes);

	if (Result != kCVReturnSuccess || !PixelBuffer)
	{
		UE_LOGF(LogSharedMemoryMedia, Error, "CVPixelBufferCreate failed with %d for a %dx%d IOSurface of pixel format 0x%x.",
			int32(Result), Width, Height, uint32(CoreVideoPixelFormat));

		return nullptr;
	}

	// The Metal texture and the send right handed to receivers each keep the IOSurface.
	ON_SCOPE_EXIT
	{
		CVPixelBufferRelease(PixelBuffer);
	};

	IOSurfaceRef Surface = CVPixelBufferGetIOSurface(PixelBuffer);

	if (!Surface)
	{
		UE_LOGF(LogSharedMemoryMedia, Error, "CoreVideo made a %dx%d pixel buffer without an IOSurface.", Width, Height);
		return nullptr;
	}

	FString CreateError;
	FTextureRHIRef Texture = CreateRHITexture(PixelBuffer, Info, CreateError);

	if (!Texture.IsValid())
	{
		UE_LOGF(LogSharedMemoryMedia, Error, "Could not create shared texture %ls: %ls", *Guid.ToString(), *CreateError);
		return nullptr;
	}

	if (!FSurfaceService::Get().Add(Guid, Surface))
	{
		return nullptr;
	}

	SharedTextureGuids[BufferIdx] = Guid;

	FPlatformMemory::FSharedMemoryRegion* Region = FPlatformMemory::MapNamedSharedMemoryRegion(GetTextureInfoRegionName(Guid), true /* bCreate */,
		FPlatformMemory::ESharedMemoryAccess::Read | FPlatformMemory::ESharedMemoryAccess::Write, sizeof(FSharedTextureInfo));

	if (!Region)
	{
		UE_LOGF(LogSharedMemoryMedia, Error, "Could not create the shared memory region that describes shared texture %ls.", *Guid.ToString());
		ReleaseSharedTexture(BufferIdx);
		return nullptr;
	}

	TextureInfoRegions[BufferIdx] = Region;

	// The magic goes last, receivers ignore the region until it is there.
	FSharedTextureInfo* PublishedInfo = static_cast<FSharedTextureInfo*>(Region->GetAddress());
	FMemory::Memcpy(PublishedInfo, &Info, sizeof(FSharedTextureInfo));
	FPlatformMisc::MemoryBarrier();
	PublishedInfo->Magic = FSharedTextureInfo::MAGIC;

	return Texture;
}

void FSharedMemoryMediaPlatformMetal::ReleaseSharedTexture(uint32 BufferIdx)
{
	using namespace UE::SharedMemoryMediaMetal::Private;

	check(BufferIdx < UE::SharedMemoryMedia::SenderNumBuffers);

	if (TextureInfoRegions[BufferIdx])
	{
		static_cast<FSharedTextureInfo*>(TextureInfoRegions[BufferIdx]->GetAddress())->Magic = 0;

		FPlatformMemory::UnmapNamedSharedMemoryRegion(TextureInfoRegions[BufferIdx]);
		TextureInfoRegions[BufferIdx] = nullptr;
	}

	// The IOSurface stays with the RHI texture, and with the receivers that have it.
	if (SharedTextureGuids[BufferIdx].IsValid())
	{
		FSurfaceService::Get().Remove(SharedTextureGuids[BufferIdx]);
		SharedTextureGuids[BufferIdx].Invalidate();
	}
}

FTextureRHIRef FSharedMemoryMediaPlatformMetal::OpenSharedTextureByGuid(const FGuid& Guid, FSharedMemoryMediaTextureDescription& OutTextureDescription)
{
	using namespace UE::SharedMemoryMediaMetal::Private;

	FSharedTextureInfo Info;

	if (!ReadSharedTextureInfo(Guid, Info))
	{
		LogOpenFailure(Guid, TEXT("the sender did not publish it as a Metal texture. Sender and receiver must both use the Metal RHI."));
		return nullptr;
	}

	if (Info.PixelFormat >= PF_MAX || Info.Width == 0 || Info.Height == 0
		|| Info.MetalPixelFormat != static_cast<uint32>(GetSharedMetalPixelFormat(EPixelFormat(Info.PixelFormat), Info.bSrgb != 0)))
	{
		LogOpenFailure(Guid, FString::Printf(TEXT("its EPixelFormat %u, MTLPixelFormat %u or size %ux%u do not match this process."),
			Info.PixelFormat, Info.MetalPixelFormat, Info.Width, Info.Height));

		return nullptr;
	}

	// The player asks again at every frame, which a sender that does not answer would turn into a hitch at every frame.
	const double NowSeconds = FPlatformTime::Seconds();

	if (const double* RetrySeconds = SurfaceRequestRetrySeconds.Find(Guid); RetrySeconds && NowSeconds < *RetrySeconds)
	{
		return nullptr;
	}

	FString RequestError;
	IOSurfaceRef Surface = RequestSurface(Info.SenderProcessId, Guid, RequestError);

	if (!Surface)
	{
		SurfaceRequestRetrySeconds.Add(Guid, NowSeconds + RequestRetrySeconds);
		LogOpenFailure(Guid, RequestError);
		return nullptr;
	}

	ON_SCOPE_EXIT
	{
		CFRelease(Surface);
	};

	if (IOSurfaceGetWidth(Surface) != Info.Width || IOSurfaceGetHeight(Surface) != Info.Height
		|| IOSurfaceGetBytesPerElement(Surface) != size_t(GPixelFormats[Info.PixelFormat].BlockBytes))
	{
		LogOpenFailure(Guid, TEXT("its IOSurface does not match the size and format the sender published."));
		return nullptr;
	}

	CVPixelBufferRef PixelBuffer = nullptr;
	const CVReturn Result = CVPixelBufferCreateWithIOSurface(kCFAllocatorDefault, Surface, nullptr, &PixelBuffer);

	if (Result != kCVReturnSuccess || !PixelBuffer)
	{
		LogOpenFailure(Guid, FString::Printf(TEXT("CVPixelBufferCreateWithIOSurface failed with %d."), int32(Result)));
		return nullptr;
	}

	ON_SCOPE_EXIT
	{
		CVPixelBufferRelease(PixelBuffer);
	};

	FTextureRHIRef Texture;
	FString CreateError;

	// The player opens textures on the game thread and needs the texture now. It only happens when the sender (re)creates them.
	ENQUEUE_RENDER_COMMAND(SharedMemoryMediaMetalOpenTexture)([&Texture, &CreateError, PixelBuffer, &Info](FRHICommandListImmediate& RHICmdList)
	{
		Texture = CreateRHITexture(PixelBuffer, Info, CreateError);
	});

	FlushRenderingCommands();

	if (!Texture.IsValid())
	{
		LogOpenFailure(Guid, CreateError);
		return nullptr;
	}

	OutTextureDescription.Width = Info.Width;
	OutTextureDescription.Height = Info.Height;
	OutTextureDescription.Format = EPixelFormat(Info.PixelFormat);
	OutTextureDescription.BytesPerPixel = GPixelFormats[Info.PixelFormat].BlockBytes;
	OutTextureDescription.Stride = OutTextureDescription.Width * OutTextureDescription.BytesPerPixel;
	OutTextureDescription.bSrgb = Info.bSrgb != 0;

	return Texture;
}

void FSharedMemoryMediaPlatformMetal::LogOpenFailure(const FGuid& Guid, const FString& Reason)
{
	bool bAlreadyReported = false;
	ReportedOpenFailures.Add(Guid, &bAlreadyReported);

	UE_CLOGF(!bAlreadyReported, LogSharedMemoryMedia, Error, "Could not open shared texture %ls: %ls", *Guid.ToString(), *Reason);
}
