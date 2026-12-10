// Copyright Epic Games, Inc. All Rights Reserved.
// Use of this file is governed by the Unreal Engine End User License Agreement in LICENSE.txt (https://www.unrealengine.com/eula), unless a custom license from Epic governs your use.

#include "SharedMemoryMediaPlatformVulkan.h"

// Only where the Build.cs makes the Vulkan headers available
#if WITH_SHARED_MEMORY_MEDIA_VULKAN

#include "Containers/Ticker.h"
#include "CoreGlobals.h"
#include "DynamicRHI.h"
#include "HAL/CriticalSection.h"
#include "IVulkanDynamicRHI.h"
#include "Misc/ScopeExit.h"
#include "Misc/ScopeLock.h"
#include "PixelFormat.h"
#include "RenderingThread.h"
#include "RHICommandList.h"
#include "RHIResources.h"

#include "SharedMemoryMediaModule.h"

#include <atomic>

#if WITH_DEV_AUTOMATION_TESTS
#include "Misc/AutomationTest.h"
#endif

#if PLATFORM_WINDOWS
	#include "Windows/WindowsHWrapper.h"
	#include "Windows/AllowWindowsPlatformTypes.h"
	THIRD_PARTY_INCLUDES_START
	#include "vulkan/vulkan_win32.h"
	THIRD_PARTY_INCLUDES_END
	#include "Windows/HideWindowsPlatformTypes.h"
#elif PLATFORM_LINUX
	#include "HAL/Runnable.h"
	#include "HAL/RunnableThread.h"

	#include <errno.h>
	#include <fcntl.h>
	#include <linux/memfd.h>
	#include <poll.h>
	#include <stddef.h>
	#include <string.h>
	#include <sys/mman.h>
	#include <sys/socket.h>
	#include <sys/stat.h>
	#include <sys/syscall.h>
	#include <sys/time.h>
	#include <sys/un.h>
	#include <unistd.h>
#endif

// This should run when the module starts and register the creation function for this rhi platform.
bool FSharedMemoryMediaPlatformVulkan::bRegistered = FSharedMemoryMediaPlatformFactory::Get()->RegisterPlatformForRhi(
	ERHIInterfaceType::Vulkan, &FSharedMemoryMediaPlatformVulkan::CreateInstance);

namespace UE::SharedMemoryMediaVulkan::Private
{
#if PLATFORM_WINDOWS
	constexpr VkExternalMemoryHandleTypeFlagBits SharedHandleType = VK_EXTERNAL_MEMORY_HANDLE_TYPE_OPAQUE_WIN32_BIT;
	constexpr const ANSICHAR* ExternalMemoryExtensionName = VK_KHR_EXTERNAL_MEMORY_WIN32_EXTENSION_NAME;
#else
	constexpr VkExternalMemoryHandleTypeFlagBits SharedHandleType = VK_EXTERNAL_MEMORY_HANDLE_TYPE_OPAQUE_FD_BIT;
	constexpr const ANSICHAR* ExternalMemoryExtensionName = VK_KHR_EXTERNAL_MEMORY_FD_EXTENSION_NAME;
#endif

	/** Transfer for the copies in and out. Sampled because the RHI creates a default view of every texture. */
	constexpr VkImageUsageFlags SharedImageUsage = VK_IMAGE_USAGE_TRANSFER_SRC_BIT | VK_IMAGE_USAGE_TRANSFER_DST_BIT | VK_IMAGE_USAGE_SAMPLED_BIT;

	/**
	 * Layout every process hands a shared image over in. It is what the RHI tracks for SRVMask access on a sampled image,
	 * the state BeginSharedAccess and EndSharedAccess are called in.
	 */
	constexpr VkImageLayout SharedImageLayout = VK_IMAGE_LAYOUT_SHADER_READ_ONLY_OPTIMAL;

	/** What a receiver needs to create an image identical to the sender's and import its memory. */
	struct FSharedTextureInfo
	{
		// SMMV - Shared Memory Media Vulkan
		static constexpr uint32 MAGIC = 0x534D4D56;
		static constexpr uint32 CurrentVersion = 1;
		static constexpr uint32 HostBufferVersion = 2;

		/** Written last by the sender, cleared when the texture is released */
		uint32 Magic = 0;
		uint32 Version = CurrentVersion;

		/** Opaque handles only import on the same device and driver */
		uint8 DeviceUUID[VK_UUID_SIZE] = {};
		uint8 DriverUUID[VK_UUID_SIZE] = {};

		/** EPixelFormat of the texture */
		uint32 PixelFormat = PF_Unknown;

		/** Whether the captured texture was sRGB. The image itself always uses the format's linear VkFormat. */
		uint32 bSrgb = 0;

		/** VkImageCreateInfo parameters that are not the same for every shared image */
		uint32 ImageFormat = VK_FORMAT_UNDEFINED;
		uint32 Width = 0;
		uint32 Height = 0;
		uint32 Tiling = VK_IMAGE_TILING_OPTIMAL;
		uint32 Usage = SharedImageUsage;
		uint32 CreateFlags = 0;

		/** Layout the image is handed over in, between the processes */
		uint32 Layout = SharedImageLayout;

		/** VkExternalMemoryHandleTypeFlagBits of the memory handle */
		uint32 HandleType = SharedHandleType;

		/** Allocation size (image for opaque handles, buffer for host imports). MemoryTypeIndex is only used by opaque imports. */
		uint64 AllocationSize = 0;
		uint32 MemoryTypeIndex = 0;
		uint32 Padding = 0;
	};

	/** A shared host allocation imported by each process. Only GPU transfer commands touch the pixel payload. */
	struct FCrossGpuTransfer
	{
		VkBuffer Buffer = VK_NULL_HANDLE;
		VkDeviceMemory Memory = VK_NULL_HANDLE;
		FPlatformMemory::FSharedMemoryRegion* Region = nullptr;
		uint32 Width = 0;
		uint32 Height = 0;
		bool bSender = false;
		~FCrossGpuTransfer();
	};

	/** Identity of a live RHI texture, independent of its transfer's deferred GPU lifetime. */
	struct FCrossGpuTexture
	{
		TSharedPtr<FCrossGpuTransfer, ESPMode::ThreadSafe> Transfer;
	};

	/** Vulkan objects behind one shared texture. The RHI texture that wraps them owns them, through its delete callback. */
	struct FSharedVulkanImage
	{
		VkImage Image = VK_NULL_HANDLE;
		VkDeviceMemory Memory = VK_NULL_HANDLE;
		TSharedPtr<FCrossGpuTransfer, ESPMode::ThreadSafe> CrossGpu;
		TSharedPtr<FCrossGpuTexture, ESPMode::ThreadSafe> CrossGpuTexture;
	};

	/** The Vulkan entry points this platform uses, from the RHI's device */
	class FVulkanApi
	{
	public:
		static const FVulkanApi& Get()
		{
			static const FVulkanApi Api;
			return Api;
		}

		VkDevice Device = VK_NULL_HANDLE;
		VkPhysicalDevice PhysicalDevice = VK_NULL_HANDLE;
		const VkAllocationCallbacks* Allocator = nullptr;
		uint32 GraphicsQueueFamilyIndex = 0;
		uint8 DeviceUUID[VK_UUID_SIZE] = {};
		uint8 DriverUUID[VK_UUID_SIZE] = {};
		VkPhysicalDeviceMemoryProperties MemoryProperties = {};

		/** False if the RHI did not enable the external memory extension of this platform */
		bool bSupportsExternalMemory = false;
		bool bSupportsHostMemory = false;
		VkDeviceSize HostPointerAlignment = 0;
		uint32 MaxImageDimension2D = 0;
		PFN_vkGetPhysicalDeviceExternalBufferProperties GetPhysicalDeviceExternalBufferProperties = nullptr;
		PFN_vkGetMemoryHostPointerPropertiesEXT GetMemoryHostPointerPropertiesEXT = nullptr;
		PFN_vkCreateBuffer CreateBuffer = nullptr;
		PFN_vkDestroyBuffer DestroyBuffer = nullptr;
		PFN_vkGetBufferMemoryRequirements GetBufferMemoryRequirements = nullptr;
		PFN_vkBindBufferMemory BindBufferMemory = nullptr;
		PFN_vkCmdCopyImageToBuffer CmdCopyImageToBuffer = nullptr;
		PFN_vkCmdCopyBufferToImage CmdCopyBufferToImage = nullptr;

		PFN_vkGetPhysicalDeviceImageFormatProperties2 GetPhysicalDeviceImageFormatProperties2 = nullptr;
		PFN_vkCreateImage CreateImage = nullptr;
		PFN_vkDestroyImage DestroyImage = nullptr;
		PFN_vkGetImageMemoryRequirements2 GetImageMemoryRequirements2 = nullptr;
		PFN_vkAllocateMemory AllocateMemory = nullptr;
		PFN_vkFreeMemory FreeMemory = nullptr;
		PFN_vkBindImageMemory BindImageMemory = nullptr;
		PFN_vkCmdPipelineBarrier CmdPipelineBarrier = nullptr;
#if PLATFORM_WINDOWS
		PFN_vkGetMemoryWin32HandleKHR GetMemoryWin32HandleKHR = nullptr;
#else
		PFN_vkGetMemoryFdKHR GetMemoryFdKHR = nullptr;
#endif

	private:

		template <typename FunctionType>
		static void LoadDeviceFunction(FunctionType& OutFunction, const ANSICHAR* Name)
		{
			OutFunction = reinterpret_cast<FunctionType>(GetIVulkanDynamicRHI()->RHIGetVkDeviceProcAddr(Name));
		}

		template <typename FunctionType>
		static void LoadInstanceFunction(FunctionType& OutFunction, const ANSICHAR* Name)
		{
			OutFunction = reinterpret_cast<FunctionType>(GetIVulkanDynamicRHI()->RHIGetVkInstanceProcAddr(Name));
		}

