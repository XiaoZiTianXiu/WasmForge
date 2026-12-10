// Copyright Epic Games, Inc. All Rights Reserved.
// Use of this file is governed by the Unreal Engine End User License Agreement in LICENSE.txt (https://www.unrealengine.com/eula), unless a custom license from Epic governs your use.

#include "GPUTextureTransferModule.h"

#if DVP_SUPPORTED_PLATFORM
#include "D3D11TextureTransfer.h"
#include "D3D12TextureTransfer.h"
#include "RenderingThread.h"
#include "VulkanTextureTransfer.h"
#include "TextureTransferBase.h"

#if WITH_NVAPI
#include "Windows/AllowWindowsPlatformTypes.h"
THIRD_PARTY_INCLUDES_START
#include "dxgi1_3.h"
#include "d3d12.h"
// The two previous includes keep unity builds from breaking on nvapi.h, which expects __d3d12_h__ to be defined.
#include "nvapi.h"
THIRD_PARTY_INCLUDES_END
#include "Windows/HideWindowsPlatformTypes.h"
#endif // WITH_NVAPI
#endif // DVP_SUPPORTED_PLATFORM

#if DVP_SUPPORTED_PLATFORM || (PLATFORM_LINUX && !UE_SERVER)
#define VULKAN_PLATFORM 1
#else
#define VULKAN_PLATFORM 0
#endif

#if VULKAN_PLATFORM
#include "IVulkanDynamicRHI.h"
#endif

#include "CoreMinimal.h"
#include "GPUTextureTransfer.h"
#include "GenericPlatform/GenericPlatformDriver.h"
#include "HAL/PlatformMisc.h"
#include "Misc/App.h"
#include "Misc/CoreDelegates.h"
#include "Modules/ModuleManager.h"

#include <unordered_map>

DEFINE_LOG_CATEGORY(LogGPUTextureTransfer);

static TAutoConsoleVariable<bool> CVarMediaIOEnableGPUDirect(
	TEXT("MediaIO.EnableGPUDirect"), false,
	TEXT("Whether to enable GPU direct for faster video frame copies. (Experimental)"),
	ECVF_RenderThreadSafe);

static TAutoConsoleVariable<bool> CVarMediaIOGPUDirectProfessionalGPUCheck(
	TEXT("MediaIO.GPUDirectProfessionalGPUCheck"), true,
	TEXT("Whether to skip GPUDirect without trying it when NvAPI reports that the GPU isn't an NVIDIA professional GPU. ")
	TEXT("Set to false to let the GPUDirect library decide on every NVIDIA GPU, which takes over a second when it refuses one. ")
	TEXT("Read once, when GPUDirect initializes."),
	ECVF_Default);

namespace
{
	auto ConvertRHI = [](ERHIInterfaceType RHI)
	{
		switch (RHI)
		{
		case ERHIInterfaceType::D3D11: return UE::GPUTextureTransfer::ERHI::D3D11;
		case ERHIInterfaceType::D3D12: return UE::GPUTextureTransfer::ERHI::D3D12;
		case ERHIInterfaceType::Vulkan: return UE::GPUTextureTransfer::ERHI::Vulkan;
		default: return UE::GPUTextureTransfer::ERHI::Invalid;
		}
	};

#if DVP_SUPPORTED_PLATFORM
	/** Whether the GPU the RHI uses is an NVIDIA professional GPU, or unset when NvAPI can't tell. */
	TOptional<bool> IsProfessionalNVIDIAGPU()
	{
		TOptional<bool> bProfessional;
#if WITH_NVAPI
		if (NvAPI_Initialize() != NVAPI_OK)
		{
			return bProfessional;
		}

		NvPhysicalGpuHandle GpuHandles[NVAPI_MAX_PHYSICAL_GPUS] = {};
		NvU32 GpuCount = 0;
		if (NvAPI_EnumPhysicalGPUs(GpuHandles, &GpuCount) == NVAPI_OK)
		{
			for (NvU32 GpuIndex = 0; GpuIndex < GpuCount; ++GpuIndex)
			{
				// NvAPI's device ID holds the PCI device ID in its high 16 bits and the vendor ID in its low 16 bits.
				NvU32 DeviceId = 0, SubSystemId = 0, RevisionId = 0, ExtDeviceId = 0;
				if (NvAPI_GPU_GetPCIIdentifiers(GpuHandles[GpuIndex], &DeviceId, &SubSystemId, &RevisionId, &ExtDeviceId) == NVAPI_OK
					&& (DeviceId >> 16) == GRHIDeviceId)
				{
					const NvAPI_Status Status = NvAPI_GPU_QueryWorkstationFeatureSupport(GpuHandles[GpuIndex], NV_GPU_WORKSTATION_FEATURE_TYPE_PROVIZ);
					if (Status == NVAPI_OK || Status == NVAPI_NOT_SUPPORTED)
					{
						bProfessional = Status == NVAPI_OK;
					}
					break;
				}
			}
		}

		NvAPI_Unload();
#endif // WITH_NVAPI
		return bProfessional;
	}
#endif // DVP_SUPPORTED_PLATFORM
}

