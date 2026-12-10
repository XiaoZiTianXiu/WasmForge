// Copyright Epic Games, Inc. All Rights Reserved.
// Use of this file is governed by the Unreal Engine End User License Agreement in LICENSE.txt (https://www.unrealengine.com/eula), unless a custom license from Epic governs your use.

#include "D3D12DeviceAnalytics.h"
#include "D3D12RHIPrivate.h"
#include "RHIDeviceAnalytics.h"

#if !defined(D3D12_CORE_ENABLED)
	#define D3D12_CORE_ENABLED 0
#endif

namespace RHI::DeviceAnalytics
{
#if !UE_BUILD_SHIPPING
static_assert(VerifyKeysAreUnique(GD3D12DeviceAnalyticsKeyValues));
#endif

using EKey = ED3D12DeviceAnalyticsKey;

template<typename TValue>
static void EmitD3D12(FRHIDeviceAnalytics& Out, const EKey Key, const TValue Value)
{
	if constexpr (std::is_same_v<TValue, uint64> || std::is_same_v<TValue, int64>
	           || std::is_same_v<TValue, SIZE_T> || std::is_same_v<TValue, unsigned long long>)
	{
		Out.Add(Key, static_cast<int64>(Value));
	}
	else
	{
		Out.Add(Key, static_cast<int32>(Value));
	}
}

#define D3D12_KV_EMIT(Variable, Prefix, Field, Num) \
	EmitD3D12(Out, EKey::RHI_CONCAT(Prefix, Field), Variable.Field);

template<typename TData>
static bool QueryFeature(ID3D12Device* Device, D3D12_FEATURE Feature, TData& OutData)
{
	OutData = {};
	return SUCCEEDED(Device->CheckFeatureSupport(Feature, &OutData, sizeof(OutData)));
}

static void DumpAllOptions(ID3D12Device* Device, FRHIDeviceAnalytics& Out)
{
	#define DUMP_OPTIONS(StructSuffix, KeysIdx) \
		{ \
			D3D12_FEATURE_DATA_D3D12_OPTIONS##StructSuffix Data = {}; \
			if (QueryFeature(Device, D3D12_FEATURE_D3D12_OPTIONS##StructSuffix, Data)) \
			{ \
				D3D12_DEVICE_ANALYTICS_KEYS_OPTIONS##KeysIdx(D3D12_KV_EMIT, Data) \
			} \
		}

	DUMP_OPTIONS(  ,  0)
	DUMP_OPTIONS( 1,  1)
	DUMP_OPTIONS( 2,  2)
	DUMP_OPTIONS( 3,  3)
	DUMP_OPTIONS( 4,  4)
	DUMP_OPTIONS( 5,  5)
	DUMP_OPTIONS( 6,  6)
	DUMP_OPTIONS( 7,  7)
	DUMP_OPTIONS( 8,  8)
	DUMP_OPTIONS( 9,  9)
	DUMP_OPTIONS(10, 10)
	DUMP_OPTIONS(11, 11)
	DUMP_OPTIONS(12, 12)
	DUMP_OPTIONS(13, 13)
	DUMP_OPTIONS(14, 14)
#if D3D12_MAX_FEATURE_OPTIONS >= 15
	DUMP_OPTIONS(15, 15)
#endif
#if D3D12_MAX_FEATURE_OPTIONS >= 16
	DUMP_OPTIONS(16, 16)
#endif
#if D3D12_MAX_FEATURE_OPTIONS >= 17
	DUMP_OPTIONS(17, 17)
#endif
#if D3D12_MAX_FEATURE_OPTIONS >= 18
	DUMP_OPTIONS(18, 18)
#endif
#if D3D12_MAX_FEATURE_OPTIONS >= 19
	DUMP_OPTIONS(19, 19)
#endif
#if D3D12_MAX_FEATURE_OPTIONS >= 20
	DUMP_OPTIONS(20, 20)
#endif
#if D3D12_MAX_FEATURE_OPTIONS >= 21
	DUMP_OPTIONS(21, 21)
#endif

	#undef DUMP_OPTIONS
}

static void DumpFeatureLevel(ID3D12Device* Device, FRHIDeviceAnalytics& Out)
{
	const D3D_FEATURE_LEVEL Levels[] = {
#if D3D12_CORE_ENABLED
		D3D_FEATURE_LEVEL_12_2,
#endif
		D3D_FEATURE_LEVEL_12_1,
		D3D_FEATURE_LEVEL_12_0,
		D3D_FEATURE_LEVEL_11_1,
		D3D_FEATURE_LEVEL_11_0,
	};

	D3D12_FEATURE_DATA_FEATURE_LEVELS Data = {};
	Data.NumFeatureLevels = UE_ARRAY_COUNT(Levels);
	Data.pFeatureLevelsRequested = Levels;

	if (SUCCEEDED(Device->CheckFeatureSupport(D3D12_FEATURE_FEATURE_LEVELS, &Data, sizeof(Data))))
	{
		EmitD3D12(Out, EKey::Misc_FeatureLevelMax, Data.MaxSupportedFeatureLevel);
	}
}

static void DumpShaderModel(ID3D12Device* Device, FRHIDeviceAnalytics& Out)
{
	D3D12_FEATURE_DATA_SHADER_MODEL Data = {};
	Data.HighestShaderModel = D3D_HIGHEST_SHADER_MODEL;
	if (SUCCEEDED(Device->CheckFeatureSupport(D3D12_FEATURE_SHADER_MODEL, &Data, sizeof(Data))))
	{
		EmitD3D12(Out, EKey::Misc_ShaderModelHighest, Data.HighestShaderModel);
	}
}

static void DumpRootSignature(ID3D12Device* Device, FRHIDeviceAnalytics& Out)
{
	D3D12_FEATURE_DATA_ROOT_SIGNATURE Data = {};
#if D3D12_MAX_FEATURE_OPTIONS >= 15
	Data.HighestVersion = D3D_ROOT_SIGNATURE_VERSION_1_2;
#else
	Data.HighestVersion = D3D_ROOT_SIGNATURE_VERSION_1_1;
#endif
	if (SUCCEEDED(Device->CheckFeatureSupport(D3D12_FEATURE_ROOT_SIGNATURE, &Data, sizeof(Data))))
	{
		EmitD3D12(Out, EKey::Misc_RootSigHighestVersion, Data.HighestVersion);
	}
}

static void DumpArchitecture(ID3D12Device* Device, FRHIDeviceAnalytics& Out)
{
	D3D12_FEATURE_DATA_ARCHITECTURE1 Data = {};
	Data.NodeIndex = 0;
	if (SUCCEEDED(Device->CheckFeatureSupport(D3D12_FEATURE_ARCHITECTURE1, &Data, sizeof(Data))))
	{
		D3D12_DEVICE_ANALYTICS_KEYS_ARCH(D3D12_KV_EMIT, Data)
	}
}

static void DumpGpuVirtualAddressSupport(ID3D12Device* Device, FRHIDeviceAnalytics& Out)
{
	D3D12_FEATURE_DATA_GPU_VIRTUAL_ADDRESS_SUPPORT Data = {};
	if (QueryFeature(Device, D3D12_FEATURE_GPU_VIRTUAL_ADDRESS_SUPPORT, Data))
	{
		D3D12_DEVICE_ANALYTICS_KEYS_GPU_VA(D3D12_KV_EMIT, Data)
	}
}

static void DumpShaderCache(ID3D12Device* Device, FRHIDeviceAnalytics& Out)
{
	D3D12_FEATURE_DATA_SHADER_CACHE Data = {};
	if (QueryFeature(Device, D3D12_FEATURE_SHADER_CACHE, Data))
	{
		D3D12_DEVICE_ANALYTICS_KEYS_SHADER_CACHE(D3D12_KV_EMIT, Data)
	}
}

static void DumpExistingHeaps(ID3D12Device* Device, FRHIDeviceAnalytics& Out)
{
	D3D12_FEATURE_DATA_EXISTING_HEAPS Data = {};
	if (QueryFeature(Device, D3D12_FEATURE_EXISTING_HEAPS, Data))
	{
		D3D12_DEVICE_ANALYTICS_KEYS_EXISTING_HEAPS(D3D12_KV_EMIT, Data)
	}
}

static void DumpDisplayable(ID3D12Device* Device, FRHIDeviceAnalytics& Out)
{
	D3D12_FEATURE_DATA_DISPLAYABLE Data = {};
	if (QueryFeature(Device, D3D12_FEATURE_DISPLAYABLE, Data))
	{
		D3D12_DEVICE_ANALYTICS_KEYS_DISPLAYABLE(D3D12_KV_EMIT, Data)
	}
}

static void DumpCrossNode(ID3D12Device* Device, FRHIDeviceAnalytics& Out)
{
	D3D12_FEATURE_DATA_CROSS_NODE Data = {};
	if (QueryFeature(Device, D3D12_FEATURE_CROSS_NODE, Data))
	{
		D3D12_DEVICE_ANALYTICS_KEYS_CROSS_NODE(D3D12_KV_EMIT, Data)
	}
}

#if D3D12RHI_USE_DXGI_COLOR_SPACE
static void DumpDxgiAdapterDesc(IDXGIAdapter* AdapterBase, FRHIDeviceAnalytics& Out)
{
	if (!AdapterBase)
	{
		return;
	}

	TRefCountPtr<IDXGIAdapter4> Adapter4;
	if (FAILED(AdapterBase->QueryInterface(IID_PPV_ARGS(Adapter4.GetInitReference()))))
	{
		return;
	}

	DXGI_ADAPTER_DESC3 Desc = {};
	if (FAILED(Adapter4->GetDesc3(&Desc)))
	{
		return;
	}

	D3D12_DEVICE_ANALYTICS_KEYS_DXGI(D3D12_KV_EMIT, Desc)
}
#endif

#undef D3D12_KV_EMIT

static void DumpAll(FD3D12DynamicRHI const& RHI, FRHIDeviceAnalytics& Out)
{
	if (!RHI.HasAdapter())
	{
		return;
	}

	FD3D12Adapter& Adapter = const_cast<FD3D12Adapter&>(RHI.GetAdapter());
	ID3D12Device* Device = Adapter.GetD3DDevice();
	if (!Device)
	{
		return;
	}
	
	Out.SchemaVersion = GetRHIDeviceAnalyticsCombinedSchemaVersion(RHIDeviceAnalyticsBaseSchemaVersion, RHIDeviceAnalyticsD3D12SchemaVersion);

	DumpGlobals(Out);
	DumpAllOptions(Device, Out);
	DumpFeatureLevel(Device, Out);
	DumpShaderModel(Device, Out);
	DumpRootSignature(Device, Out);
	DumpArchitecture(Device, Out);
	DumpGpuVirtualAddressSupport(Device, Out);
	DumpShaderCache(Device, Out);
	DumpExistingHeaps(Device, Out);
	DumpDisplayable(Device, Out);
	DumpCrossNode(Device, Out);
#if D3D12RHI_USE_DXGI_COLOR_SPACE
	DumpDxgiAdapterDesc(Adapter.GetAdapter(), Out);
#endif
}
}

void FD3D12DynamicRHI::RHIGetDeviceAnalytics(FRHIDeviceAnalytics& OutDeviceAnalytics) const
{
	RHI::DeviceAnalytics::DumpAll(*this, OutDeviceAnalytics);
}