		FVulkanApi()
		{
			IVulkanDynamicRHI* VulkanRHI = GetIVulkanDynamicRHI();

			Device = VulkanRHI->RHIGetVkDevice();
			PhysicalDevice = VulkanRHI->RHIGetVkPhysicalDevice();
			Allocator = VulkanRHI->RHIGetVkAllocationCallbacks();
			GraphicsQueueFamilyIndex = VulkanRHI->RHIGetGraphicsQueueFamilyIndex();

			PFN_vkGetPhysicalDeviceProperties2 GetPhysicalDeviceProperties2 = nullptr;
			PFN_vkGetPhysicalDeviceMemoryProperties GetPhysicalDeviceMemoryProperties = nullptr;
			LoadInstanceFunction(GetPhysicalDeviceProperties2, "vkGetPhysicalDeviceProperties2");
			LoadInstanceFunction(GetPhysicalDeviceMemoryProperties, "vkGetPhysicalDeviceMemoryProperties");
			LoadInstanceFunction(GetPhysicalDeviceImageFormatProperties2, "vkGetPhysicalDeviceImageFormatProperties2");

			LoadInstanceFunction(GetPhysicalDeviceExternalBufferProperties, "vkGetPhysicalDeviceExternalBufferProperties");
			LoadDeviceFunction(GetMemoryHostPointerPropertiesEXT, "vkGetMemoryHostPointerPropertiesEXT");
			LoadDeviceFunction(CreateBuffer, "vkCreateBuffer");
			LoadDeviceFunction(DestroyBuffer, "vkDestroyBuffer");
			LoadDeviceFunction(GetBufferMemoryRequirements, "vkGetBufferMemoryRequirements");
			LoadDeviceFunction(BindBufferMemory, "vkBindBufferMemory");
			LoadDeviceFunction(CmdCopyImageToBuffer, "vkCmdCopyImageToBuffer");
			LoadDeviceFunction(CmdCopyBufferToImage, "vkCmdCopyBufferToImage");
			LoadDeviceFunction(CreateImage, "vkCreateImage");
			LoadDeviceFunction(DestroyImage, "vkDestroyImage");
			LoadDeviceFunction(GetImageMemoryRequirements2, "vkGetImageMemoryRequirements2");
			LoadDeviceFunction(AllocateMemory, "vkAllocateMemory");
			LoadDeviceFunction(FreeMemory, "vkFreeMemory");
			LoadDeviceFunction(BindImageMemory, "vkBindImageMemory");
			LoadDeviceFunction(CmdPipelineBarrier, "vkCmdPipelineBarrier");
#if PLATFORM_WINDOWS
			LoadDeviceFunction(GetMemoryWin32HandleKHR, "vkGetMemoryWin32HandleKHR");
			const bool bHasHandleFunction = GetMemoryWin32HandleKHR != nullptr;
#else
			LoadDeviceFunction(GetMemoryFdKHR, "vkGetMemoryFdKHR");
			const bool bHasHandleFunction = GetMemoryFdKHR != nullptr;
#endif

			if (GetPhysicalDeviceProperties2)
			{
				VkPhysicalDeviceIDProperties IdProperties{};
				IdProperties.sType = VK_STRUCTURE_TYPE_PHYSICAL_DEVICE_ID_PROPERTIES;

				VkPhysicalDeviceProperties2 Properties{};
				Properties.sType = VK_STRUCTURE_TYPE_PHYSICAL_DEVICE_PROPERTIES_2;
				Properties.pNext = &IdProperties;

				VkPhysicalDeviceExternalMemoryHostPropertiesEXT HostProperties{};
				HostProperties.sType = VK_STRUCTURE_TYPE_PHYSICAL_DEVICE_EXTERNAL_MEMORY_HOST_PROPERTIES_EXT;
				if (VulkanRHI->RHIGetLoadedDeviceExtensions().Contains(FAnsiString(VK_EXT_EXTERNAL_MEMORY_HOST_EXTENSION_NAME)))
				{
					IdProperties.pNext = &HostProperties;
				}
				GetPhysicalDeviceProperties2(PhysicalDevice, &Properties);
				HostPointerAlignment = HostProperties.minImportedHostPointerAlignment;
				MaxImageDimension2D = Properties.properties.limits.maxImageDimension2D;

				FMemory::Memcpy(DeviceUUID, IdProperties.deviceUUID, VK_UUID_SIZE);
				FMemory::Memcpy(DriverUUID, IdProperties.driverUUID, VK_UUID_SIZE);
			}

			if (GetPhysicalDeviceMemoryProperties)
			{
				GetPhysicalDeviceMemoryProperties(PhysicalDevice, &MemoryProperties);
			}

			const bool bExtensionLoaded = VulkanRHI->RHIGetLoadedDeviceExtensions().Contains(FAnsiString(ExternalMemoryExtensionName));

			const bool bSupportsImageMemory = GetPhysicalDeviceProperties2 && GetPhysicalDeviceMemoryProperties
				&& GetPhysicalDeviceImageFormatProperties2 && CreateImage && DestroyImage && GetImageMemoryRequirements2 && AllocateMemory
				&& FreeMemory && BindImageMemory && CmdPipelineBarrier;
			bSupportsExternalMemory = bSupportsImageMemory && bExtensionLoaded && bHasHandleFunction;

			bSupportsHostMemory = bSupportsImageMemory && HostPointerAlignment && GetMemoryHostPointerPropertiesEXT && GetPhysicalDeviceExternalBufferProperties
				&& CreateBuffer && DestroyBuffer && GetBufferMemoryRequirements && BindBufferMemory && CmdCopyImageToBuffer && CmdCopyBufferToImage;

			UE_LOGF(LogSharedMemoryMedia, Verbose, "Vulkan host-memory transport supported: %d; import alignment: %llu bytes.",
				bSupportsHostMemory, uint64(HostPointerAlignment));

			UE_CLOGF(!bSupportsExternalMemory, LogSharedMemoryMedia, Warning,
				"The Vulkan RHI did not enable %s on this device, so SharedMemoryMedia cannot use the same-GPU image transport.", ExternalMemoryExtensionName);
		}
	};

	FCrossGpuTransfer::~FCrossGpuTransfer()
	{
		const FVulkanApi& Api = FVulkanApi::Get();
		if (Buffer) { Api.DestroyBuffer(Api.Device, Buffer, Api.Allocator); }
		if (Memory) { Api.FreeMemory(Api.Device, Memory, Api.Allocator); }
		// The original mapping must outlive the Vulkan import, including all pending GPU commands.
		if (Region) { FPlatformMemory::UnmapNamedSharedMemoryRegion(Region); }
	}

	/** Destroys shared images once the GPU no longer uses them. */
	class FDeferredImageRelease
	{
	public:

		/** Never destroyed, so that no ticker is touched at exit. Images still pending then go with the process. */
		static FDeferredImageRelease& Get()
		{
			static FDeferredImageRelease* Instance = new FDeferredImageRelease();
			return *Instance;
		}

		/**
		 * Takes ownership of an image whose RHI texture was deleted. That happens on the RHI submission pipe after the command
		 * lists that last used it were submitted, but possibly before the GPU executed them.
		 */
		void Enqueue(FSharedVulkanImage* SharedImage)
		{
			bool bStartTicker = false;
			{
				FScopeLock Lock(&CriticalSection);
				PendingImages.Add(SharedImage);
				bStartTicker = !bTickerActive;
				bTickerActive = true;
			}

			// Outside the lock, since the ticker calls Tick under its own locks
			if (bStartTicker)
			{
				FTSTicker::GetCoreTicker().AddTicker(TEXT("SharedMemoryMediaVulkanRelease"), 0.0f, [](float DeltaTime)
				{
					return FDeferredImageRelease::Get().Tick();
				});
			}
		}

		static void Destroy(FSharedVulkanImage* SharedImage)
		{
			const FVulkanApi& Api = FVulkanApi::Get();

			if (SharedImage->Image != VK_NULL_HANDLE)
			{
				Api.DestroyImage(Api.Device, SharedImage->Image, Api.Allocator);
			}

			if (SharedImage->Memory != VK_NULL_HANDLE)
			{
				Api.FreeMemory(Api.Device, SharedImage->Memory, Api.Allocator);
			}

			delete SharedImage;
		}

	private:

		/** Images released together, and a fence written after their last use */
		struct FBatch
		{
			TArray<FSharedVulkanImage*> Images;
			FGPUFenceRHIRef Fence;
			std::atomic<bool> bFenceWritten = false;
		};

		/** Game thread. Returns false, which removes the ticker, once nothing is left. */
		bool Tick()
		{
			// At shutdown the images are left to the process.
			if (!GIsRHIInitialized || IsEngineExitRequested())
			{
				return true;
			}

			TSharedPtr<FBatch, ESPMode::ThreadSafe> NewBatch;
			TArray<FSharedVulkanImage*> ImagesToDestroy;
			{
				FScopeLock Lock(&CriticalSection);

				if (PendingImages.Num())
				{
					NewBatch = MakeShared<FBatch, ESPMode::ThreadSafe>();
					NewBatch->Images = MoveTemp(PendingImages);
					PendingImages.Reset();
					Batches.Add(NewBatch.ToSharedRef());
				}

				for (int32 BatchIdx = Batches.Num() - 1; BatchIdx >= 0; --BatchIdx)
				{
					const TSharedRef<FBatch, ESPMode::ThreadSafe>& Batch = Batches[BatchIdx];

					if (Batch->bFenceWritten && Batch->Fence->Poll())
					{
						ImagesToDestroy.Append(Batch->Images);
						Batches.RemoveAtSwap(BatchIdx);
					}
				}

				if (PendingImages.IsEmpty() && Batches.IsEmpty())
				{
					bTickerActive = false;
				}
			}

			if (NewBatch.IsValid())
			{
				// Written after the texture's last use was submitted, so it signals once the GPU is done with it.
				ENQUEUE_RENDER_COMMAND(SharedMemoryMediaVulkanReleaseFence)([NewBatch](FRHICommandListImmediate& RHICmdList)
				{
					NewBatch->Fence = RHICreateGPUFence(TEXT("SharedMemoryMediaVulkanRelease"));
					RHICmdList.WriteGPUFence(NewBatch->Fence);
					NewBatch->bFenceWritten = true;
				});
			}

			for (FSharedVulkanImage* SharedImage : ImagesToDestroy)
			{
				Destroy(SharedImage);
			}

			FScopeLock Lock(&CriticalSection);
			return bTickerActive;
		}

		FCriticalSection CriticalSection;
		TArray<FSharedVulkanImage*> PendingImages;
		TArray<TSharedRef<FBatch, ESPMode::ThreadSafe>> Batches;
		bool bTickerActive = false;
	};

	/** Name of the region with a texture's FSharedTextureInfo. MapNamedSharedMemoryRegion only keeps a bare Guid name session local on Windows (no admin rights), so it is a Guid derived from the texture's. */
	FString GetTextureInfoRegionName(const FGuid& TextureGuid)
	{
		const FGuid InfoGuid(TextureGuid.A ^ FSharedTextureInfo::MAGIC, TextureGuid.B, TextureGuid.C, TextureGuid.D);
		return InfoGuid.ToString(EGuidFormats::DigitsWithHyphensInBraces);
	}

	/** Name of the NT handle (Windows) or abstract socket (Linux) that gives access to a texture's memory */
	FString GetSharedHandleName(const FGuid& TextureGuid)
	{
#if PLATFORM_WINDOWS
		return FString::Printf(TEXT("Global\\SharedMemoryMediaVulkan_%s"), *TextureGuid.ToString(EGuidFormats::DigitsWithHyphensInBraces));
#else
		return FString::Printf(TEXT("SharedMemoryMediaVulkan_%s"), *TextureGuid.ToString(EGuidFormats::DigitsWithHyphensInBraces));
#endif
	}

	/** Reads the info a sender published for a texture. False if there is none, e.g. the sender does not use Vulkan. */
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