bool FGPUTextureTransferModule::IsAvailable()
{
#if DVP_SUPPORTED_PLATFORM
	return FGPUTextureTransferModule::Get().IsInitialized() && FGPUTextureTransferModule::Get().IsEnabled();
#else
	return false;
#endif
}

void FGPUTextureTransferModule::StartupModule()
{
	if (CVarMediaIOEnableGPUDirect.GetValueOnAnyThread())
	{
		FCoreDelegates::OnAllModuleLoadingPhasesComplete.AddRaw(this, &FGPUTextureTransferModule::Initialize);
	}

	CVarMediaIOEnableGPUDirect.AsVariable()->OnChangedDelegate().AddRaw(this, &FGPUTextureTransferModule::OnEnableGPUDirectCVarChange);

	// Defer the following since the module is loaded too early for this call to succeed.
	FCoreDelegates::GetOnPostEngineInit().AddLambda([this]() 
	{
		// Cache this information since GetGPUDriverInfo has to be called on game thread because of a call to GetValueOnGameThread.
		CachedDriverInfo = FPlatformMisc::GetGPUDriverInfo(GRHIAdapterName);
	});
}

void FGPUTextureTransferModule::ShutdownModule()
{
	if (bInitialized)
	{
		UninitializeTextureTransfer();
	}
}

void FGPUTextureTransferModule::Initialize()
{
	if (FApp::CanEverRender())
	{
		if (LoadGPUDirectBinary())
		{
			TransferObjects.AddDefaulted(RHI_MAX);

			InitializeTextureTransfer();
		}
	}
}

UE::GPUTextureTransfer::TextureTransferPtr FGPUTextureTransferModule::GetTextureTransfer()
{
#if DVP_SUPPORTED_PLATFORM
	if (!IsInitialized())
	{
		UE_LOGF(LogGPUTextureTransfer, Warning, "GetTextureTransfer was called without initializing the library. This will cause a hitch since we have to block while waiting for the library to finish initializing.");
		Initialize();

		// Initialization is done on the rendering thread.
		FlushRenderingCommands();
	}
#endif


	if (FApp::CanEverRender())
	{
#if DVP_SUPPORTED_PLATFORM
		UE::GPUTextureTransfer::ERHI SupportedRHI = ConvertRHI(RHIGetInterfaceType());
		if (SupportedRHI == UE::GPUTextureTransfer::ERHI::Invalid) 
		{
			UE_LOGF(LogGPUTextureTransfer, Error, "The current RHI is not supported with GPU Texture Transfer.");
			return nullptr;
		}
	
		const uint8 RHIIndex = static_cast<uint8>(SupportedRHI);
		if (TransferObjects[RHIIndex])
		{
			return TransferObjects[RHIIndex];
		}
#endif
	}
	return nullptr;
}

bool FGPUTextureTransferModule::IsInitialized() const
{
#if DVP_SUPPORTED_PLATFORM
	return bInitialized;
#else
	return false;
#endif
}

bool FGPUTextureTransferModule::IsEnabled() const
{
	return CVarMediaIOEnableGPUDirect.GetValueOnAnyThread();
}

FGPUTextureTransferModule& FGPUTextureTransferModule::Get()
{
	return FModuleManager::LoadModuleChecked<FGPUTextureTransferModule>("GPUTextureTransfer");
}

bool FGPUTextureTransferModule::LoadGPUDirectBinary()
{
#if DVP_SUPPORTED_PLATFORM
	FString GPUDirectPath = FPaths::Combine(FPaths::EngineDir(), TEXT("Binaries/ThirdParty/NVIDIA/GPUDirect"), FPlatformProcess::GetBinariesSubdirectory());
	FPlatformProcess::PushDllDirectory(*GPUDirectPath);

	FString DVPDll;

	DVPDll = TEXT("dvp.dll");

	DVPDll = FPaths::Combine(GPUDirectPath, DVPDll);

	TextureTransferHandle = FPlatformProcess::GetDllHandle(*DVPDll);
	if (TextureTransferHandle == nullptr)
	{
		UE_LOGF(LogGPUTextureTransfer, Display, "Failed to load required library %ls. GPU Texture transfer will not be functional.", *DVPDll);
	}

	FPlatformProcess::PopDllDirectory(*GPUDirectPath);

#endif
	return !!TextureTransferHandle;
}


