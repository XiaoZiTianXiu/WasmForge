// Copyright Epic Games, Inc. All Rights Reserved.
// Use of this file is governed by the Unreal Engine End User License Agreement in LICENSE.txt (https://www.unrealengine.com/eula), unless a custom license from Epic governs your use.

#pragma once

#include "RHIDeviceAnalyticsInternal.h"

namespace RHI::DeviceAnalytics
{

// Important!
// Update this number every time meaning of enums change in defines below.
// No need to update if values are appended without changing meaning of existing values.
static const uint16 RHIDeviceAnalyticsD3D12SchemaVersion = 1;

// D3D12_FEATURE_DATA_D3D12_OPTIONS
#define D3D12_DEVICE_ANALYTICS_KEYS_OPTIONS0(M, C) \
	M(C, Options0_, DoublePrecisionFloatShaderOps,                                              1000) \
	M(C, Options0_, OutputMergerLogicOp,                                                        1001) \
	M(C, Options0_, MinPrecisionSupport,                                                        1002) \
	M(C, Options0_, TiledResourcesTier,                                                         1003) \
	M(C, Options0_, ResourceBindingTier,                                                        1004) \
	M(C, Options0_, PSSpecifiedStencilRefSupported,                                             1005) \
	M(C, Options0_, TypedUAVLoadAdditionalFormats,                                              1006) \
	M(C, Options0_, ROVsSupported,                                                              1007) \
	M(C, Options0_, ConservativeRasterizationTier,                                              1008) \
	M(C, Options0_, MaxGPUVirtualAddressBitsPerResource,                                        1009) \
	M(C, Options0_, StandardSwizzle64KBSupported,                                               1010) \
	M(C, Options0_, CrossNodeSharingTier,                                                       1011) \
	M(C, Options0_, CrossAdapterRowMajorTextureSupported,                                       1012) \
	M(C, Options0_, VPAndRTArrayIndexFromAnyShaderFeedingRasterizerSupportedWithoutGSEmulation, 1013) \
	M(C, Options0_, ResourceHeapTier,                                                           1014)

// D3D12_FEATURE_DATA_D3D12_OPTIONS1
#define D3D12_DEVICE_ANALYTICS_KEYS_OPTIONS1(M, C) \
	M(C, Options1_, WaveOps,                                                                    1020) \
	M(C, Options1_, WaveLaneCountMin,                                                           1021) \
	M(C, Options1_, WaveLaneCountMax,                                                           1022) \
	M(C, Options1_, TotalLaneCount,                                                             1023) \
	M(C, Options1_, ExpandedComputeResourceStates,                                              1024) \
	M(C, Options1_, Int64ShaderOps,                                                             1025)

// D3D12_FEATURE_DATA_D3D12_OPTIONS2
#define D3D12_DEVICE_ANALYTICS_KEYS_OPTIONS2(M, C) \
	M(C, Options2_, DepthBoundsTestSupported,                                                   1030) \
	M(C, Options2_, ProgrammableSamplePositionsTier,                                            1031)

// D3D12_FEATURE_DATA_D3D12_OPTIONS3
#define D3D12_DEVICE_ANALYTICS_KEYS_OPTIONS3(M, C) \
	M(C, Options3_, CopyQueueTimestampQueriesSupported,                                         1040) \
	M(C, Options3_, CastingFullyTypedFormatSupported,                                           1041) \
	M(C, Options3_, WriteBufferImmediateSupportFlags,                                           1042) \
	M(C, Options3_, ViewInstancingTier,                                                         1043) \
	M(C, Options3_, BarycentricsSupported,                                                      1044)

// D3D12_FEATURE_DATA_D3D12_OPTIONS4
#define D3D12_DEVICE_ANALYTICS_KEYS_OPTIONS4(M, C) \
	M(C, Options4_, MSAA64KBAlignedTextureSupported,                                            1050) \
	M(C, Options4_, SharedResourceCompatibilityTier,                                            1051) \
	M(C, Options4_, Native16BitShaderOpsSupported,                                              1052)

// D3D12_FEATURE_DATA_D3D12_OPTIONS5
#define D3D12_DEVICE_ANALYTICS_KEYS_OPTIONS5(M, C) \
	M(C, Options5_, SRVOnlyTiledResourceTier3,                                                  1060) \
	M(C, Options5_, RenderPassesTier,                                                           1061) \
	M(C, Options5_, RaytracingTier,                                                             1062)

// D3D12_FEATURE_DATA_D3D12_OPTIONS6
#define D3D12_DEVICE_ANALYTICS_KEYS_OPTIONS6(M, C) \
	M(C, Options6_, AdditionalShadingRatesSupported,                                            1070) \
	M(C, Options6_, PerPrimitiveShadingRateSupportedWithViewportIndexing,                       1071) \
	M(C, Options6_, VariableShadingRateTier,                                                    1072) \
	M(C, Options6_, ShadingRateImageTileSize,                                                   1073) \
	M(C, Options6_, BackgroundProcessingSupported,                                              1074)

// D3D12_FEATURE_DATA_D3D12_OPTIONS7
#define D3D12_DEVICE_ANALYTICS_KEYS_OPTIONS7(M, C) \
	M(C, Options7_, MeshShaderTier,                                                             1080) \
	M(C, Options7_, SamplerFeedbackTier,                                                        1081)

// D3D12_FEATURE_DATA_D3D12_OPTIONS8
#define D3D12_DEVICE_ANALYTICS_KEYS_OPTIONS8(M, C) \
	M(C, Options8_, UnalignedBlockTexturesSupported,                                            1090)

// D3D12_FEATURE_DATA_D3D12_OPTIONS9
#define D3D12_DEVICE_ANALYTICS_KEYS_OPTIONS9(M, C) \
	M(C, Options9_, MeshShaderPipelineStatsSupported,                                           1100) \
	M(C, Options9_, MeshShaderSupportsFullRangeRenderTargetArrayIndex,                          1101) \
	M(C, Options9_, AtomicInt64OnTypedResourceSupported,                                        1102) \
	M(C, Options9_, AtomicInt64OnGroupSharedSupported,                                          1103) \
	M(C, Options9_, DerivativesInMeshAndAmplificationShadersSupported,                          1104) \
	M(C, Options9_, WaveMMATier,                                                                1105)

// D3D12_FEATURE_DATA_D3D12_OPTIONS10
#define D3D12_DEVICE_ANALYTICS_KEYS_OPTIONS10(M, C) \
	M(C, Options10_, VariableRateShadingSumCombinerSupported,                                   1110) \
	M(C, Options10_, MeshShaderPerPrimitiveShadingRateSupported,                                1111)

// D3D12_FEATURE_DATA_D3D12_OPTIONS11
#define D3D12_DEVICE_ANALYTICS_KEYS_OPTIONS11(M, C) \
	M(C, Options11_, AtomicInt64OnDescriptorHeapResourceSupported,                              1120)

// D3D12_FEATURE_DATA_D3D12_OPTIONS12
#define D3D12_DEVICE_ANALYTICS_KEYS_OPTIONS12(M, C) \
	M(C, Options12_, MSPrimitivesPipelineStatisticIncludesCulledPrimitives,                     1130) \
	M(C, Options12_, EnhancedBarriersSupported,                                                 1131) \
	M(C, Options12_, RelaxedFormatCastingSupported,                                             1132)

// D3D12_FEATURE_DATA_D3D12_OPTIONS13
#define D3D12_DEVICE_ANALYTICS_KEYS_OPTIONS13(M, C) \
	M(C, Options13_, UnrestrictedBufferTextureCopyPitchSupported,                               1140) \
	M(C, Options13_, UnrestrictedVertexElementAlignmentSupported,                               1141) \
	M(C, Options13_, InvertedViewportHeightFlipsYSupported,                                     1142) \
	M(C, Options13_, InvertedViewportDepthFlipsZSupported,                                      1143) \
	M(C, Options13_, TextureCopyBetweenDimensionsSupported,                                     1144) \
	M(C, Options13_, AlphaBlendFactorSupported,                                                 1145)

// D3D12_FEATURE_DATA_D3D12_OPTIONS14
#define D3D12_DEVICE_ANALYTICS_KEYS_OPTIONS14(M, C) \
	M(C, Options14_, AdvancedTextureOpsSupported,                                               1150) \
	M(C, Options14_, WriteableMSAATexturesSupported,                                            1151) \
	M(C, Options14_, IndependentFrontAndBackStencilRefMaskSupported,                            1152)

// D3D12_FEATURE_DATA_D3D12_OPTIONS15
#define D3D12_DEVICE_ANALYTICS_KEYS_OPTIONS15(M, C) \
	M(C, Options15_, TriangleFanSupported,                                                      1160) \
	M(C, Options15_, DynamicIndexBufferStripCutSupported,                                       1161)

// D3D12_FEATURE_DATA_D3D12_OPTIONS16
#define D3D12_DEVICE_ANALYTICS_KEYS_OPTIONS16(M, C) \
	M(C, Options16_, DynamicDepthBiasSupported,                                                 1170) \
	M(C, Options16_, GPUUploadHeapSupported,                                                    1171)

// D3D12_FEATURE_DATA_D3D12_OPTIONS17
#define D3D12_DEVICE_ANALYTICS_KEYS_OPTIONS17(M, C) \
	M(C, Options17_, NonNormalizedCoordinateSamplersSupported,                                  1180) \
	M(C, Options17_, ManualWriteTrackingResourceSupported,                                      1181)

// D3D12_FEATURE_DATA_D3D12_OPTIONS18
#define D3D12_DEVICE_ANALYTICS_KEYS_OPTIONS18(M, C) \
	M(C, Options18_, RenderPassesValid,                                                         1190)

// D3D12_FEATURE_DATA_D3D12_OPTIONS19
#define D3D12_DEVICE_ANALYTICS_KEYS_OPTIONS19(M, C) \
	M(C, Options19_, MismatchingOutputDimensionsSupported,                                      1200) \
	M(C, Options19_, SupportedSampleCountsWithNoOutputs,                                        1201) \
	M(C, Options19_, PointSamplingAddressesNeverRoundUp,                                        1202) \
	M(C, Options19_, RasterizerDesc2Supported,                                                  1203) \
	M(C, Options19_, NarrowQuadrilateralLinesSupported,                                         1204) \
	M(C, Options19_, AnisoFilterWithPointMipSupported,                                          1205) \
	M(C, Options19_, MaxSamplerDescriptorHeapSize,                                              1206) \
	M(C, Options19_, MaxSamplerDescriptorHeapSizeWithStaticSamplers,                            1207) \
	M(C, Options19_, MaxViewDescriptorHeapSize,                                                 1208) \
	M(C, Options19_, ComputeOnlyCustomHeapSupported,                                            1209)

// D3D12_FEATURE_DATA_D3D12_OPTIONS20
#define D3D12_DEVICE_ANALYTICS_KEYS_OPTIONS20(M, C) \
	M(C, Options20_, ComputeOnlyWriteWatchSupported,                                            1220) \
	M(C, Options20_, RecreateAtTier,                                                            1221)

// D3D12_FEATURE_DATA_D3D12_OPTIONS21
#define D3D12_DEVICE_ANALYTICS_KEYS_OPTIONS21(M, C) \
	M(C, Options21_, WorkGraphsTier,                                                            1230) \
	M(C, Options21_, ExecuteIndirectTier,                                                       1231) \
	M(C, Options21_, SampleCmpGradientAndBiasSupported,                                         1232) \
	M(C, Options21_, ExtendedCommandInfoSupported,                                              1233)

// D3D12_FEATURE_DATA_FEATURE_LEVELS / SHADER_MODEL / ROOT_SIGNATURE.
#define D3D12_DEVICE_ANALYTICS_KEYS_MISC(M, C) \
	M(C, Misc_, FeatureLevelMax,                                                                1300) \
	M(C, Misc_, ShaderModelHighest,                                                             1301) \
	M(C, Misc_, RootSigHighestVersion,                                                          1302)

// D3D12_FEATURE_DATA_ARCHITECTURE1
#define D3D12_DEVICE_ANALYTICS_KEYS_ARCH(M, C) \
	M(C, Arch_, TileBasedRenderer,                                                              1310) \
	M(C, Arch_, UMA,                                                                            1311) \
	M(C, Arch_, CacheCoherentUMA,                                                               1312) \
	M(C, Arch_, IsolatedMMU,                                                                    1313)

// D3D12_FEATURE_DATA_GPU_VIRTUAL_ADDRESS_SUPPORT
#define D3D12_DEVICE_ANALYTICS_KEYS_GPU_VA(M, C) \
	M(C, GpuVA_, MaxGPUVirtualAddressBitsPerResource,                                           1320) \
	M(C, GpuVA_, MaxGPUVirtualAddressBitsPerProcess,                                            1321)

// D3D12_FEATURE_DATA_SHADER_CACHE
#define D3D12_DEVICE_ANALYTICS_KEYS_SHADER_CACHE(M, C) \
	M(C, ShaderCache_, SupportFlags,                                                            1330)

// D3D12_FEATURE_DATA_EXISTING_HEAPS
#define D3D12_DEVICE_ANALYTICS_KEYS_EXISTING_HEAPS(M, C) \
	M(C, ExistingHeaps_, Supported,                                                             1340)

// D3D12_FEATURE_DATA_DISPLAYABLE
#define D3D12_DEVICE_ANALYTICS_KEYS_DISPLAYABLE(M, C) \
	M(C, Displayable_, DisplayableTexture,                                                      1350) \
	M(C, Displayable_, SharedResourceCompatibilityTier,                                         1351)

// D3D12_FEATURE_DATA_CROSS_NODE
#define D3D12_DEVICE_ANALYTICS_KEYS_CROSS_NODE(M, C) \
	M(C, CrossNode_, SharingTier,                                                               1360) \
	M(C, CrossNode_, AtomicShaderInstructions,                                                  1361)

// DXGI_ADAPTER_DESC3
#define D3D12_DEVICE_ANALYTICS_KEYS_DXGI(M, C) \
	M(C, Dxgi_, DedicatedVideoMemory,                                                           1400) \
	M(C, Dxgi_, DedicatedSystemMemory,                                                          1401) \
	M(C, Dxgi_, SharedSystemMemory,                                                             1402) \
	M(C, Dxgi_, Flags,                                                                          1403) \
	M(C, Dxgi_, GraphicsPreemptionGranularity,                                                  1404) \
	M(C, Dxgi_, ComputePreemptionGranularity,                                                   1405) \
	M(C, Dxgi_, SubSysId,                                                                       1406)

#define D3D12_EMIT(C, Prefix, Field, Num) \
	C(RHI_CONCAT(Prefix, Field), Num)
#define D3D12_EMIT_GLOBAL(C, Prefix, Name, Field, Num) \
	D3D12_EMIT(C, Prefix, Name, Num)

#define D3D12_DEVICE_ANALYTICS_KEYS_ALL(C) \
	RHI_DEVICE_ANALYTICS_KEYS_GLOBALS         (D3D12_EMIT_GLOBAL, C) \
	D3D12_DEVICE_ANALYTICS_KEYS_OPTIONS0      (D3D12_EMIT,        C) \
	D3D12_DEVICE_ANALYTICS_KEYS_OPTIONS1      (D3D12_EMIT,        C) \
	D3D12_DEVICE_ANALYTICS_KEYS_OPTIONS2      (D3D12_EMIT,        C) \
	D3D12_DEVICE_ANALYTICS_KEYS_OPTIONS3      (D3D12_EMIT,        C) \
	D3D12_DEVICE_ANALYTICS_KEYS_OPTIONS4      (D3D12_EMIT,        C) \
	D3D12_DEVICE_ANALYTICS_KEYS_OPTIONS5      (D3D12_EMIT,        C) \
	D3D12_DEVICE_ANALYTICS_KEYS_OPTIONS6      (D3D12_EMIT,        C) \
	D3D12_DEVICE_ANALYTICS_KEYS_OPTIONS7      (D3D12_EMIT,        C) \
	D3D12_DEVICE_ANALYTICS_KEYS_OPTIONS8      (D3D12_EMIT,        C) \
	D3D12_DEVICE_ANALYTICS_KEYS_OPTIONS9      (D3D12_EMIT,        C) \
	D3D12_DEVICE_ANALYTICS_KEYS_OPTIONS10     (D3D12_EMIT,        C) \
	D3D12_DEVICE_ANALYTICS_KEYS_OPTIONS11     (D3D12_EMIT,        C) \
	D3D12_DEVICE_ANALYTICS_KEYS_OPTIONS12     (D3D12_EMIT,        C) \
	D3D12_DEVICE_ANALYTICS_KEYS_OPTIONS13     (D3D12_EMIT,        C) \
	D3D12_DEVICE_ANALYTICS_KEYS_OPTIONS14     (D3D12_EMIT,        C) \
	D3D12_DEVICE_ANALYTICS_KEYS_OPTIONS15     (D3D12_EMIT,        C) \
	D3D12_DEVICE_ANALYTICS_KEYS_OPTIONS16     (D3D12_EMIT,        C) \
	D3D12_DEVICE_ANALYTICS_KEYS_OPTIONS17     (D3D12_EMIT,        C) \
	D3D12_DEVICE_ANALYTICS_KEYS_OPTIONS18     (D3D12_EMIT,        C) \
	D3D12_DEVICE_ANALYTICS_KEYS_OPTIONS19     (D3D12_EMIT,        C) \
	D3D12_DEVICE_ANALYTICS_KEYS_OPTIONS20     (D3D12_EMIT,        C) \
	D3D12_DEVICE_ANALYTICS_KEYS_OPTIONS21     (D3D12_EMIT,        C) \
	D3D12_DEVICE_ANALYTICS_KEYS_MISC          (D3D12_EMIT,        C) \
	D3D12_DEVICE_ANALYTICS_KEYS_ARCH          (D3D12_EMIT,        C) \
	D3D12_DEVICE_ANALYTICS_KEYS_GPU_VA        (D3D12_EMIT,        C) \
	D3D12_DEVICE_ANALYTICS_KEYS_SHADER_CACHE  (D3D12_EMIT,        C) \
	D3D12_DEVICE_ANALYTICS_KEYS_EXISTING_HEAPS(D3D12_EMIT,        C) \
	D3D12_DEVICE_ANALYTICS_KEYS_DISPLAYABLE   (D3D12_EMIT,        C) \
	D3D12_DEVICE_ANALYTICS_KEYS_CROSS_NODE    (D3D12_EMIT,        C) \
	D3D12_DEVICE_ANALYTICS_KEYS_DXGI          (D3D12_EMIT,        C)

#define D3D12_ISSUE_ENUM(Name, Num) Name = (Num),
enum class ED3D12DeviceAnalyticsKey : uint32
{
	D3D12_DEVICE_ANALYTICS_KEYS_ALL(D3D12_ISSUE_ENUM)
};
#undef D3D12_ISSUE_ENUM

#if !UE_BUILD_SHIPPING
#define D3D12_ISSUE_ENUM_VALUE(Name, Num) static_cast<uint32>(Num),
inline constexpr uint32 GD3D12DeviceAnalyticsKeyValues[] =
{
	D3D12_DEVICE_ANALYTICS_KEYS_ALL(D3D12_ISSUE_ENUM_VALUE)
};
#undef D3D12_ISSUE_ENUM_VALUE
#endif

#undef D3D12_EMIT
#undef D3D12_EMIT_GLOBAL

}