		return OutInfo.Magic == FSharedTextureInfo::MAGIC && (OutInfo.Version == FSharedTextureInfo::CurrentVersion || OutInfo.Version == FSharedTextureInfo::HostBufferVersion);
	}

	/** Publishes immutable texture metadata only after all resources have been created successfully. */
	FPlatformMemory::FSharedMemoryRegion* PublishTextureInfo(const FGuid& Guid, const FSharedTextureInfo& Info)
	{
		FPlatformMemory::FSharedMemoryRegion* Region = FPlatformMemory::MapNamedSharedMemoryRegion(GetTextureInfoRegionName(Guid), true,
			FPlatformMemory::ESharedMemoryAccess::Read | FPlatformMemory::ESharedMemoryAccess::Write, sizeof(FSharedTextureInfo));
		if (Region)
		{
			FSharedTextureInfo* PublishedInfo = static_cast<FSharedTextureInfo*>(Region->GetAddress());
			FMemory::Memcpy(PublishedInfo, &Info, sizeof(Info));
			FPlatformMisc::MemoryBarrier();
			PublishedInfo->Magic = FSharedTextureInfo::MAGIC;
		}
		else
		{
			UE_LOGF(LogSharedMemoryMedia, Error, "Could not publish the description of shared texture %ls.", *Guid.ToString());
		}
		return Region;
	}

	void SetTextureDescription(const FSharedTextureInfo& Info, FSharedMemoryMediaTextureDescription& OutDescription)
	{
		OutDescription.Width = Info.Width;
		OutDescription.Height = Info.Height;
		OutDescription.Format = EPixelFormat(Info.PixelFormat);
		OutDescription.BytesPerPixel = GPixelFormats[Info.PixelFormat].BlockBytes;
		OutDescription.Stride = Info.Width * OutDescription.BytesPerPixel;
		OutDescription.bSrgb = Info.bSrgb != 0;
	}

	/** True if the device supports this image, including export/import support when requested. */
	bool CanCreateImage(const FVulkanApi& Api, const FSharedTextureInfo& Info, bool bExternal)
	{
		VkPhysicalDeviceExternalImageFormatInfo ExternalFormatInfo{};
		ExternalFormatInfo.sType = VK_STRUCTURE_TYPE_PHYSICAL_DEVICE_EXTERNAL_IMAGE_FORMAT_INFO;
		ExternalFormatInfo.handleType = VkExternalMemoryHandleTypeFlagBits(Info.HandleType);

		VkPhysicalDeviceImageFormatInfo2 FormatInfo{};
		FormatInfo.sType = VK_STRUCTURE_TYPE_PHYSICAL_DEVICE_IMAGE_FORMAT_INFO_2;
		FormatInfo.pNext = bExternal ? &ExternalFormatInfo : nullptr;
		FormatInfo.format = VkFormat(Info.ImageFormat);
		FormatInfo.type = VK_IMAGE_TYPE_2D;
		FormatInfo.tiling = VkImageTiling(Info.Tiling);
		FormatInfo.usage = Info.Usage;
		FormatInfo.flags = Info.CreateFlags;

		VkExternalImageFormatProperties ExternalProperties{};
		ExternalProperties.sType = VK_STRUCTURE_TYPE_EXTERNAL_IMAGE_FORMAT_PROPERTIES;

		VkImageFormatProperties2 Properties{};
		Properties.sType = VK_STRUCTURE_TYPE_IMAGE_FORMAT_PROPERTIES_2;
		Properties.pNext = bExternal ? &ExternalProperties : nullptr;

		if (Api.GetPhysicalDeviceImageFormatProperties2(Api.PhysicalDevice, &FormatInfo, &Properties) != VK_SUCCESS)
		{
			return false;
		}

		const VkExternalMemoryFeatureFlags Features = ExternalProperties.externalMemoryProperties.externalMemoryFeatures;
		const VkExternalMemoryFeatureFlags RequiredFeatures = VK_EXTERNAL_MEMORY_FEATURE_EXPORTABLE_BIT | VK_EXTERNAL_MEMORY_FEATURE_IMPORTABLE_BIT;

		return (!bExternal || (Features & RequiredFeatures) == RequiredFeatures)
			&& Info.Width <= Properties.imageFormatProperties.maxExtent.width
			&& Info.Height <= Properties.imageFormatProperties.maxExtent.height;
	}

	/** Creates an image from the shared info. The sender and its receivers create identical images, which external memory requires. */
	VkImage CreateSharedImage(const FVulkanApi& Api, const FSharedTextureInfo& Info, bool bExternal = true)
	{
		VkExternalMemoryImageCreateInfo ExternalInfo{};
		ExternalInfo.sType = VK_STRUCTURE_TYPE_EXTERNAL_MEMORY_IMAGE_CREATE_INFO;
		ExternalInfo.handleTypes = Info.HandleType;

		VkImageCreateInfo CreateInfo{};
		CreateInfo.sType = VK_STRUCTURE_TYPE_IMAGE_CREATE_INFO;
		CreateInfo.pNext = bExternal ? &ExternalInfo : nullptr;
		CreateInfo.flags = Info.CreateFlags;
		CreateInfo.imageType = VK_IMAGE_TYPE_2D;
		CreateInfo.format = VkFormat(Info.ImageFormat);
		CreateInfo.extent = { Info.Width, Info.Height, 1 };
		CreateInfo.mipLevels = 1;
		CreateInfo.arrayLayers = 1;
		CreateInfo.samples = VK_SAMPLE_COUNT_1_BIT;
		CreateInfo.tiling = VkImageTiling(Info.Tiling);
		CreateInfo.usage = Info.Usage;
		CreateInfo.sharingMode = VK_SHARING_MODE_EXCLUSIVE;
		CreateInfo.initialLayout = VK_IMAGE_LAYOUT_UNDEFINED;

		VkImage Image = VK_NULL_HANDLE;
		const VkResult Result = Api.CreateImage(Api.Device, &CreateInfo, Api.Allocator, &Image);

		if (Result != VK_SUCCESS)
		{
			UE_LOGF(LogSharedMemoryMedia, Error, "vkCreateImage failed with %d for a %ux%u shared image of VkFormat %u.",
				int32(Result), Info.Width, Info.Height, Info.ImageFormat);

			return VK_NULL_HANDLE;
		}

		return Image;
	}

	/** Returns a device local memory type allowed by MemoryTypeBits, or the first allowed one */
	uint32 FindMemoryTypeIndex(const FVulkanApi& Api, uint32 MemoryTypeBits)
	{
		for (uint32 TypeIdx = 0; TypeIdx < Api.MemoryProperties.memoryTypeCount; ++TypeIdx)
		{
			if ((MemoryTypeBits & (1u << TypeIdx)) && (Api.MemoryProperties.memoryTypes[TypeIdx].propertyFlags & VK_MEMORY_PROPERTY_DEVICE_LOCAL_BIT))
			{
				return TypeIdx;
			}
		}

		return MemoryTypeBits ? FMath::CountTrailingZeros(MemoryTypeBits) : 0;
	}

	FVulkanRHIExternalImageDeleteCallbackInfo MakeImageDeleteCallback(FSharedVulkanImage* SharedImage)
	{
		FVulkanRHIExternalImageDeleteCallbackInfo DeleteCallbackInfo;
		DeleteCallbackInfo.UserData = SharedImage;
		DeleteCallbackInfo.Function = [](void* UserData)
		{
			FSharedVulkanImage* Image = static_cast<FSharedVulkanImage*>(UserData);
			// The RHI allocator can reuse the texture address before the GPU retires its transfer.
			// Expire the registry identity now, while keeping CrossGpu alive through deferred release.
			Image->CrossGpuTexture.Reset();
			FDeferredImageRelease::Get().Enqueue(Image);
		};
		return DeleteCallbackInfo;
	}

	/** Wraps a shared image in an RHI texture, which takes ownership of it. Render thread only, the RHI records commands for the texture. */
	FTextureRHIRef CreateRHITexture(FSharedVulkanImage* SharedImage, const FSharedTextureInfo& Info)
	{
		check(IsInRenderingThread());

		// No TexCreate_SRGB, so that the RHI's default view uses the image's format. The copies in and out are bitwise.
		return GetIVulkanDynamicRHI()->RHICreateTexture2DFromResource(
			EPixelFormat(Info.PixelFormat),
			Info.Width,
			Info.Height,
			1, // NumMips
			1, // NumSamples
			SharedImage->Image,
			TexCreate_DisableSRVCreation,
			FClearValueBinding::None,
			MakeImageDeleteCallback(SharedImage)
		);
	}

	/**
	 * Records the queue family ownership transfer that takes a shared image from the other processes (bAcquire) or gives
	 * it back to them. The layout does not change, so the RHI's tracking of the texture stays valid.
	 */
	void TransferOwnership(FRHICommandList& RHICmdList, FRHITexture* SharedTexture, bool bAcquire)
	{
		RHICmdList.EnqueueLambda(TEXT("SharedMemoryMediaVulkanOwnershipTransfer"),
			[Texture = FTextureRHIRef(SharedTexture), bAcquire](FRHICommandListBase& ExecutingCmdList)
		{
			IVulkanDynamicRHI* VulkanRHI = GetIVulkanDynamicRHI();
			const FVulkanApi& Api = FVulkanApi::Get();

			// Transfer accesses only, the copies in and out are the only uses of a shared image.
			constexpr VkAccessFlags TransferAccess = VK_ACCESS_TRANSFER_READ_BIT | VK_ACCESS_TRANSFER_WRITE_BIT;

			VkImageMemoryBarrier Barrier{};
			Barrier.sType = VK_STRUCTURE_TYPE_IMAGE_MEMORY_BARRIER;
			Barrier.srcAccessMask = bAcquire ? 0 : TransferAccess;
			Barrier.dstAccessMask = bAcquire ? TransferAccess : 0;
			Barrier.oldLayout = SharedImageLayout;
			Barrier.newLayout = SharedImageLayout;
			Barrier.srcQueueFamilyIndex = bAcquire ? VK_QUEUE_FAMILY_EXTERNAL : Api.GraphicsQueueFamilyIndex;
			Barrier.dstQueueFamilyIndex = bAcquire ? Api.GraphicsQueueFamilyIndex : VK_QUEUE_FAMILY_EXTERNAL;
			Barrier.image = VulkanRHI->RHIGetVkImage(Texture);
			Barrier.subresourceRange = { VK_IMAGE_ASPECT_COLOR_BIT, 0, 1, 0, 1 };

			const VkPipelineStageFlags SrcStage = bAcquire ? VK_PIPELINE_STAGE_TOP_OF_PIPE_BIT : VK_PIPELINE_STAGE_ALL_COMMANDS_BIT;
			const VkPipelineStageFlags DstStage = bAcquire ? VK_PIPELINE_STAGE_ALL_COMMANDS_BIT : VK_PIPELINE_STAGE_BOTTOM_OF_PIPE_BIT;

			Api.CmdPipelineBarrier(VulkanRHI->RHIGetVkCommandBuffer(ExecutingCmdList), SrcStage, DstStage, 0, 0, nullptr, 0, nullptr, 1, &Barrier);
		});
	}