void FGPUTextureTransferModule::InitializeTextureTransfer()
{
#if DVP_SUPPORTED_PLATFORM

	bool bInitializationSuccess = CachedDriverInfo.IsNVIDIA();

	const bool bRenderDocAttached = FParse::Param(FCommandLine::Get(), TEXT("AttachRenderDoc"));
	if (bRenderDocAttached)
	{
		bInitializationSuccess = false;
		// Render doc clashes with GPU Direct.
		UE_LOGF(LogGPUTextureTransfer, Display, "GPU Texture Transfer disabled because render is attached.")
	}

	if (!bInitializationSuccess)
	{
		return;
	}

	if (!GDynamicRHI)
	{
		return;
	}

	if (ConvertRHI(RHIGetInterfaceType()) == UE::GPUTextureTransfer::ERHI::Invalid)
	{
		UE_LOGF(LogGPUTextureTransfer, Warning, "GPUDirect isn't supported with the %ls RHI; video frames are copied without it.", GDynamicRHI->GetName());
		bInitialized = true;
		return;
	}

	// The library takes over a second to refuse a GPU, so by default skip it on GPUs NvAPI says aren't professional ones.
	// It decides when NvAPI can't tell, or when MediaIO.GPUDirectProfessionalGPUCheck is off.
	const TOptional<bool> bProfessionalGPU = CVarMediaIOGPUDirectProfessionalGPUCheck.GetValueOnAnyThread() ? IsProfessionalNVIDIAGPU() : TOptional<bool>();
	if (bProfessionalGPU.IsSet() && !bProfessionalGPU.GetValue())
	{
		UE_LOGF(LogGPUTextureTransfer, Warning, "GPUDirect isn't used on %ls, which isn't an NVIDIA professional GPU; video frames are copied without it. Set MediaIO.GPUDirectProfessionalGPUCheck to 0 to try GPUDirect anyway.", *GRHIAdapterName);
		bInitialized = true;
		return;
	}

	ENQUEUE_RENDER_COMMAND(InitializeTextureTransfer)([this](FRHICommandListImmediate&)
	{
		UE::GPUTextureTransfer::TextureTransferPtr TextureTransfer;

		UE::GPUTextureTransfer::ERHI RHI = ConvertRHI(RHIGetInterfaceType());

		switch (RHI)
		{
		case UE::GPUTextureTransfer::ERHI::D3D11:
			TextureTransfer = MakeShared<UE::GPUTextureTransfer::Private::FD3D11TextureTransfer>();
			break;
		case UE::GPUTextureTransfer::ERHI::D3D12:
			TextureTransfer = MakeShared<UE::GPUTextureTransfer::Private::FD3D12TextureTransfer>();
			break;
		case UE::GPUTextureTransfer::ERHI::Vulkan:
			TextureTransfer = MakeShared<UE::GPUTextureTransfer::Private::FVulkanTextureTransfer>();
			break;
		default:
			ensureAlways(false);
			break;
		}

		const uint8 RHIIndex = static_cast<uint8>(RHI);
		UE_LOGF(LogGPUTextureTransfer, Display, "Initializing GPU Texture transfer");
		if (TextureTransfer->Initialize())
		{
			TransferObjects[RHIIndex] = TextureTransfer;
		}
		else
		{
			UE_LOGF(LogGPUTextureTransfer, Warning, "GPUDirect isn't supported on %ls; video frames are copied without it.", *GRHIAdapterName);
		}

		bInitialized = true;
	});
#endif // DVP_SUPPORTED_PLATFORM
}

void FGPUTextureTransferModule::UninitializeTextureTransfer()
{
#if DVP_SUPPORTED_PLATFORM
	for (uint8 RhiIt = 1; RhiIt < RHI_MAX; RhiIt++)
	{
		if (const UE::GPUTextureTransfer::TextureTransferPtr& TextureTransfer = TransferObjects[RhiIt])
		{
			TextureTransfer->Uninitialize();
		}
	}
#endif
}

void FGPUTextureTransferModule::OnEnableGPUDirectCVarChange(IConsoleVariable* ConsoleVariable)
{
	if (ConsoleVariable->GetBool() && !IsInitialized())
	{
		Initialize();
	}
}

IMPLEMENT_MODULE(FGPUTextureTransferModule, GPUTextureTransfer);