#if PLATFORM_LINUX
	/** Maps private pixel storage at the Vulkan-required alignment. Takes ownership of Fd, including on failure. */
	FPlatformMemory::FSharedMemoryRegion* MapCrossGpuHostMemory(int32 Fd, SIZE_T Size, SIZE_T Alignment)
	{
		bool bSucceeded = false;
		ON_SCOPE_EXIT
		{
			if (!bSucceeded && Fd >= 0) { close(Fd); }
		};
		const long PageSizeValue = sysconf(_SC_PAGESIZE);
		if (Fd < 0 || Size == 0 || Size > SIZE_T(MAX_int64) || PageSizeValue <= 0 || !FMath::IsPowerOfTwo(Alignment))
		{
			return nullptr;
		}
		const SIZE_T PageSize = SIZE_T(PageSizeValue);
		Alignment = FMath::Max(Alignment, PageSize);
		const SIZE_T MappingSize = Align(Size, PageSize);
		if (MappingSize < Size || Alignment > SIZE_T(-1) - MappingSize) { return nullptr; }
		const SIZE_T ReservationSize = MappingSize + Alignment;
		struct stat Status{};
		const int Seals = fcntl(Fd, F_GET_SEALS);
		if (fstat(Fd, &Status) != 0 || Status.st_uid != geteuid() || (Status.st_mode & 0077) != 0
			|| Status.st_size != off_t(Size) || Seals < 0 || (Seals & (F_SEAL_SHRINK | F_SEAL_GROW)) != (F_SEAL_SHRINK | F_SEAL_GROW))
		{
			return nullptr;
		}
		// mmap only guarantees page alignment, which may be smaller than minImportedHostPointerAlignment.
		// Reserve enough address space first; MAP_FIXED only replaces pages inside our own reservation.
		void* Reservation = mmap(nullptr, ReservationSize, PROT_NONE, MAP_PRIVATE | MAP_ANONYMOUS, -1, 0);
		if (Reservation == MAP_FAILED)
		{
			return nullptr;
		}
		void* Address = reinterpret_cast<void*>(Align(UPTRINT(Reservation), Alignment));
		if (mmap(Address, MappingSize, PROT_READ | PROT_WRITE, MAP_SHARED | MAP_FIXED, Fd, 0) == MAP_FAILED)
		{
			munmap(Reservation, ReservationSize);
			return nullptr;
		}
		const SIZE_T PrefixSize = UPTRINT(Address) - UPTRINT(Reservation);
		const SIZE_T SuffixSize = ReservationSize - PrefixSize - MappingSize;
		if (PrefixSize) { munmap(Reservation, PrefixSize); }
		if (SuffixSize) { munmap(static_cast<uint8*>(Address) + MappingSize, SuffixSize); }
		bSucceeded = true;
		return new FPlatformMemory::FUnixSharedMemoryRegion(TEXT("SharedMemoryMediaVulkanHost"),
			FPlatformMemory::ESharedMemoryAccess::Read | FPlatformMemory::ESharedMemoryAccess::Write, Address, Size, Fd, false);
	}

	/** Anonymous storage is reclaimed even after a crash; no named /dev/shm payload needs unlinking. */
	FPlatformMemory::FSharedMemoryRegion* CreateCrossGpuHostMemory(SIZE_T Size, SIZE_T Alignment)
	{
		if (Size == 0 || Size > SIZE_T(MAX_int64)) { return nullptr; }
		const int32 Fd = int32(syscall(SYS_memfd_create, "SharedMemoryMediaVulkanHost", MFD_CLOEXEC | MFD_ALLOW_SEALING));
		if (Fd < 0) { return nullptr; }
		// Receivers cannot resize storage while it is imported by a GPU, but pixel writes remain allowed.
		if (fchmod(Fd, 0600) != 0 || ftruncate(Fd, off_t(Size)) != 0
			|| fcntl(Fd, F_ADD_SEALS, F_SEAL_SHRINK | F_SEAL_GROW | F_SEAL_SEAL) != 0)
		{
			close(Fd);
			return nullptr;
		}
		return MapCrossGpuHostMemory(Fd, Size, Alignment);
	}

	/** Abstract socket address for a texture. Abstract names need no file and disappear with the socket. */
	socklen_t MakeSocketAddress(const FGuid& TextureGuid, sockaddr_un& OutAddress)
	{
		FMemory::Memzero(OutAddress);
		OutAddress.sun_family = AF_UNIX;

		// sun_path[0] stays zero, which is what makes the name abstract.
		const FTCHARToUTF8 Name(*GetSharedHandleName(TextureGuid));
		check(Name.Length() + 1 < int32(sizeof(OutAddress.sun_path)));
		FMemory::Memcpy(OutAddress.sun_path + 1, Name.Get(), Name.Length());

		return socklen_t(offsetof(sockaddr_un, sun_path) + 1 + Name.Length());
	}

	/**
	 * Hands the memory fds of a sender's shared textures to its receivers. An fd cannot be opened by name from another
	 * process, so each texture gets a listening abstract unix socket, and every connection from a process of the same
	 * user receives a copy of the fd (SCM_RIGHTS). pidfd_getfd would need ptrace rights over the sender, which the
	 * default Yama setting does not give to an unrelated process.
	 */
	class FFdBroker final : public FRunnable
	{
	public:

		FFdBroker()
		{
			Thread = FRunnableThread::Create(this, TEXT("SharedMemoryMediaVulkanFdBroker"), 64 * 1024);
		}

		virtual ~FFdBroker()
		{
			if (Thread)
			{
				Thread->Kill(true /* bShouldWait */);
				delete Thread;
				Thread = nullptr;
			}

			for (const FEntry& Entry : Entries)
			{
				close(Entry.ListenFd);
				close(Entry.MemoryFd);
			}
		}

		/** Starts serving MemoryFd for the texture. Takes ownership of MemoryFd, also on failure. */
		bool Add(const FGuid& TextureGuid, int32 MemoryFd)
		{
			// Non-blocking: if the fd number was reused for another listener between poll and accept, accept returns EAGAIN.
			const int32 ListenFd = socket(AF_UNIX, SOCK_STREAM | SOCK_CLOEXEC | SOCK_NONBLOCK, 0);

			sockaddr_un Address;
			const socklen_t AddressLength = MakeSocketAddress(TextureGuid, Address);

			if (ListenFd < 0
				|| bind(ListenFd, reinterpret_cast<const sockaddr*>(&Address), AddressLength) != 0
				|| listen(ListenFd, 8) != 0)
			{
				UE_LOGF(LogSharedMemoryMedia, Error, "Could not listen on the socket for shared texture %ls: %s",
					*TextureGuid.ToString(), strerror(errno));

				if (ListenFd >= 0)
				{
					close(ListenFd);
				}

				close(MemoryFd);
				return false;
			}

			FScopeLock Lock(&CriticalSection);
			Entries.Add({ TextureGuid, ListenFd, MemoryFd });
			return true;
		}

		/** Stops serving the texture and closes its fds */
		void Remove(const FGuid& TextureGuid)
		{
			FScopeLock Lock(&CriticalSection);

			const int32 EntryIdx = Entries.IndexOfByPredicate([&TextureGuid](const FEntry& Entry) { return Entry.Guid == TextureGuid; });

			if (EntryIdx != INDEX_NONE)
			{
				close(Entries[EntryIdx].ListenFd);
				close(Entries[EntryIdx].MemoryFd);
				Entries.RemoveAtSwap(EntryIdx);
			}
		}

		/** Receiver side. Returns the fd of the texture's memory, owned by the caller, or -1. */
		static int32 ReceiveFd(const FGuid& TextureGuid, FString& OutError)
		{
			const int32 Socket = socket(AF_UNIX, SOCK_STREAM | SOCK_CLOEXEC, 0);

			if (Socket < 0)
			{
				OutError = FString::Printf(TEXT("socket failed: %s"), UTF8_TO_TCHAR(strerror(errno)));
				return -1;
			}

			// Bound the wait in case the sender stops answering. This runs on the game thread. A unix socket's connect waits
			// with the send timeout, and the receive below with the receive timeout.
			timeval Timeout{};
			Timeout.tv_sec = 1;
			setsockopt(Socket, SOL_SOCKET, SO_SNDTIMEO, &Timeout, sizeof(Timeout));
			setsockopt(Socket, SOL_SOCKET, SO_RCVTIMEO, &Timeout, sizeof(Timeout));

			sockaddr_un Address;
			const socklen_t AddressLength = MakeSocketAddress(TextureGuid, Address);

			if (connect(Socket, reinterpret_cast<const sockaddr*>(&Address), AddressLength) != 0)
			{
				OutError = FString::Printf(TEXT("connect to the sender's socket failed: %s"), UTF8_TO_TCHAR(strerror(errno)));
				close(Socket);
				return -1;
			}

			char Byte = 0;
			iovec Iov{ &Byte, 1 };
			alignas(cmsghdr) char Control[CMSG_SPACE(sizeof(int))] = {};

			msghdr Message{};
			Message.msg_iov = &Iov;
			Message.msg_iovlen = 1;
			Message.msg_control = Control;
			Message.msg_controllen = sizeof(Control);

			int32 MemoryFd = -1;

			if (recvmsg(Socket, &Message, MSG_CMSG_CLOEXEC) > 0)
			{
				for (cmsghdr* ControlHeader = CMSG_FIRSTHDR(&Message); ControlHeader; ControlHeader = CMSG_NXTHDR(&Message, ControlHeader))
				{
					if (ControlHeader->cmsg_level == SOL_SOCKET && ControlHeader->cmsg_type == SCM_RIGHTS)
					{
						FMemory::Memcpy(&MemoryFd, CMSG_DATA(ControlHeader), sizeof(int));
					}
				}
			}

			if (MemoryFd < 0)
			{
				OutError = FString::Printf(TEXT("the sender's socket did not send an fd: %s"), UTF8_TO_TCHAR(strerror(errno)));
			}

			close(Socket);
			return MemoryFd;
		}

		//~ Begin FRunnable interface
		virtual uint32 Run() override
		{
			while (!bStopping)
			{
				TArray<pollfd, TInlineAllocator<UE::SharedMemoryMedia::SenderNumBuffers>> PollFds;
				{
					FScopeLock Lock(&CriticalSection);

					for (const FEntry& Entry : Entries)
					{
						PollFds.Add({ Entry.ListenFd, POLLIN, 0 });
					}
				}

				if (PollFds.IsEmpty())
				{
					FPlatformProcess::SleepNoStats(0.1f);
					continue;
				}

				// The timeout bounds how long Stop and newly added textures wait.
				if (poll(PollFds.GetData(), PollFds.Num(), 100 /* ms */) <= 0)
				{
					continue;
				}

				for (const pollfd& PollFd : PollFds)
				{
					if (PollFd.revents & POLLIN)
					{
						ServeConnection(PollFd.fd);
					}
				}
			}

			return 0;
		}

		virtual void Stop() override
		{
			bStopping = true;
		}
		//~ End FRunnable interface

	private:

		struct FEntry
		{
			FGuid Guid;
			int32 ListenFd = -1;
			int32 MemoryFd = -1;
		};

		void ServeConnection(int32 ListenFd)
		{
			// Held while serving, so that Remove cannot close the fds in use.
			FScopeLock Lock(&CriticalSection);

			const FEntry* Entry = Entries.FindByPredicate([ListenFd](const FEntry& Candidate) { return Candidate.ListenFd == ListenFd; });

			if (!Entry)
			{
				return;
			}

			const int32 Connection = accept4(ListenFd, nullptr, nullptr, SOCK_CLOEXEC);

			// EAGAIN means no pending connection, so nothing to serve.
			if (Connection < 0)
			{
				return;
			}

			// Abstract sockets have no file permissions, so check who is asking.
			ucred PeerCredentials{};
			socklen_t PeerCredentialsLength = sizeof(PeerCredentials);

			if (getsockopt(Connection, SOL_SOCKET, SO_PEERCRED, &PeerCredentials, &PeerCredentialsLength) != 0 || PeerCredentials.uid != geteuid())
			{
				UE_LOGF(LogSharedMemoryMedia, Warning, "Refused shared texture %ls to process %d of another user.",
					*Entry->Guid.ToString(), int32(PeerCredentials.pid));

				close(Connection);
				return;
			}

			char Byte = 'M';
			iovec Iov{ &Byte, 1 };
			alignas(cmsghdr) char Control[CMSG_SPACE(sizeof(int))] = {};

			msghdr Message{};
			Message.msg_iov = &Iov;
			Message.msg_iovlen = 1;
			Message.msg_control = Control;
			Message.msg_controllen = sizeof(Control);

			cmsghdr* ControlHeader = CMSG_FIRSTHDR(&Message);
			ControlHeader->cmsg_level = SOL_SOCKET;
			ControlHeader->cmsg_type = SCM_RIGHTS;
			ControlHeader->cmsg_len = CMSG_LEN(sizeof(int));
			FMemory::Memcpy(CMSG_DATA(ControlHeader), &Entry->MemoryFd, sizeof(int));

			if (sendmsg(Connection, &Message, MSG_NOSIGNAL | MSG_DONTWAIT) < 0)
			{
				UE_LOGF(LogSharedMemoryMedia, Warning, "Could not send shared texture %ls to process %d: %s",
					*Entry->Guid.ToString(), int32(PeerCredentials.pid), strerror(errno));
			}

			close(Connection);
		}

		FCriticalSection CriticalSection;
		TArray<FEntry> Entries;
		std::atomic<bool> bStopping = false;
		FRunnableThread* Thread = nullptr;
	};
#endif // PLATFORM_LINUX
}

TSharedPtr<FSharedMemoryMediaPlatform> FSharedMemoryMediaPlatformVulkan::CreateInstance()
{
	return MakeShared<FSharedMemoryMediaPlatformVulkan>();
}

FSharedMemoryMediaPlatformVulkan::FSharedMemoryMediaPlatformVulkan()
{
	// Load the entry points and report a missing extension when the capture or player starts.
	UE::SharedMemoryMediaVulkan::Private::FVulkanApi::Get();
}

FSharedMemoryMediaPlatformVulkan::~FSharedMemoryMediaPlatformVulkan()
{
	for (uint32 BufferIdx = 0; BufferIdx < UE::SharedMemoryMedia::SenderNumBuffers; ++BufferIdx)
	{
		ReleaseSharedTexture(BufferIdx);
	}
}

FTextureRHIRef FSharedMemoryMediaPlatformVulkan::CreateSharedTexture(EPixelFormat Format, bool bSrgb, int32 Width, int32 Height, const FGuid& Guid, uint32 BufferIdx, bool bCrossGpu)
{
	using namespace UE::SharedMemoryMediaVulkan::Private;

	check(IsInRenderingThread());
	check(BufferIdx < UE::SharedMemoryMedia::SenderNumBuffers);
	check(!TextureInfoRegions[BufferIdx]);

	const FVulkanApi& Api = FVulkanApi::Get();

	if (!bCrossGpu && !Api.bSupportsExternalMemory)
	{
		return nullptr;
	}

	FSharedTextureInfo Info;
	FMemory::Memcpy(Info.DeviceUUID, Api.DeviceUUID, VK_UUID_SIZE);
	FMemory::Memcpy(Info.DriverUUID, Api.DriverUUID, VK_UUID_SIZE);
	Info.PixelFormat = Format;
	Info.bSrgb = bSrgb ? 1 : 0;
	Info.ImageFormat = uint32(GPixelFormats[Format].PlatformFormat);
	Info.Width = uint32(Width);
	Info.Height = uint32(Height);

	if (bCrossGpu)
	{
		Info.Version = FSharedTextureInfo::HostBufferVersion;
		Info.HandleType = VK_EXTERNAL_MEMORY_HANDLE_TYPE_HOST_ALLOCATION_BIT_EXT;
		FTextureRHIRef Texture = CreateCrossGpuTexture(Guid, Info, true);
		if (!Texture) { return nullptr; }
		TextureInfoRegions[BufferIdx] = PublishTextureInfo(Guid, Info);
		if (!TextureInfoRegions[BufferIdx])
		{
#if PLATFORM_LINUX
			if (FdBroker) { FdBroker->Remove(Guid); }
#endif
			return nullptr;
		}
		SharedTextureGuids[BufferIdx] = Guid;
		return Texture;
	}

	if (Info.ImageFormat == VK_FORMAT_UNDEFINED || !CanCreateImage(Api, Info, true))
	{
		UE_LOGF(LogSharedMemoryMedia, Error, "This Vulkan device cannot share %dx%d images of EPixelFormat %d (VkFormat %u) with other processes.",
			Width, Height, int32(Format), Info.ImageFormat);

		return nullptr;
	}

	FSharedVulkanImage* SharedImage = new FSharedVulkanImage();
	bool bSucceeded = false;

	// Nothing was submitted for the image yet if this fails, so it can be destroyed right away.
	ON_SCOPE_EXIT
	{
		if (!bSucceeded)
		{
			FDeferredImageRelease::Destroy(SharedImage);
		}
	};

	SharedImage->Image = CreateSharedImage(Api, Info);

	if (SharedImage->Image == VK_NULL_HANDLE)
	{
		return nullptr;
	}

	VkImageMemoryRequirementsInfo2 RequirementsInfo{};
	RequirementsInfo.sType = VK_STRUCTURE_TYPE_IMAGE_MEMORY_REQUIREMENTS_INFO_2;
	RequirementsInfo.image = SharedImage->Image;

	VkMemoryRequirements2 Requirements{};
	Requirements.sType = VK_STRUCTURE_TYPE_MEMORY_REQUIREMENTS_2;

	Api.GetImageMemoryRequirements2(Api.Device, &RequirementsInfo, &Requirements);

	Info.AllocationSize = Requirements.memoryRequirements.size;
	Info.MemoryTypeIndex = FindMemoryTypeIndex(Api, Requirements.memoryRequirements.memoryTypeBits);

	// Always dedicated, which some drivers require for external images, and which the receiver then also uses.
	VkMemoryDedicatedAllocateInfo DedicatedInfo{};
	DedicatedInfo.sType = VK_STRUCTURE_TYPE_MEMORY_DEDICATED_ALLOCATE_INFO;
	DedicatedInfo.image = SharedImage->Image;

	VkExportMemoryAllocateInfo ExportInfo{};
	ExportInfo.sType = VK_STRUCTURE_TYPE_EXPORT_MEMORY_ALLOCATE_INFO;
	ExportInfo.pNext = &DedicatedInfo;
	ExportInfo.handleTypes = SharedHandleType;

#if PLATFORM_WINDOWS
	const FString HandleName = GetSharedHandleName(Guid);

	VkExportMemoryWin32HandleInfoKHR ExportWin32Info{};
	ExportWin32Info.sType = VK_STRUCTURE_TYPE_EXPORT_MEMORY_WIN32_HANDLE_INFO_KHR;
	ExportWin32Info.pNext = ExportInfo.pNext;
	ExportWin32Info.dwAccess = GENERIC_ALL;
	ExportWin32Info.name = *HandleName;
	ExportInfo.pNext = &ExportWin32Info;
#endif

	VkMemoryAllocateInfo AllocateInfo{};
	AllocateInfo.sType = VK_STRUCTURE_TYPE_MEMORY_ALLOCATE_INFO;
	AllocateInfo.pNext = &ExportInfo;
	AllocateInfo.allocationSize = Info.AllocationSize;
	AllocateInfo.memoryTypeIndex = Info.MemoryTypeIndex;

	VkResult Result = Api.AllocateMemory(Api.Device, &AllocateInfo, Api.Allocator, &SharedImage->Memory);

	if (Result == VK_SUCCESS)
	{
		Result = Api.BindImageMemory(Api.Device, SharedImage->Image, SharedImage->Memory, 0);
	}

	if (Result != VK_SUCCESS)
	{
		UE_LOGF(LogSharedMemoryMedia, Error, "Allocating %llu bytes of exportable memory (type %u) for a %dx%d shared image failed with %d.",
			Info.AllocationSize, Info.MemoryTypeIndex, Width, Height, int32(Result));

		return nullptr;
	}

#if PLATFORM_WINDOWS
	VkMemoryGetWin32HandleInfoKHR GetHandleInfo{};
	GetHandleInfo.sType = VK_STRUCTURE_TYPE_MEMORY_GET_WIN32_HANDLE_INFO_KHR;
	GetHandleInfo.memory = SharedImage->Memory;
	GetHandleInfo.handleType = SharedHandleType;

	HANDLE SharedHandle = nullptr;
	Result = Api.GetMemoryWin32HandleKHR(Api.Device, &GetHandleInfo, &SharedHandle);

	if (Result != VK_SUCCESS || !SharedHandle)
	{
		UE_LOGF(LogSharedMemoryMedia, Error, "vkGetMemoryWin32HandleKHR(%ls) failed with %d.", *HandleName, int32(Result));
		return nullptr;
	}

	SharedHandles[BufferIdx] = SharedHandle;
#elif PLATFORM_LINUX
	VkMemoryGetFdInfoKHR GetFdInfo{};
	GetFdInfo.sType = VK_STRUCTURE_TYPE_MEMORY_GET_FD_INFO_KHR;
	GetFdInfo.memory = SharedImage->Memory;
	GetFdInfo.handleType = SharedHandleType;

	int MemoryFd = -1;
	Result = Api.GetMemoryFdKHR(Api.Device, &GetFdInfo, &MemoryFd);

	if (Result != VK_SUCCESS || MemoryFd < 0)
	{
		UE_LOGF(LogSharedMemoryMedia, Error, "vkGetMemoryFdKHR failed with %d.", int32(Result));
		return nullptr;
	}

	if (!FdBroker)
	{
		FdBroker = MakeUnique<FFdBroker>();
	}

	if (!FdBroker->Add(Guid, MemoryFd))
	{
		return nullptr;
	}
#endif

	SharedTextureGuids[BufferIdx] = Guid;

	TextureInfoRegions[BufferIdx] = PublishTextureInfo(Guid, Info);
	if (!TextureInfoRegions[BufferIdx])
	{
		ReleaseSharedTexture(BufferIdx);
		return nullptr;
	}

	bSucceeded = true;

	FTextureRHIRef Texture = CreateRHITexture(SharedImage, Info);

	// A new image is in the undefined layout, bring it to the state the RHI tracks for the texture. Then release it, so
	// that the first BeginSharedAccess has a release to match, like every later one.
	FRHICommandListImmediate& RHICmdList = FRHICommandListImmediate::Get();
	RHICmdList.Transition(FRHITransitionInfo(Texture, ERHIAccess::Discard, ERHIAccess::SRVMask));
	EndSharedAccess(RHICmdList, Texture);

	return Texture;
}

void FSharedMemoryMediaPlatformVulkan::ReleaseSharedTexture(uint32 BufferIdx)
{
	using namespace UE::SharedMemoryMediaVulkan::Private;

	check(BufferIdx < UE::SharedMemoryMedia::SenderNumBuffers);

	if (TextureInfoRegions[BufferIdx])
	{
		static_cast<FSharedTextureInfo*>(TextureInfoRegions[BufferIdx]->GetAddress())->Magic = 0;

		FPlatformMemory::UnmapNamedSharedMemoryRegion(TextureInfoRegions[BufferIdx]);
		TextureInfoRegions[BufferIdx] = nullptr;
	}

	// The image and its memory belong to the RHI texture. Receivers that imported the memory keep it alive.
#if PLATFORM_WINDOWS
	if (SharedHandles[BufferIdx])
	{
		::CloseHandle(SharedHandles[BufferIdx]);
		SharedHandles[BufferIdx] = nullptr;
	}
#elif PLATFORM_LINUX
	if (FdBroker && SharedTextureGuids[BufferIdx].IsValid())
	{
		FdBroker->Remove(SharedTextureGuids[BufferIdx]);
	}
#endif

	SharedTextureGuids[BufferIdx].Invalidate();
}

FTextureRHIRef FSharedMemoryMediaPlatformVulkan::OpenSharedTextureByGuid(const FGuid& Guid, FSharedMemoryMediaTextureDescription& OutTextureDescription)
{
	using namespace UE::SharedMemoryMediaVulkan::Private;

	const FVulkanApi& Api = FVulkanApi::Get();

	FSharedTextureInfo Info;

	if (!ReadSharedTextureInfo(Guid, Info))
	{
		LogOpenFailure(Guid, TEXT("the sender did not publish it as a Vulkan texture. Sender and receiver must both use the Vulkan RHI."));
		return nullptr;
	}

	if (Info.Version == FSharedTextureInfo::HostBufferVersion)
	{
		FTextureRHIRef Texture;
		ENQUEUE_RENDER_COMMAND(SharedMemoryMediaVulkanOpenCrossGpuTexture)([this, &Texture, Guid, Info](FRHICommandListImmediate& RHICmdList) mutable
		{
			Texture = CreateCrossGpuTexture(Guid, Info, false);
		});
		FlushRenderingCommands();
		if (Texture)
		{
			SetTextureDescription(Info, OutTextureDescription);
		}
		return Texture;
	}

	if (!Api.bSupportsExternalMemory) { return nullptr; }

	if (FMemory::Memcmp(Info.DeviceUUID, Api.DeviceUUID, VK_UUID_SIZE) != 0 || FMemory::Memcmp(Info.DriverUUID, Api.DriverUUID, VK_UUID_SIZE) != 0)
	{
		LogOpenFailure(Guid, TEXT("the sender uses a different GPU or driver. Vulkan textures are only shared on the same GPU."));
		return nullptr;
	}

	if (Info.PixelFormat >= PF_MAX || uint32(GPixelFormats[Info.PixelFormat].PlatformFormat) != Info.ImageFormat || Info.HandleType != SharedHandleType
		|| Info.Layout != SharedImageLayout)
	{
		LogOpenFailure(Guid, FString::Printf(TEXT("its EPixelFormat %u, VkFormat %u, handle type 0x%x or layout %u do not match this process."),
			Info.PixelFormat, Info.ImageFormat, Info.HandleType, Info.Layout));

		return nullptr;
	}

	FSharedVulkanImage* SharedImage = new FSharedVulkanImage();
	bool bSucceeded = false;

	ON_SCOPE_EXIT
	{
		if (!bSucceeded)
		{
			FDeferredImageRelease::Destroy(SharedImage);
		}
	};

	SharedImage->Image = CreateSharedImage(Api, Info);

	if (SharedImage->Image == VK_NULL_HANDLE)
	{
		return nullptr;
	}

	VkMemoryDedicatedAllocateInfo DedicatedInfo{};
	DedicatedInfo.sType = VK_STRUCTURE_TYPE_MEMORY_DEDICATED_ALLOCATE_INFO;
	DedicatedInfo.image = SharedImage->Image;

	VkMemoryAllocateInfo AllocateInfo{};
	AllocateInfo.sType = VK_STRUCTURE_TYPE_MEMORY_ALLOCATE_INFO;
	AllocateInfo.allocationSize = Info.AllocationSize;
	AllocateInfo.memoryTypeIndex = Info.MemoryTypeIndex;

#if PLATFORM_WINDOWS
	const FString HandleName = GetSharedHandleName(Guid);

	VkImportMemoryWin32HandleInfoKHR ImportInfo{};
	ImportInfo.sType = VK_STRUCTURE_TYPE_IMPORT_MEMORY_WIN32_HANDLE_INFO_KHR;
	ImportInfo.pNext = &DedicatedInfo;
	ImportInfo.handleType = SharedHandleType;
	ImportInfo.name = *HandleName;
	AllocateInfo.pNext = &ImportInfo;

	VkResult Result = Api.AllocateMemory(Api.Device, &AllocateInfo, Api.Allocator, &SharedImage->Memory);
#elif PLATFORM_LINUX
	FString ReceiveError;
	const int32 MemoryFd = FFdBroker::ReceiveFd(Guid, ReceiveError);

	if (MemoryFd < 0)
	{
		LogOpenFailure(Guid, ReceiveError);
		return nullptr;
	}

	VkImportMemoryFdInfoKHR ImportInfo{};
	ImportInfo.sType = VK_STRUCTURE_TYPE_IMPORT_MEMORY_FD_INFO_KHR;
	ImportInfo.pNext = &DedicatedInfo;
	ImportInfo.handleType = SharedHandleType;
	ImportInfo.fd = MemoryFd;
	AllocateInfo.pNext = &ImportInfo;

	VkResult Result = Api.AllocateMemory(Api.Device, &AllocateInfo, Api.Allocator, &SharedImage->Memory);

	// A successful import owns the fd
	if (Result != VK_SUCCESS)
	{
		close(MemoryFd);
	}
#endif

	if (Result == VK_SUCCESS)
	{
		Result = Api.BindImageMemory(Api.Device, SharedImage->Image, SharedImage->Memory, 0);
	}

	if (Result != VK_SUCCESS)
	{
		LogOpenFailure(Guid, FString::Printf(TEXT("importing its memory failed with %d."), int32(Result)));
		return nullptr;
	}

	bSucceeded = true;

	FTextureRHIRef Texture;

	// The RHI records commands for a new texture. The first BeginSharedAccess gives the image its layout and contents.
	ENQUEUE_RENDER_COMMAND(SharedMemoryMediaVulkanOpenTexture)([&Texture, SharedImage, Info](FRHICommandListImmediate& RHICmdList)
	{
		Texture = CreateRHITexture(SharedImage, Info);
	});

	// The player opens textures on the game thread and needs the texture now. It only happens when the sender (re)creates them.
	FlushRenderingCommands();

	SetTextureDescription(Info, OutTextureDescription);

	return Texture;
}

FTextureRHIRef FSharedMemoryMediaPlatformVulkan::CreateCrossGpuTexture(const FGuid& Guid, UE::SharedMemoryMediaVulkan::Private::FSharedTextureInfo& Info, bool bSender)
{
	using namespace UE::SharedMemoryMediaVulkan::Private;
	check(IsInRenderingThread());
	const FVulkanApi& Api = FVulkanApi::Get();
	if (!Api.bSupportsHostMemory)
	{
		LogOpenFailure(Guid, TEXT("cross-GPU Vulkan sharing requires VK_EXT_external_memory_host. Disable Cross GPU for same-GPU sharing."));
		return nullptr;
	}
	if (Info.PixelFormat == PF_Unknown || Info.PixelFormat >= PF_MAX || !Info.Width || !Info.Height
		|| Info.Width > Api.MaxImageDimension2D || Info.Height > Api.MaxImageDimension2D
		|| Info.HandleType != VK_EXTERNAL_MEMORY_HANDLE_TYPE_HOST_ALLOCATION_BIT_EXT || Info.Layout != SharedImageLayout
		|| Info.Tiling != VK_IMAGE_TILING_OPTIMAL || Info.Usage != SharedImageUsage || Info.CreateFlags != 0
		|| uint32(GPixelFormats[Info.PixelFormat].PlatformFormat) != Info.ImageFormat || Info.ImageFormat == VK_FORMAT_UNDEFINED
		|| IsDepthOrStencilFormat(EPixelFormat(Info.PixelFormat))
		|| GPixelFormats[Info.PixelFormat].BlockSizeX != 1 || GPixelFormats[Info.PixelFormat].BlockSizeY != 1
		|| GPixelFormats[Info.PixelFormat].BlockSizeZ != 1 || !GPixelFormats[Info.PixelFormat].BlockBytes)
	{
		LogOpenFailure(Guid, TEXT("unsupported cross-GPU texture dimensions or pixel format."));
		return nullptr;
	}
	if (!CanCreateImage(Api, Info, false))
	{
		LogOpenFailure(Guid, TEXT("this GPU does not support the local cross-GPU image format, usage or dimensions."));
		return nullptr;
	}

	VkPhysicalDeviceExternalBufferInfo ExternalInfo{};
	ExternalInfo.sType = VK_STRUCTURE_TYPE_PHYSICAL_DEVICE_EXTERNAL_BUFFER_INFO;
	ExternalInfo.usage = VK_BUFFER_USAGE_TRANSFER_SRC_BIT | VK_BUFFER_USAGE_TRANSFER_DST_BIT;
	ExternalInfo.handleType = VK_EXTERNAL_MEMORY_HANDLE_TYPE_HOST_ALLOCATION_BIT_EXT;
	VkExternalBufferProperties ExternalProperties{};
	ExternalProperties.sType = VK_STRUCTURE_TYPE_EXTERNAL_BUFFER_PROPERTIES;
	Api.GetPhysicalDeviceExternalBufferProperties(Api.PhysicalDevice, &ExternalInfo, &ExternalProperties);
	const VkExternalMemoryFeatureFlags Features = ExternalProperties.externalMemoryProperties.externalMemoryFeatures;
	if (!(Features & VK_EXTERNAL_MEMORY_FEATURE_IMPORTABLE_BIT) || (Features & VK_EXTERNAL_MEMORY_FEATURE_DEDICATED_ONLY_BIT))
	{
		// Vulkan host-pointer imports cannot use a dedicated buffer allocation (VUID-VkMemoryAllocateInfo-pNext-02806).
		LogOpenFailure(Guid, TEXT("this GPU cannot import non-dedicated host allocations for transfer buffers."));
		return nullptr;
	}

	FSharedVulkanImage* SharedImage = new FSharedVulkanImage();
	bool bSucceeded = false;
	ON_SCOPE_EXIT
	{
		if (!bSucceeded) { FDeferredImageRelease::Destroy(SharedImage); }
	};
	SharedImage->CrossGpu = MakeShared<FCrossGpuTransfer, ESPMode::ThreadSafe>();
	FCrossGpuTransfer& Transfer = *SharedImage->CrossGpu;
	Transfer.Width = Info.Width;
	Transfer.Height = Info.Height;
	Transfer.bSender = bSender;

	VkExternalMemoryBufferCreateInfo ExternalBufferInfo{};
	ExternalBufferInfo.sType = VK_STRUCTURE_TYPE_EXTERNAL_MEMORY_BUFFER_CREATE_INFO;
	ExternalBufferInfo.handleTypes = ExternalInfo.handleType;
	VkBufferCreateInfo BufferInfo{};
	BufferInfo.sType = VK_STRUCTURE_TYPE_BUFFER_CREATE_INFO;
	BufferInfo.pNext = &ExternalBufferInfo;
	BufferInfo.size = uint64(Info.Width) * Info.Height * GPixelFormats[Info.PixelFormat].BlockBytes;
	BufferInfo.usage = ExternalInfo.usage;
	BufferInfo.sharingMode = VK_SHARING_MODE_EXCLUSIVE;
	VkResult Result = Api.CreateBuffer(Api.Device, &BufferInfo, Api.Allocator, &Transfer.Buffer);
	if (Result != VK_SUCCESS)
	{
		LogOpenFailure(Guid, FString::Printf(TEXT("creating its cross-GPU transfer buffer failed with %d."), int32(Result)));
		return nullptr;
	}

	VkMemoryRequirements Requirements{};
	Api.GetBufferMemoryRequirements(Api.Device, Transfer.Buffer, &Requirements);
	// 64 KiB also covers ordinary Windows mapping alignment. Check the receiver's requirements independently.
	const uint64 Alignment = FMath::Max<uint64>(Api.HostPointerAlignment, 65536);
	if (bSender) { Info.AllocationSize = Align(Requirements.size, Alignment); }
	if (Info.AllocationSize < Requirements.size || Info.AllocationSize % Api.HostPointerAlignment != 0 || Info.AllocationSize > SIZE_T(-1))
	{
		LogOpenFailure(Guid, TEXT("the shared allocation does not meet this GPU's size/alignment requirements."));
		return nullptr;
	}
#if PLATFORM_LINUX
	if (bSender)
	{
		Transfer.Region = CreateCrossGpuHostMemory(SIZE_T(Info.AllocationSize), SIZE_T(Api.HostPointerAlignment));
	}
	else
	{
		FString Error;
		const int32 MemoryFd = FFdBroker::ReceiveFd(Guid, Error);
		if (MemoryFd < 0) { LogOpenFailure(Guid, Error); return nullptr; }
		Transfer.Region = MapCrossGpuHostMemory(MemoryFd, SIZE_T(Info.AllocationSize), SIZE_T(Api.HostPointerAlignment));
	}
#else
	const FGuid BufferGuid(Guid.A ^ 0x43475055, Guid.B, Guid.C, Guid.D);
	Transfer.Region = FPlatformMemory::MapNamedSharedMemoryRegion(BufferGuid.ToString(EGuidFormats::DigitsWithHyphensInBraces), bSender,
		FPlatformMemory::ESharedMemoryAccess::Read | FPlatformMemory::ESharedMemoryAccess::Write, SIZE_T(Info.AllocationSize));
#endif
	if (!Transfer.Region || UPTRINT(Transfer.Region->GetAddress()) % Api.HostPointerAlignment != 0)
	{
		LogOpenFailure(Guid, TEXT("could not map an aligned cross-GPU host allocation."));
		return nullptr;
	}

	VkMemoryHostPointerPropertiesEXT HostProperties{};
	HostProperties.sType = VK_STRUCTURE_TYPE_MEMORY_HOST_POINTER_PROPERTIES_EXT;
	Result = Api.GetMemoryHostPointerPropertiesEXT(Api.Device, ExternalInfo.handleType, Transfer.Region->GetAddress(), &HostProperties);
	uint32 MemoryTypeIndex = MAX_uint32;
	const VkMemoryPropertyFlags RequiredFlags = VK_MEMORY_PROPERTY_HOST_VISIBLE_BIT | VK_MEMORY_PROPERTY_HOST_COHERENT_BIT;
	for (uint32 Index = 0; Index < Api.MemoryProperties.memoryTypeCount; ++Index)
	{
		if ((Requirements.memoryTypeBits & HostProperties.memoryTypeBits & (1u << Index))
			&& (Api.MemoryProperties.memoryTypes[Index].propertyFlags & RequiredFlags) == RequiredFlags)
		{
			MemoryTypeIndex = Index;
			break;
		}
	}
	if (Result != VK_SUCCESS || MemoryTypeIndex == MAX_uint32)
	{
		LogOpenFailure(Guid, TEXT("this GPU cannot import the shared allocation as coherent host-visible memory."));
		return nullptr;
	}
	VkImportMemoryHostPointerInfoEXT ImportInfo{};
	ImportInfo.sType = VK_STRUCTURE_TYPE_IMPORT_MEMORY_HOST_POINTER_INFO_EXT;
	ImportInfo.handleType = ExternalInfo.handleType;
	ImportInfo.pHostPointer = Transfer.Region->GetAddress();
	VkMemoryAllocateInfo AllocateInfo{};
	AllocateInfo.sType = VK_STRUCTURE_TYPE_MEMORY_ALLOCATE_INFO;
	AllocateInfo.pNext = &ImportInfo;
	AllocateInfo.allocationSize = Info.AllocationSize;
	AllocateInfo.memoryTypeIndex = MemoryTypeIndex;
	Result = Api.AllocateMemory(Api.Device, &AllocateInfo, Api.Allocator, &Transfer.Memory);
	if (Result == VK_SUCCESS) { Result = Api.BindBufferMemory(Api.Device, Transfer.Buffer, Transfer.Memory, 0); }
	if (Result != VK_SUCCESS)
	{
		// Some platforms cannot import a host allocation more than once on the same physical GPU. Never use a failed import.
		LogOpenFailure(Guid, FString::Printf(TEXT("importing/binding its cross-GPU buffer failed with %d."), int32(Result)));
		return nullptr;
	}

	// Each device chooses its own native image layout. No image layout, row pitch or memory type crosses the process boundary.
	SharedImage->Image = CreateSharedImage(Api, Info, false);
	if (!SharedImage->Image) { return nullptr; }
	VkImageMemoryRequirementsInfo2 ImageRequirementsInfo{};
	ImageRequirementsInfo.sType = VK_STRUCTURE_TYPE_IMAGE_MEMORY_REQUIREMENTS_INFO_2;
	ImageRequirementsInfo.image = SharedImage->Image;
	VkMemoryRequirements2 ImageRequirements{};
	ImageRequirements.sType = VK_STRUCTURE_TYPE_MEMORY_REQUIREMENTS_2;
	Api.GetImageMemoryRequirements2(Api.Device, &ImageRequirementsInfo, &ImageRequirements);
	VkMemoryDedicatedAllocateInfo DedicatedImageInfo{};
	DedicatedImageInfo.sType = VK_STRUCTURE_TYPE_MEMORY_DEDICATED_ALLOCATE_INFO;
	DedicatedImageInfo.image = SharedImage->Image;
	AllocateInfo.pNext = &DedicatedImageInfo;
	AllocateInfo.allocationSize = ImageRequirements.memoryRequirements.size;
	AllocateInfo.memoryTypeIndex = FindMemoryTypeIndex(Api, ImageRequirements.memoryRequirements.memoryTypeBits);
	Result = Api.AllocateMemory(Api.Device, &AllocateInfo, Api.Allocator, &SharedImage->Memory);
	if (Result == VK_SUCCESS) { Result = Api.BindImageMemory(Api.Device, SharedImage->Image, SharedImage->Memory, 0); }
	if (Result != VK_SUCCESS)
	{
		LogOpenFailure(Guid, FString::Printf(TEXT("allocating its local cross-GPU image failed with %d."), int32(Result)));
		return nullptr;
	}

#if PLATFORM_LINUX
	if (bSender)
	{
		// The broker owns its descriptor; the mapping retains a separate one until GPU retirement.
		const int32 MemoryFd = static_cast<FPlatformMemory::FUnixSharedMemoryRegion*>(Transfer.Region)->GetFileDescriptor();
		const int32 BrokerFd = fcntl(MemoryFd, F_DUPFD_CLOEXEC, 0);
		if (BrokerFd < 0) { LogOpenFailure(Guid, TEXT("could not duplicate the cross-GPU host allocation descriptor.")); return nullptr; }
		if (!FdBroker) { FdBroker = MakeUnique<FFdBroker>(); }
		if (!FdBroker->Add(Guid, BrokerFd)) { return nullptr; }
	}
#endif
	SharedImage->CrossGpuTexture = MakeShared<FCrossGpuTexture, ESPMode::ThreadSafe>();
	SharedImage->CrossGpuTexture->Transfer = SharedImage->CrossGpu;
	FTextureRHIRef Texture = CreateRHITexture(SharedImage, Info);
	bSucceeded = true; // The RHI texture's delete callback now owns SharedImage, including both allocations.
	{
		FScopeLock Lock(&CrossGpuTexturesCriticalSection);
		for (auto It = CrossGpuTextures.CreateIterator(); It; ++It)
		{
			if (!It.Value().IsValid()) { It.RemoveCurrent(); }
		}
		CrossGpuTextures.Add(Texture.GetReference(), SharedImage->CrossGpuTexture);
	}
	FRHICommandListImmediate::Get().Transition(FRHITransitionInfo(Texture, ERHIAccess::Discard, ERHIAccess::SRVMask));
	UE_LOGF(LogSharedMemoryMedia, Log, "Vulkan cross-GPU %s %ls: %ux%u, %llu bytes via a GPU-accessible shared host buffer (memory type %u).",
		bSender ? "sender" : "receiver", *Guid.ToString(), Info.Width, Info.Height, Info.AllocationSize, MemoryTypeIndex);
	return Texture;
}

bool FSharedMemoryMediaPlatformVulkan::CrossGpuAccess(FRHICommandList& RHICmdList, FRHITexture* Texture, bool bBegin)
{
	using namespace UE::SharedMemoryMediaVulkan::Private;
	TSharedPtr<FCrossGpuTransfer, ESPMode::ThreadSafe> Transfer;
	{
		FScopeLock Lock(&CrossGpuTexturesCriticalSection);
		if (const auto* Entry = CrossGpuTextures.Find(Texture))
		{
			if (const auto Registration = Entry->Pin()) { Transfer = Registration->Transfer; }
		}
	}
	if (!Transfer) { return false; }
	if (bBegin == Transfer->bSender) { return true; }

	// The existing frame-ready/ack protocol waits on GPU fences after these copies. Coherent host memory and the
	// HOST domain barriers make the completed DMA writes visible to the other device without any CPU pixel copy.
	RHICmdList.EnqueueLambda(TEXT("SharedMemoryMediaVulkanCrossGpuCopy"),
		[TextureRef = FTextureRHIRef(Texture), Transfer](FRHICommandListBase& ExecutingCmdList)
	{
		const FVulkanApi& Api = FVulkanApi::Get();
		IVulkanDynamicRHI* VulkanRHI = GetIVulkanDynamicRHI();
		const VkCommandBuffer Commands = VulkanRHI->RHIGetVkCommandBuffer(ExecutingCmdList);
		const bool bSender = Transfer->bSender;
		const VkAccessFlags ImageAccess = bSender ? VK_ACCESS_TRANSFER_READ_BIT : VK_ACCESS_TRANSFER_WRITE_BIT;
		const VkAccessFlags BufferAccess = bSender ? VK_ACCESS_TRANSFER_WRITE_BIT : VK_ACCESS_TRANSFER_READ_BIT;
		const VkImageLayout CopyLayout = bSender ? VK_IMAGE_LAYOUT_TRANSFER_SRC_OPTIMAL : VK_IMAGE_LAYOUT_TRANSFER_DST_OPTIMAL;
		VkImageMemoryBarrier ImageBarrier{};
		ImageBarrier.sType = VK_STRUCTURE_TYPE_IMAGE_MEMORY_BARRIER;
		ImageBarrier.srcAccessMask = VK_ACCESS_MEMORY_READ_BIT | VK_ACCESS_MEMORY_WRITE_BIT;
		ImageBarrier.dstAccessMask = ImageAccess;
		ImageBarrier.oldLayout = SharedImageLayout;
		ImageBarrier.newLayout = CopyLayout;
		ImageBarrier.srcQueueFamilyIndex = VK_QUEUE_FAMILY_IGNORED;
		ImageBarrier.dstQueueFamilyIndex = VK_QUEUE_FAMILY_IGNORED;
		ImageBarrier.image = VulkanRHI->RHIGetVkImage(TextureRef);
		ImageBarrier.subresourceRange = { VK_IMAGE_ASPECT_COLOR_BIT, 0, 1, 0, 1 };
		VkBufferMemoryBarrier BufferBarrier{};
		BufferBarrier.sType = VK_STRUCTURE_TYPE_BUFFER_MEMORY_BARRIER;
		BufferBarrier.srcAccessMask = bSender ? VK_ACCESS_HOST_READ_BIT : VK_ACCESS_HOST_WRITE_BIT;
		BufferBarrier.dstAccessMask = BufferAccess;
		BufferBarrier.srcQueueFamilyIndex = VK_QUEUE_FAMILY_IGNORED;
		BufferBarrier.dstQueueFamilyIndex = VK_QUEUE_FAMILY_IGNORED;
		BufferBarrier.buffer = Transfer->Buffer;
		BufferBarrier.size = VK_WHOLE_SIZE;
		Api.CmdPipelineBarrier(Commands, VK_PIPELINE_STAGE_ALL_COMMANDS_BIT | VK_PIPELINE_STAGE_HOST_BIT, VK_PIPELINE_STAGE_TRANSFER_BIT,
			0, 0, nullptr, 1, &BufferBarrier, 1, &ImageBarrier);
		VkBufferImageCopy Copy{};
		Copy.imageSubresource = { VK_IMAGE_ASPECT_COLOR_BIT, 0, 0, 1 };
		Copy.imageExtent = { Transfer->Width, Transfer->Height, 1 };
		if (bSender) { Api.CmdCopyImageToBuffer(Commands, ImageBarrier.image, CopyLayout, Transfer->Buffer, 1, &Copy); }
		else { Api.CmdCopyBufferToImage(Commands, Transfer->Buffer, ImageBarrier.image, CopyLayout, 1, &Copy); }
		ImageBarrier.srcAccessMask = ImageAccess;
		ImageBarrier.dstAccessMask = VK_ACCESS_SHADER_READ_BIT;
		ImageBarrier.oldLayout = CopyLayout;
		ImageBarrier.newLayout = SharedImageLayout;
		BufferBarrier.srcAccessMask = BufferAccess;
		BufferBarrier.dstAccessMask = bSender ? VK_ACCESS_HOST_READ_BIT : VK_ACCESS_HOST_WRITE_BIT;
		Api.CmdPipelineBarrier(Commands, VK_PIPELINE_STAGE_TRANSFER_BIT, VK_PIPELINE_STAGE_ALL_COMMANDS_BIT | VK_PIPELINE_STAGE_HOST_BIT,
			0, 0, nullptr, 1, &BufferBarrier, 1, &ImageBarrier);
	});
	return true;
}

void FSharedMemoryMediaPlatformVulkan::BeginSharedAccess(FRHICommandList& RHICmdList, FRHITexture* SharedTexture)
{
	if (!CrossGpuAccess(RHICmdList, SharedTexture, true))
	{
		UE::SharedMemoryMediaVulkan::Private::TransferOwnership(RHICmdList, SharedTexture, true /* bAcquire */);
	}
}

void FSharedMemoryMediaPlatformVulkan::EndSharedAccess(FRHICommandList& RHICmdList, FRHITexture* SharedTexture)
{
	if (!CrossGpuAccess(RHICmdList, SharedTexture, false))
	{
		UE::SharedMemoryMediaVulkan::Private::TransferOwnership(RHICmdList, SharedTexture, false /* bAcquire */);
	}
}

bool FSharedMemoryMediaPlatformVulkan::NeedsSharedAccess() const
{
	return true;
}

void FSharedMemoryMediaPlatformVulkan::LogOpenFailure(const FGuid& Guid, const FString& Reason)
{
	bool bAlreadyReported = false;
	ReportedOpenFailures.Add(Guid, &bAlreadyReported);

	UE_CLOGF(!bAlreadyReported, LogSharedMemoryMedia, Error, "Could not open shared texture %ls: %ls", *Guid.ToString(), *Reason);
}

#if WITH_DEV_AUTOMATION_TESTS
IMPLEMENT_SIMPLE_AUTOMATION_TEST(FSharedMemoryMediaVulkanTextureLifetimeTest,
	"System.Media.SharedMemoryMedia.Vulkan.TextureRegistrationLifetime",
	EAutomationTestFlags::EditorContext | EAutomationTestFlags::EngineFilter)

bool FSharedMemoryMediaVulkanTextureLifetimeTest::RunTest(const FString& Parameters)
{
	using namespace UE::SharedMemoryMediaVulkan::Private;
	if (!GDynamicRHI || GDynamicRHI->GetInterfaceType() != ERHIInterfaceType::Vulkan)
	{
		AddWarning(TEXT("Texture registration lifetime test requires -vulkan."));
		return true;
	}

	bool Results[5] = {};
	ENQUEUE_RENDER_COMMAND(SharedMemoryMediaVulkanTestTextureLifetime)([&Results](FRHICommandListImmediate& RHICmdList)
	{
		FSharedMemoryMediaPlatformVulkan Platform;
		FSharedVulkanImage* Image = new FSharedVulkanImage();
		Image->CrossGpu = MakeShared<FCrossGpuTransfer, ESPMode::ThreadSafe>();
		Image->CrossGpu->bSender = true;
		Image->CrossGpuTexture = MakeShared<FCrossGpuTexture, ESPMode::ThreadSafe>();
		Image->CrossGpuTexture->Transfer = Image->CrossGpu;
		const TWeakPtr<FCrossGpuTransfer, ESPMode::ThreadSafe> DeferredTransfer = Image->CrossGpu;

		// A stable address models immediate allocator reuse. The sender's Begin access only looks up
		// the registration, so no FRHITexture is dereferenced and no Vulkan copy is recorded.
		FRHITexture* ReusedAddress = reinterpret_cast<FRHITexture*>(&Image);
		Platform.CrossGpuTextures.Add(ReusedAddress, Image->CrossGpuTexture);
		Results[0] = Platform.CrossGpuAccess(RHICmdList, ReusedAddress, true);
		const auto DeleteCallback = MakeImageDeleteCallback(Image);
		DeleteCallback.Function(DeleteCallback.UserData);
		Results[1] = DeferredTransfer.IsValid();
		Results[2] = Platform.CrossGpuAccess(RHICmdList, ReusedAddress, true);

		FSharedVulkanImage* Replacement = new FSharedVulkanImage();
		Replacement->CrossGpu = MakeShared<FCrossGpuTransfer, ESPMode::ThreadSafe>();
		Replacement->CrossGpu->bSender = true;
		Replacement->CrossGpuTexture = MakeShared<FCrossGpuTexture, ESPMode::ThreadSafe>();
		Replacement->CrossGpuTexture->Transfer = Replacement->CrossGpu;
		Platform.CrossGpuTextures.Add(ReusedAddress, Replacement->CrossGpuTexture);
		Results[3] = Platform.CrossGpuAccess(RHICmdList, ReusedAddress, true);
		const auto ReplacementDeleteCallback = MakeImageDeleteCallback(Replacement);
		ReplacementDeleteCallback.Function(ReplacementDeleteCallback.UserData);
		Results[4] = Platform.CrossGpuAccess(RHICmdList, ReusedAddress, true);
	});
	FlushRenderingCommands();
	TestTrue(TEXT("Live cross-GPU texture is recognized"), Results[0]);
	TestTrue(TEXT("Transfer survives texture deletion until GPU retirement"), Results[1]);
	TestFalse(TEXT("Native texture reusing the address is not a cross-GPU texture"), Results[2]);
	TestTrue(TEXT("New cross-GPU texture at the same address is recognized"), Results[3]);
	TestFalse(TEXT("Replacement registration also expires before GPU retirement"), Results[4]);
	return true;
}
#endif

#endif // WITH_SHARED_MEMORY_MEDIA_VULKAN
