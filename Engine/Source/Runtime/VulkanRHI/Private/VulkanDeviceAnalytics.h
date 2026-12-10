// Copyright Epic Games, Inc. All Rights Reserved.
// Use of this file is governed by the Unreal Engine End User License Agreement in LICENSE.txt (https://www.unrealengine.com/eula), unless a custom license from Epic governs your use.

#pragma once

#include "RHIDeviceAnalyticsInternal.h"

namespace RHI::DeviceAnalytics
{

// Important!
// Update this number every time meaning of enums change in defines below.
// No need to update if values are appended without changing meaning of existing values.
static const uint16 RHIDeviceAnalyticsVulkanSchemaVersion = 1;

// VkPhysicalDeviceProperties
#define VK_DEVICE_ANALYTICS_KEYS_PROPS(M, C) \
	M(C, Props_, apiVersion,                                1000) \
	M(C, Props_, driverVersion,                             1001) \
	M(C, Props_, vendorID,                                  1002) \
	M(C, Props_, deviceID,                                  1003) \
	M(C, Props_, deviceType,                                1004) \
	M(C, Props_, deviceName,                                1005) \
	M(C, Props_, pipelineCacheUUID,                         1006)

// VkPhysicalDeviceSparseProperties
#define VK_DEVICE_ANALYTICS_KEYS_SPARSE(M, C) \
	M(C, Sparse_, residencyStandard2DBlockShape,            1007) \
	M(C, Sparse_, residencyStandard2DMultisampleBlockShape, 1008) \
	M(C, Sparse_, residencyStandard3DBlockShape,            1009) \
	M(C, Sparse_, residencyAlignedMipSize,                  1010) \
	M(C, Sparse_, residencyNonResidentStrict,               1011)

// VkPhysicalDeviceFeatures
#define VK_DEVICE_ANALYTICS_KEYS_FEATURES(M, C) \
	M(C, Features_, robustBufferAccess,                            1020) \
	M(C, Features_, fullDrawIndexUint32,                           1021) \
	M(C, Features_, imageCubeArray,                                1022) \
	M(C, Features_, independentBlend,                              1023) \
	M(C, Features_, geometryShader,                                1024) \
	M(C, Features_, tessellationShader,                            1025) \
	M(C, Features_, sampleRateShading,                             1026) \
	M(C, Features_, dualSrcBlend,                                  1027) \
	M(C, Features_, logicOp,                                       1028) \
	M(C, Features_, multiDrawIndirect,                             1029) \
	M(C, Features_, drawIndirectFirstInstance,                     1030) \
	M(C, Features_, depthClamp,                                    1031) \
	M(C, Features_, depthBiasClamp,                                1032) \
	M(C, Features_, fillModeNonSolid,                              1033) \
	M(C, Features_, depthBounds,                                   1034) \
	M(C, Features_, wideLines,                                     1035) \
	M(C, Features_, largePoints,                                   1036) \
	M(C, Features_, alphaToOne,                                    1037) \
	M(C, Features_, multiViewport,                                 1038) \
	M(C, Features_, samplerAnisotropy,                             1039) \
	M(C, Features_, textureCompressionETC2,                        1040) \
	M(C, Features_, textureCompressionASTC_LDR,                    1041) \
	M(C, Features_, textureCompressionBC,                          1042) \
	M(C, Features_, occlusionQueryPrecise,                         1043) \
	M(C, Features_, pipelineStatisticsQuery,                       1044) \
	M(C, Features_, vertexPipelineStoresAndAtomics,                1045) \
	M(C, Features_, fragmentStoresAndAtomics,                      1046) \
	M(C, Features_, shaderTessellationAndGeometryPointSize,        1047) \
	M(C, Features_, shaderImageGatherExtended,                     1048) \
	M(C, Features_, shaderStorageImageExtendedFormats,             1049) \
	M(C, Features_, shaderStorageImageMultisample,                 1050) \
	M(C, Features_, shaderStorageImageReadWithoutFormat,           1051) \
	M(C, Features_, shaderStorageImageWriteWithoutFormat,          1052) \
	M(C, Features_, shaderUniformBufferArrayDynamicIndexing,       1053) \
	M(C, Features_, shaderSampledImageArrayDynamicIndexing,        1054) \
	M(C, Features_, shaderStorageBufferArrayDynamicIndexing,       1055) \
	M(C, Features_, shaderStorageImageArrayDynamicIndexing,        1056) \
	M(C, Features_, shaderClipDistance,                            1057) \
	M(C, Features_, shaderCullDistance,                            1058) \
	M(C, Features_, shaderFloat64,                                 1059) \
	M(C, Features_, shaderInt64,                                   1060) \
	M(C, Features_, shaderInt16,                                   1061) \
	M(C, Features_, shaderResourceResidency,                       1062) \
	M(C, Features_, shaderResourceMinLod,                          1063) \
	M(C, Features_, sparseBinding,                                 1064) \
	M(C, Features_, sparseResidencyBuffer,                         1065) \
	M(C, Features_, sparseResidencyImage2D,                        1066) \
	M(C, Features_, sparseResidencyImage3D,                        1067) \
	M(C, Features_, sparseResidency2Samples,                       1068) \
	M(C, Features_, sparseResidency4Samples,                       1069) \
	M(C, Features_, sparseResidency8Samples,                       1070) \
	M(C, Features_, sparseResidency16Samples,                      1071) \
	M(C, Features_, sparseResidencyAliased,                        1072) \
	M(C, Features_, variableMultisampleRate,                       1073) \
	M(C, Features_, inheritedQueries,                              1074)

// VkPhysicalDeviceLimits
#define VK_DEVICE_ANALYTICS_KEYS_LIMITS(M, C) \
	M(C, Limits_, maxImageDimension1D,                             1075) \
	M(C, Limits_, maxImageDimension2D,                             1076) \
	M(C, Limits_, maxImageDimension3D,                             1077) \
	M(C, Limits_, maxImageDimensionCube,                           1078) \
	M(C, Limits_, maxImageArrayLayers,                             1079) \
	M(C, Limits_, maxTexelBufferElements,                          1080) \
	M(C, Limits_, maxUniformBufferRange,                           1081) \
	M(C, Limits_, maxStorageBufferRange,                           1082) \
	M(C, Limits_, maxPushConstantsSize,                            1083) \
	M(C, Limits_, maxMemoryAllocationCount,                        1084) \
	M(C, Limits_, maxSamplerAllocationCount,                       1085) \
	M(C, Limits_, maxBoundDescriptorSets,                          1086) \
	M(C, Limits_, maxPerStageDescriptorSamplers,                   1087) \
	M(C, Limits_, maxPerStageDescriptorUniformBuffers,             1088) \
	M(C, Limits_, maxPerStageDescriptorStorageBuffers,             1089) \
	M(C, Limits_, maxPerStageDescriptorSampledImages,              1090) \
	M(C, Limits_, maxPerStageDescriptorStorageImages,              1091) \
	M(C, Limits_, maxPerStageDescriptorInputAttachments,           1092) \
	M(C, Limits_, maxPerStageResources,                            1093) \
	M(C, Limits_, maxDescriptorSetSamplers,                        1094) \
	M(C, Limits_, maxDescriptorSetUniformBuffers,                  1095) \
	M(C, Limits_, maxDescriptorSetUniformBuffersDynamic,           1096) \
	M(C, Limits_, maxDescriptorSetStorageBuffers,                  1097) \
	M(C, Limits_, maxDescriptorSetStorageBuffersDynamic,           1098) \
	M(C, Limits_, maxDescriptorSetSampledImages,                   1099) \
	M(C, Limits_, maxDescriptorSetStorageImages,                   1100) \
	M(C, Limits_, maxDescriptorSetInputAttachments,                1101) \
	M(C, Limits_, maxVertexInputAttributes,                        1102) \
	M(C, Limits_, maxVertexInputBindings,                          1103) \
	M(C, Limits_, maxVertexInputAttributeOffset,                   1104) \
	M(C, Limits_, maxVertexInputBindingStride,                     1105) \
	M(C, Limits_, maxVertexOutputComponents,                       1106) \
	M(C, Limits_, maxTessellationGenerationLevel,                  1107) \
	M(C, Limits_, maxTessellationPatchSize,                        1108) \
	M(C, Limits_, maxTessellationControlPerVertexInputComponents,  1109) \
	M(C, Limits_, maxTessellationControlPerVertexOutputComponents, 1110) \
	M(C, Limits_, maxTessellationControlPerPatchOutputComponents,  1111) \
	M(C, Limits_, maxTessellationControlTotalOutputComponents,     1112) \
	M(C, Limits_, maxTessellationEvaluationInputComponents,        1113) \
	M(C, Limits_, maxTessellationEvaluationOutputComponents,       1114) \
	M(C, Limits_, maxGeometryShaderInvocations,                    1115) \
	M(C, Limits_, maxGeometryInputComponents,                      1116) \
	M(C, Limits_, maxGeometryOutputComponents,                     1117) \
	M(C, Limits_, maxGeometryOutputVertices,                       1118) \
	M(C, Limits_, maxGeometryTotalOutputComponents,                1119) \
	M(C, Limits_, maxFragmentInputComponents,                      1120) \
	M(C, Limits_, maxFragmentOutputAttachments,                    1121) \
	M(C, Limits_, maxFragmentDualSrcAttachments,                   1122) \
	M(C, Limits_, maxFragmentCombinedOutputResources,              1123) \
	M(C, Limits_, maxComputeSharedMemorySize,                      1124) \
	M(C, Limits_, maxComputeWorkGroupInvocations,                  1125) \
	M(C, Limits_, subPixelPrecisionBits,                           1126) \
	M(C, Limits_, subTexelPrecisionBits,                           1127) \
	M(C, Limits_, mipmapPrecisionBits,                             1128) \
	M(C, Limits_, maxDrawIndexedIndexValue,                        1129) \
	M(C, Limits_, maxDrawIndirectCount,                            1130) \
	M(C, Limits_, maxViewports,                                    1131) \
	M(C, Limits_, viewportSubPixelBits,                            1132) \
	M(C, Limits_, minTexelOffset,                                  1133) \
	M(C, Limits_, maxTexelOffset,                                  1134) \
	M(C, Limits_, minTexelGatherOffset,                            1135) \
	M(C, Limits_, maxTexelGatherOffset,                            1136) \
	M(C, Limits_, subPixelInterpolationOffsetBits,                 1137) \
	M(C, Limits_, maxFramebufferWidth,                             1138) \
	M(C, Limits_, maxFramebufferHeight,                            1139) \
	M(C, Limits_, maxFramebufferLayers,                            1140) \
	M(C, Limits_, framebufferColorSampleCounts,                    1141) \
	M(C, Limits_, framebufferDepthSampleCounts,                    1142) \
	M(C, Limits_, framebufferStencilSampleCounts,                  1143) \
	M(C, Limits_, framebufferNoAttachmentsSampleCounts,            1144) \
	M(C, Limits_, maxColorAttachments,                             1145) \
	M(C, Limits_, sampledImageColorSampleCounts,                   1146) \
	M(C, Limits_, sampledImageIntegerSampleCounts,                 1147) \
	M(C, Limits_, sampledImageDepthSampleCounts,                   1148) \
	M(C, Limits_, sampledImageStencilSampleCounts,                 1149) \
	M(C, Limits_, storageImageSampleCounts,                        1150) \
	M(C, Limits_, maxSampleMaskWords,                              1151) \
	M(C, Limits_, maxClipDistances,                                1152) \
	M(C, Limits_, maxCullDistances,                                1153) \
	M(C, Limits_, maxCombinedClipAndCullDistances,                 1154) \
	M(C, Limits_, discreteQueuePriorities,                         1155) \
	M(C, Limits_, bufferImageGranularity,                          1156) \
	M(C, Limits_, sparseAddressSpaceSize,                          1157) \
	M(C, Limits_, minMemoryMapAlignment,                           1158) \
	M(C, Limits_, minTexelBufferOffsetAlignment,                   1159) \
	M(C, Limits_, minUniformBufferOffsetAlignment,                 1160) \
	M(C, Limits_, minStorageBufferOffsetAlignment,                 1161) \
	M(C, Limits_, optimalBufferCopyOffsetAlignment,                1162) \
	M(C, Limits_, optimalBufferCopyRowPitchAlignment,              1163) \
	M(C, Limits_, nonCoherentAtomSize,                             1164) \
	M(C, Limits_, maxSamplerLodBias,                               1165) \
	M(C, Limits_, maxSamplerAnisotropy,                            1166) \
	M(C, Limits_, minInterpolationOffset,                          1167) \
	M(C, Limits_, maxInterpolationOffset,                          1168) \
	M(C, Limits_, timestampPeriod,                                 1169) \
	M(C, Limits_, pointSizeGranularity,                            1170) \
	M(C, Limits_, lineWidthGranularity,                            1171) \
	M(C, Limits_, timestampComputeAndGraphics,                     1172) \
	M(C, Limits_, strictLines,                                     1173) \
	M(C, Limits_, standardSampleLocations,                         1174)
// VkPhysicalDeviceLimits arr[2] fields
#define VK_DEVICE_ANALYTICS_KEYS_LIMITS_ARR2(M, C) \
	M(C, Limits_, maxViewportDimensions,                           1175) \
	M(C, Limits_, viewportBoundsRange,                             1177) \
	M(C, Limits_, pointSizeRange,                                  1179) \
	M(C, Limits_, lineWidthRange,                                  1181)
// VkPhysicalDeviceLimits arr[3] fields
#define VK_DEVICE_ANALYTICS_KEYS_LIMITS_ARR3(M, C) \
	M(C, Limits_, maxComputeWorkGroupCount,                        1183) \
	M(C, Limits_, maxComputeWorkGroupSize,                         1186)

#define VK_DEVICE_ANALYTICS_KEYS_MEM_AND_QUEUES_STRIDE 10u
#define VK_DEVICE_ANALYTICS_KEYS_MEM_AND_QUEUES_COUNT  32u

#define VK_DEVICE_ANALYTICS_KEYS_MEM_AND_QUEUE_ENTRY(M, C, Index, Num) \
	M(C, MemHeap_,		RHI_CONCAT(Size,							Index), Num + 0) \
	M(C, MemHeap_,		RHI_CONCAT(Flags,							Index), Num + 1) \
	M(C, MemType_,		RHI_CONCAT(HeapIndex,						Index), Num + 2) \
	M(C, MemType_,		RHI_CONCAT(PropertyFlags,					Index), Num + 3) \
	M(C, QueueFamily_,	RHI_CONCAT(QueueFlags,						Index), Num + 4) \
	M(C, QueueFamily_,	RHI_CONCAT(QueueCount,						Index), Num + 5) \
	M(C, QueueFamily_,	RHI_CONCAT(TimestampValidBits,				Index), Num + 6) \
	M(C, QueueFamily_,	RHI_CONCAT(MinImageTransferGranularityW,	Index), Num + 7) \
	M(C, QueueFamily_,	RHI_CONCAT(MinImageTransferGranularityH,	Index), Num + 8) \
	M(C, QueueFamily_,	RHI_CONCAT(MinImageTransferGranularityD,	Index), Num + 9) \

// VkPhysicalDeviceMemoryProperties and VkQueueFamilyProperties
#define VK_DEVICE_ANALYTICS_KEYS_MEM_AND_QUEUES(M, C) \
	M(C, Mem_, MemoryHeapCount,                            1200) \
	M(C, Mem_, MemoryTypeCount,                            1201) \
	M(C, QueueFamily_, Count,                              1202) \
	VK_DEVICE_ANALYTICS_KEYS_MEM_AND_QUEUE_ENTRY(M, C,  0, 1203) \
	VK_DEVICE_ANALYTICS_KEYS_MEM_AND_QUEUE_ENTRY(M, C,  1, 1213) \
	VK_DEVICE_ANALYTICS_KEYS_MEM_AND_QUEUE_ENTRY(M, C,  2, 1223) \
	VK_DEVICE_ANALYTICS_KEYS_MEM_AND_QUEUE_ENTRY(M, C,  3, 1233) \
	VK_DEVICE_ANALYTICS_KEYS_MEM_AND_QUEUE_ENTRY(M, C,  4, 1243) \
	VK_DEVICE_ANALYTICS_KEYS_MEM_AND_QUEUE_ENTRY(M, C,  5, 1253) \
	VK_DEVICE_ANALYTICS_KEYS_MEM_AND_QUEUE_ENTRY(M, C,  6, 1263) \
	VK_DEVICE_ANALYTICS_KEYS_MEM_AND_QUEUE_ENTRY(M, C,  7, 1273) \
	VK_DEVICE_ANALYTICS_KEYS_MEM_AND_QUEUE_ENTRY(M, C,  8, 1283) \
	VK_DEVICE_ANALYTICS_KEYS_MEM_AND_QUEUE_ENTRY(M, C,  9, 1293) \
	VK_DEVICE_ANALYTICS_KEYS_MEM_AND_QUEUE_ENTRY(M, C, 10, 1303) \
	VK_DEVICE_ANALYTICS_KEYS_MEM_AND_QUEUE_ENTRY(M, C, 11, 1313) \
	VK_DEVICE_ANALYTICS_KEYS_MEM_AND_QUEUE_ENTRY(M, C, 12, 1323) \
	VK_DEVICE_ANALYTICS_KEYS_MEM_AND_QUEUE_ENTRY(M, C, 13, 1333) \
	VK_DEVICE_ANALYTICS_KEYS_MEM_AND_QUEUE_ENTRY(M, C, 14, 1343) \
	VK_DEVICE_ANALYTICS_KEYS_MEM_AND_QUEUE_ENTRY(M, C, 15, 1353) \
	VK_DEVICE_ANALYTICS_KEYS_MEM_AND_QUEUE_ENTRY(M, C, 16, 1363) \
	VK_DEVICE_ANALYTICS_KEYS_MEM_AND_QUEUE_ENTRY(M, C, 17, 1373) \
	VK_DEVICE_ANALYTICS_KEYS_MEM_AND_QUEUE_ENTRY(M, C, 18, 1383) \
	VK_DEVICE_ANALYTICS_KEYS_MEM_AND_QUEUE_ENTRY(M, C, 19, 1393) \
	VK_DEVICE_ANALYTICS_KEYS_MEM_AND_QUEUE_ENTRY(M, C, 20, 1403) \
	VK_DEVICE_ANALYTICS_KEYS_MEM_AND_QUEUE_ENTRY(M, C, 21, 1413) \
	VK_DEVICE_ANALYTICS_KEYS_MEM_AND_QUEUE_ENTRY(M, C, 22, 1423) \
	VK_DEVICE_ANALYTICS_KEYS_MEM_AND_QUEUE_ENTRY(M, C, 23, 1433) \
	VK_DEVICE_ANALYTICS_KEYS_MEM_AND_QUEUE_ENTRY(M, C, 24, 1443) \
	VK_DEVICE_ANALYTICS_KEYS_MEM_AND_QUEUE_ENTRY(M, C, 25, 1453) \
	VK_DEVICE_ANALYTICS_KEYS_MEM_AND_QUEUE_ENTRY(M, C, 26, 1463) \
	VK_DEVICE_ANALYTICS_KEYS_MEM_AND_QUEUE_ENTRY(M, C, 27, 1473) \
	VK_DEVICE_ANALYTICS_KEYS_MEM_AND_QUEUE_ENTRY(M, C, 28, 1483) \
	VK_DEVICE_ANALYTICS_KEYS_MEM_AND_QUEUE_ENTRY(M, C, 29, 1493) \
	VK_DEVICE_ANALYTICS_KEYS_MEM_AND_QUEUE_ENTRY(M, C, 30, 1503) \
	VK_DEVICE_ANALYTICS_KEYS_MEM_AND_QUEUE_ENTRY(M, C, 31, 1513)

// VkPhysicalDeviceVulkan11Features
#define VK_DEVICE_ANALYTICS_KEYS_CORE11_FEATURES(M, C) \
	M(C, Core11Features_, storageBuffer16BitAccess,           2000) \
	M(C, Core11Features_, uniformAndStorageBuffer16BitAccess, 2001) \
	M(C, Core11Features_, storagePushConstant16,              2002) \
	M(C, Core11Features_, storageInputOutput16,               2003) \
	M(C, Core11Features_, multiview,                          2004) \
	M(C, Core11Features_, multiviewGeometryShader,            2005) \
	M(C, Core11Features_, multiviewTessellationShader,        2006) \
	M(C, Core11Features_, variablePointersStorageBuffer,      2007) \
	M(C, Core11Features_, variablePointers,                   2008) \
	M(C, Core11Features_, protectedMemory,                    2009) \
	M(C, Core11Features_, samplerYcbcrConversion,             2010) \
	M(C, Core11Features_, shaderDrawParameters,               2011)

// VkPhysicalDeviceVulkan11Properties
#define VK_DEVICE_ANALYTICS_KEYS_CORE11_PROPS(M, C) \
	M(C, Core11Props_, subgroupSize,                       2012) \
	M(C, Core11Props_, subgroupSupportedStages,            2013) \
	M(C, Core11Props_, subgroupSupportedOperations,        2014) \
	M(C, Core11Props_, pointClippingBehavior,              2015) \
	M(C, Core11Props_, maxMultiviewViewCount,              2016) \
	M(C, Core11Props_, maxMultiviewInstanceIndex,          2017) \
	M(C, Core11Props_, maxPerSetDescriptors,               2018) \
	M(C, Core11Props_, subgroupQuadOperationsInAllStages,  2019) \
	M(C, Core11Props_, protectedNoFault,                   2020) \
	M(C, Core11Props_, maxMemoryAllocationSize,            2021)

// VkPhysicalDeviceVulkan12Features
#define VK_DEVICE_ANALYTICS_KEYS_CORE12_FEATURES(M, C) \
	M(C, Core12Features_, samplerMirrorClampToEdge,                           2022) \
	M(C, Core12Features_, drawIndirectCount,                                  2023) \
	M(C, Core12Features_, storageBuffer8BitAccess,                            2024) \
	M(C, Core12Features_, uniformAndStorageBuffer8BitAccess,                  2025) \
	M(C, Core12Features_, storagePushConstant8,                               2026) \
	M(C, Core12Features_, shaderBufferInt64Atomics,                           2027) \
	M(C, Core12Features_, shaderSharedInt64Atomics,                           2028) \
	M(C, Core12Features_, shaderFloat16,                                      2029) \
	M(C, Core12Features_, shaderInt8,                                         2030) \
	M(C, Core12Features_, descriptorIndexing,                                 2031) \
	M(C, Core12Features_, shaderInputAttachmentArrayDynamicIndexing,          2032) \
	M(C, Core12Features_, shaderUniformTexelBufferArrayDynamicIndexing,       2033) \
	M(C, Core12Features_, shaderStorageTexelBufferArrayDynamicIndexing,       2034) \
	M(C, Core12Features_, shaderUniformBufferArrayNonUniformIndexing,         2035) \
	M(C, Core12Features_, shaderSampledImageArrayNonUniformIndexing,          2036) \
	M(C, Core12Features_, shaderStorageBufferArrayNonUniformIndexing,         2037) \
	M(C, Core12Features_, shaderStorageImageArrayNonUniformIndexing,          2038) \
	M(C, Core12Features_, shaderInputAttachmentArrayNonUniformIndexing,       2039) \
	M(C, Core12Features_, shaderUniformTexelBufferArrayNonUniformIndexing,    2040) \
	M(C, Core12Features_, shaderStorageTexelBufferArrayNonUniformIndexing,    2041) \
	M(C, Core12Features_, descriptorBindingUniformBufferUpdateAfterBind,      2042) \
	M(C, Core12Features_, descriptorBindingSampledImageUpdateAfterBind,       2043) \
	M(C, Core12Features_, descriptorBindingStorageImageUpdateAfterBind,       2044) \
	M(C, Core12Features_, descriptorBindingStorageBufferUpdateAfterBind,      2045) \
	M(C, Core12Features_, descriptorBindingUniformTexelBufferUpdateAfterBind, 2046) \
	M(C, Core12Features_, descriptorBindingStorageTexelBufferUpdateAfterBind, 2047) \
	M(C, Core12Features_, descriptorBindingUpdateUnusedWhilePending,          2048) \
	M(C, Core12Features_, descriptorBindingPartiallyBound,                    2049) \
	M(C, Core12Features_, descriptorBindingVariableDescriptorCount,           2050) \
	M(C, Core12Features_, runtimeDescriptorArray,                             2051) \
	M(C, Core12Features_, samplerFilterMinmax,                                2052) \
	M(C, Core12Features_, scalarBlockLayout,                                  2053) \
	M(C, Core12Features_, imagelessFramebuffer,                               2054) \
	M(C, Core12Features_, uniformBufferStandardLayout,                        2055) \
	M(C, Core12Features_, shaderSubgroupExtendedTypes,                        2056) \
	M(C, Core12Features_, separateDepthStencilLayouts,                        2057) \
	M(C, Core12Features_, hostQueryReset,                                     2058) \
	M(C, Core12Features_, timelineSemaphore,                                  2059) \
	M(C, Core12Features_, bufferDeviceAddress,                                2060) \
	M(C, Core12Features_, bufferDeviceAddressCaptureReplay,                   2061) \
	M(C, Core12Features_, bufferDeviceAddressMultiDevice,                     2062) \
	M(C, Core12Features_, vulkanMemoryModel,                                  2063) \
	M(C, Core12Features_, vulkanMemoryModelDeviceScope,                       2064) \
	M(C, Core12Features_, vulkanMemoryModelAvailabilityVisibilityChains,      2065) \
	M(C, Core12Features_, shaderOutputViewportIndex,                          2066) \
	M(C, Core12Features_, shaderOutputLayer,                                  2067) \
	M(C, Core12Features_, subgroupBroadcastDynamicId,                         2068)

// VkPhysicalDeviceVulkan12Properties
#define VK_DEVICE_ANALYTICS_KEYS_CORE12_PROPS(M, C) \
	M(C, Core12Props_, driverID,                                             2069) \
	M(C, Core12Props_, denormBehaviorIndependence,                           2070) \
	M(C, Core12Props_, roundingModeIndependence,                             2071) \
	M(C, Core12Props_, maxUpdateAfterBindDescriptorsInAllPools,              2072) \
	M(C, Core12Props_, maxPerStageDescriptorUpdateAfterBindSamplers,         2073) \
	M(C, Core12Props_, maxPerStageDescriptorUpdateAfterBindUniformBuffers,   2074) \
	M(C, Core12Props_, maxPerStageDescriptorUpdateAfterBindStorageBuffers,   2075) \
	M(C, Core12Props_, maxPerStageDescriptorUpdateAfterBindSampledImages,    2076) \
	M(C, Core12Props_, maxPerStageDescriptorUpdateAfterBindStorageImages,    2077) \
	M(C, Core12Props_, maxPerStageDescriptorUpdateAfterBindInputAttachments, 2078) \
	M(C, Core12Props_, maxPerStageUpdateAfterBindResources,                  2079) \
	M(C, Core12Props_, supportedDepthResolveModes,                           2080) \
	M(C, Core12Props_, supportedStencilResolveModes,                         2081) \
	M(C, Core12Props_, framebufferIntegerColorSampleCounts,                  2082) \
	M(C, Core12Props_, maxTimelineSemaphoreValueDifference,                  2083) \
	M(C, Core12Props_, shaderSignedZeroInfNanPreserveFloat16,                2084) \
	M(C, Core12Props_, shaderSignedZeroInfNanPreserveFloat32,                2085) \
	M(C, Core12Props_, shaderSignedZeroInfNanPreserveFloat64,                2086) \
	M(C, Core12Props_, shaderDenormPreserveFloat16,                          2087) \
	M(C, Core12Props_, shaderDenormPreserveFloat32,                          2088) \
	M(C, Core12Props_, shaderDenormPreserveFloat64,                          2089) \
	M(C, Core12Props_, shaderDenormFlushToZeroFloat16,                       2090) \
	M(C, Core12Props_, shaderDenormFlushToZeroFloat32,                       2091) \
	M(C, Core12Props_, shaderDenormFlushToZeroFloat64,                       2092) \
	M(C, Core12Props_, shaderRoundingModeRTEFloat16,                         2093) \
	M(C, Core12Props_, shaderRoundingModeRTEFloat32,                         2094) \
	M(C, Core12Props_, shaderRoundingModeRTEFloat64,                         2095) \
	M(C, Core12Props_, shaderRoundingModeRTZFloat16,                         2096) \
	M(C, Core12Props_, shaderRoundingModeRTZFloat32,                         2097) \
	M(C, Core12Props_, shaderRoundingModeRTZFloat64,                         2098) \
	M(C, Core12Props_, shaderUniformBufferArrayNonUniformIndexingNative,     2099) \
	M(C, Core12Props_, shaderSampledImageArrayNonUniformIndexingNative,      2100) \
	M(C, Core12Props_, shaderStorageBufferArrayNonUniformIndexingNative,     2101) \
	M(C, Core12Props_, shaderStorageImageArrayNonUniformIndexingNative,      2102) \
	M(C, Core12Props_, shaderInputAttachmentArrayNonUniformIndexingNative,   2103) \
	M(C, Core12Props_, robustBufferAccessUpdateAfterBind,                    2104) \
	M(C, Core12Props_, quadDivergentImplicitLod,                             2105) \
	M(C, Core12Props_, independentResolveNone,                               2106) \
	M(C, Core12Props_, independentResolve,                                   2107) \
	M(C, Core12Props_, filterMinmaxSingleComponentFormats,                   2108) \
	M(C, Core12Props_, filterMinmaxImageComponentMapping,                    2109) \
	M(C, Core12Props_, driverName,                                           2110) \
	M(C, Core12Props_, driverInfo,                                           2111)

// VkPhysicalDeviceVulkan12Properties::conformanceVersion
#define VK_DEVICE_ANALYTICS_KEYS_CORE12_PROPS_CONFORMANCE(M, C) \
	M(C, Core12Props_conformanceVersion_, major,    2112) \
	M(C, Core12Props_conformanceVersion_, minor,    2113) \
	M(C, Core12Props_conformanceVersion_, subminor, 2114) \
	M(C, Core12Props_conformanceVersion_, patch,    2115)

// VkPhysicalDeviceVulkan13Features
#define VK_DEVICE_ANALYTICS_KEYS_CORE13_FEATURES(M, C) \
	M(C, Core13Features_, robustImageAccess,                                  2116) \
	M(C, Core13Features_, inlineUniformBlock,                                 2117) \
	M(C, Core13Features_, descriptorBindingInlineUniformBlockUpdateAfterBind, 2118) \
	M(C, Core13Features_, pipelineCreationCacheControl,                       2119) \
	M(C, Core13Features_, privateData,                                        2120) \
	M(C, Core13Features_, shaderDemoteToHelperInvocation,                     2121) \
	M(C, Core13Features_, shaderTerminateInvocation,                          2122) \
	M(C, Core13Features_, subgroupSizeControl,                                2123) \
	M(C, Core13Features_, computeFullSubgroups,                               2124) \
	M(C, Core13Features_, synchronization2,                                   2125) \
	M(C, Core13Features_, textureCompressionASTC_HDR,                         2126) \
	M(C, Core13Features_, shaderZeroInitializeWorkgroupMemory,                2127) \
	M(C, Core13Features_, dynamicRendering,                                   2128) \
	M(C, Core13Features_, shaderIntegerDotProduct,                            2129) \
	M(C, Core13Features_, maintenance4,                                       2130)

// VkPhysicalDeviceVulkan13Properties
#define VK_DEVICE_ANALYTICS_KEYS_CORE13_PROPS(M, C) \
	M(C, Core13Props_, minSubgroupSize,                                         2131) \
	M(C, Core13Props_, maxSubgroupSize,                                         2132) \
	M(C, Core13Props_, maxComputeWorkgroupSubgroups,                            2133) \
	M(C, Core13Props_, requiredSubgroupSizeStages,                              2134) \
	M(C, Core13Props_, maxInlineUniformBlockSize,                               2135) \
	M(C, Core13Props_, maxPerStageDescriptorInlineUniformBlocks,                2136) \
	M(C, Core13Props_, maxDescriptorSetInlineUniformBlocks,                     2137) \
	M(C, Core13Props_, maxInlineUniformTotalSize,                               2138) \
	M(C, Core13Props_, integerDotProduct8BitUnsignedAccelerated,                2139) \
	M(C, Core13Props_, integerDotProduct8BitSignedAccelerated,                  2140) \
	M(C, Core13Props_, integerDotProduct8BitMixedSignednessAccelerated,         2141) \
	M(C, Core13Props_, integerDotProduct4x8BitPackedUnsignedAccelerated,        2142) \
	M(C, Core13Props_, integerDotProduct4x8BitPackedSignedAccelerated,          2143) \
	M(C, Core13Props_, integerDotProduct4x8BitPackedMixedSignednessAccelerated, 2144) \
	M(C, Core13Props_, integerDotProduct16BitUnsignedAccelerated,               2145) \
	M(C, Core13Props_, integerDotProduct16BitSignedAccelerated,                 2146) \
	M(C, Core13Props_, integerDotProduct16BitMixedSignednessAccelerated,        2147) \
	M(C, Core13Props_, integerDotProduct32BitUnsignedAccelerated,               2148) \
	M(C, Core13Props_, integerDotProduct32BitSignedAccelerated,                 2149) \
	M(C, Core13Props_, integerDotProduct32BitMixedSignednessAccelerated,        2150) \
	M(C, Core13Props_, integerDotProduct64BitUnsignedAccelerated,               2151) \
	M(C, Core13Props_, integerDotProduct64BitSignedAccelerated,                 2152) \
	M(C, Core13Props_, integerDotProduct64BitMixedSignednessAccelerated,        2153) \
	M(C, Core13Props_, storageTexelBufferOffsetSingleTexelAlignment,            2154) \
	M(C, Core13Props_, uniformTexelBufferOffsetSingleTexelAlignment,            2155) \
	M(C, Core13Props_, storageTexelBufferOffsetAlignmentBytes,                  2156) \
	M(C, Core13Props_, uniformTexelBufferOffsetAlignmentBytes,                  2157) \
	M(C, Core13Props_, maxBufferSize,                                           2158)

// VkPhysicalDeviceVulkan14Features
#define VK_DEVICE_ANALYTICS_KEYS_CORE14_FEATURES(M, C) \
	M(C, Core14Features_, globalPriorityQuery,                    2159) \
	M(C, Core14Features_, shaderSubgroupRotate,                   2160) \
	M(C, Core14Features_, shaderSubgroupRotateClustered,          2161) \
	M(C, Core14Features_, shaderFloatControls2,                   2162) \
	M(C, Core14Features_, shaderExpectAssume,                     2163) \
	M(C, Core14Features_, rectangularLines,                       2164) \
	M(C, Core14Features_, bresenhamLines,                         2165) \
	M(C, Core14Features_, smoothLines,                            2166) \
	M(C, Core14Features_, stippledRectangularLines,               2167) \
	M(C, Core14Features_, stippledBresenhamLines,                 2168) \
	M(C, Core14Features_, stippledSmoothLines,                    2169) \
	M(C, Core14Features_, vertexAttributeInstanceRateDivisor,     2170) \
	M(C, Core14Features_, vertexAttributeInstanceRateZeroDivisor, 2171) \
	M(C, Core14Features_, indexTypeUint8,                         2172) \
	M(C, Core14Features_, dynamicRenderingLocalRead,              2173) \
	M(C, Core14Features_, maintenance5,                           2174) \
	M(C, Core14Features_, maintenance6,                           2175) \
	M(C, Core14Features_, pipelineProtectedAccess,                2176) \
	M(C, Core14Features_, pipelineRobustness,                     2177) \
	M(C, Core14Features_, hostImageCopy,                          2178) \
	M(C, Core14Features_, pushDescriptor,                         2179)

// VkPhysicalDeviceVulkan14Properties
#define VK_DEVICE_ANALYTICS_KEYS_CORE14_PROPS(M, C) \
	M(C, Core14Props_, lineSubPixelPrecisionBits,                           2180) \
	M(C, Core14Props_, maxVertexAttribDivisor,                              2181) \
	M(C, Core14Props_, maxPushDescriptors,                                  2182) \
	M(C, Core14Props_, maxCombinedImageSamplerDescriptorCount,              2183) \
	M(C, Core14Props_, defaultRobustnessStorageBuffers,                     2184) \
	M(C, Core14Props_, defaultRobustnessUniformBuffers,                     2185) \
	M(C, Core14Props_, defaultRobustnessVertexInputs,                       2186) \
	M(C, Core14Props_, defaultRobustnessImages,                             2187) \
	M(C, Core14Props_, supportsNonZeroFirstInstance,                        2188) \
	M(C, Core14Props_, dynamicRenderingLocalReadDepthStencilAttachments,    2189) \
	M(C, Core14Props_, dynamicRenderingLocalReadMultisampledAttachments,    2190) \
	M(C, Core14Props_, earlyFragmentMultisampleCoverageAfterSampleCounting, 2191) \
	M(C, Core14Props_, earlyFragmentSampleMaskTestBeforeSampleCounting,     2192) \
	M(C, Core14Props_, depthStencilSwizzleOneSupport,                       2193) \
	M(C, Core14Props_, polygonModePointSize,                                2194) \
	M(C, Core14Props_, nonStrictSinglePixelWideLinesUseParallelogram,       2195) \
	M(C, Core14Props_, nonStrictWideLinesUseParallelogram,                  2196) \
	M(C, Core14Props_, blockTexelViewCompatibleMultipleLayers,              2197) \
	M(C, Core14Props_, fragmentShadingRateClampCombinerInputs,              2198) \
	M(C, Core14Props_, identicalMemoryTypeRequirements,                     2199)

// VkPhysicalDevice16BitStorageFeatures
#define VK_DEVICE_ANALYTICS_KEYS_16_BIT_STORAGE_FEATURES(M, C) \
	M(C, Dev_16BitStorageFeatures_, storageBuffer16BitAccess,           2200) \
	M(C, Dev_16BitStorageFeatures_, uniformAndStorageBuffer16BitAccess, 2201) \
	M(C, Dev_16BitStorageFeatures_, storagePushConstant16,              2202) \
	M(C, Dev_16BitStorageFeatures_, storageInputOutput16,               2203)

// VkPhysicalDevice8BitStorageFeatures
#define VK_DEVICE_ANALYTICS_KEYS_8_BIT_STORAGE_FEATURES(M, C) \
	M(C, Dev_8BitStorageFeatures_, storageBuffer8BitAccess,           2204) \
	M(C, Dev_8BitStorageFeatures_, uniformAndStorageBuffer8BitAccess, 2205) \
	M(C, Dev_8BitStorageFeatures_, storagePushConstant8,              2206)

// VkPhysicalDeviceCustomBorderColorFeaturesEXT
#define VK_DEVICE_ANALYTICS_KEYS_CUSTOM_BORDER_COLOR_FEATURES_EXT(M, C) \
	M(C, CustomBorderColorFeaturesEXT_, customBorderColors,             2207) \
	M(C, CustomBorderColorFeaturesEXT_, customBorderColorWithoutFormat, 2208)

// VkPhysicalDeviceDescriptorIndexingFeatures
#define VK_DEVICE_ANALYTICS_KEYS_DESCRIPTOR_INDEXING_FEATURES(M, C) \
	M(C, DescriptorIndexingFeatures_, shaderInputAttachmentArrayDynamicIndexing,          2209) \
	M(C, DescriptorIndexingFeatures_, shaderUniformTexelBufferArrayDynamicIndexing,       2210) \
	M(C, DescriptorIndexingFeatures_, shaderStorageTexelBufferArrayDynamicIndexing,       2211) \
	M(C, DescriptorIndexingFeatures_, shaderUniformBufferArrayNonUniformIndexing,         2212) \
	M(C, DescriptorIndexingFeatures_, shaderSampledImageArrayNonUniformIndexing,          2213) \
	M(C, DescriptorIndexingFeatures_, shaderStorageBufferArrayNonUniformIndexing,         2214) \
	M(C, DescriptorIndexingFeatures_, shaderStorageImageArrayNonUniformIndexing,          2215) \
	M(C, DescriptorIndexingFeatures_, shaderInputAttachmentArrayNonUniformIndexing,       2216) \
	M(C, DescriptorIndexingFeatures_, shaderUniformTexelBufferArrayNonUniformIndexing,    2217) \
	M(C, DescriptorIndexingFeatures_, shaderStorageTexelBufferArrayNonUniformIndexing,    2218) \
	M(C, DescriptorIndexingFeatures_, descriptorBindingUniformBufferUpdateAfterBind,      2219) \
	M(C, DescriptorIndexingFeatures_, descriptorBindingSampledImageUpdateAfterBind,       2220) \
	M(C, DescriptorIndexingFeatures_, descriptorBindingStorageImageUpdateAfterBind,       2221) \
	M(C, DescriptorIndexingFeatures_, descriptorBindingStorageBufferUpdateAfterBind,      2222) \
	M(C, DescriptorIndexingFeatures_, descriptorBindingUniformTexelBufferUpdateAfterBind, 2223) \
	M(C, DescriptorIndexingFeatures_, descriptorBindingStorageTexelBufferUpdateAfterBind, 2224) \
	M(C, DescriptorIndexingFeatures_, descriptorBindingUpdateUnusedWhilePending,          2225) \
	M(C, DescriptorIndexingFeatures_, descriptorBindingPartiallyBound,                    2226) \
	M(C, DescriptorIndexingFeatures_, descriptorBindingVariableDescriptorCount,           2227) \
	M(C, DescriptorIndexingFeatures_, runtimeDescriptorArray,                             2228)

// VkPhysicalDeviceFloatControlsProperties
#define VK_DEVICE_ANALYTICS_KEYS_FLOAT_CONTROLS_PROPERTIES(M, C) \
	M(C, FloatControlsProperties_, denormBehaviorIndependence,            2229) \
	M(C, FloatControlsProperties_, roundingModeIndependence,              2230) \
	M(C, FloatControlsProperties_, shaderSignedZeroInfNanPreserveFloat16, 2231) \
	M(C, FloatControlsProperties_, shaderSignedZeroInfNanPreserveFloat32, 2232) \
	M(C, FloatControlsProperties_, shaderSignedZeroInfNanPreserveFloat64, 2233) \
	M(C, FloatControlsProperties_, shaderDenormPreserveFloat16,           2234) \
	M(C, FloatControlsProperties_, shaderDenormPreserveFloat32,           2235) \
	M(C, FloatControlsProperties_, shaderDenormPreserveFloat64,           2236) \
	M(C, FloatControlsProperties_, shaderDenormFlushToZeroFloat16,        2237) \
	M(C, FloatControlsProperties_, shaderDenormFlushToZeroFloat32,        2238) \
	M(C, FloatControlsProperties_, shaderDenormFlushToZeroFloat64,        2239) \
	M(C, FloatControlsProperties_, shaderRoundingModeRTEFloat16,          2240) \
	M(C, FloatControlsProperties_, shaderRoundingModeRTEFloat32,          2241) \
	M(C, FloatControlsProperties_, shaderRoundingModeRTEFloat64,          2242) \
	M(C, FloatControlsProperties_, shaderRoundingModeRTZFloat16,          2243) \
	M(C, FloatControlsProperties_, shaderRoundingModeRTZFloat32,          2244) \
	M(C, FloatControlsProperties_, shaderRoundingModeRTZFloat64,          2245)

// VkPhysicalDeviceImage2DViewOf3DFeaturesEXT
#define VK_DEVICE_ANALYTICS_KEYS_IMAGE2D_VIEW_OF3D_FEATURES_EXT(M, C) \
	M(C, Image2DViewOf3DFeaturesEXT_, image2DViewOf3D,   2246) \
	M(C, Image2DViewOf3DFeaturesEXT_, sampler2DViewOf3D, 2247)

// VkPhysicalDeviceIndexTypeUint8Features
#define VK_DEVICE_ANALYTICS_KEYS_INDEX_TYPE_UINT8_FEATURES(M, C) \
	M(C, IndexTypeUint8Features_, indexTypeUint8, 2248)

// VkPhysicalDeviceLineRasterizationFeatures
#define VK_DEVICE_ANALYTICS_KEYS_LINE_RASTERIZATION_FEATURES(M, C) \
	M(C, LineRasterizationFeatures_, rectangularLines,         2249) \
	M(C, LineRasterizationFeatures_, bresenhamLines,           2250) \
	M(C, LineRasterizationFeatures_, smoothLines,              2251) \
	M(C, LineRasterizationFeatures_, stippledRectangularLines, 2252) \
	M(C, LineRasterizationFeatures_, stippledBresenhamLines,   2253) \
	M(C, LineRasterizationFeatures_, stippledSmoothLines,      2254)

// VkPhysicalDeviceMultiviewFeatures
#define VK_DEVICE_ANALYTICS_KEYS_MULTIVIEW_FEATURES(M, C) \
	M(C, MultiviewFeatures_, multiview,                   2255) \
	M(C, MultiviewFeatures_, multiviewGeometryShader,     2256) \
	M(C, MultiviewFeatures_, multiviewTessellationShader, 2257)

// VkPhysicalDeviceMultiviewProperties
#define VK_DEVICE_ANALYTICS_KEYS_MULTIVIEW_PROPERTIES(M, C) \
	M(C, MultiviewProperties_, maxMultiviewViewCount,     2258) \
	M(C, MultiviewProperties_, maxMultiviewInstanceIndex, 2259)

// VkPhysicalDevicePrimitiveTopologyListRestartFeaturesEXT
#define VK_DEVICE_ANALYTICS_KEYS_PRIMITIVE_TOPOLOGY_LIST_RESTART_FEATURES_EXT(M, C) \
	M(C, PrimitiveTopologyListRestartFeaturesEXT_, primitiveTopologyListRestart,      2260) \
	M(C, PrimitiveTopologyListRestartFeaturesEXT_, primitiveTopologyPatchListRestart, 2261)

// VkPhysicalDevicePrimitivesGeneratedQueryFeaturesEXT
#define VK_DEVICE_ANALYTICS_KEYS_PRIMITIVES_GENERATED_QUERY_FEATURES_EXT(M, C) \
	M(C, PrimitivesGeneratedQueryFeaturesEXT_, primitivesGeneratedQuery,                      2262) \
	M(C, PrimitivesGeneratedQueryFeaturesEXT_, primitivesGeneratedQueryWithRasterizerDiscard, 2263) \
	M(C, PrimitivesGeneratedQueryFeaturesEXT_, primitivesGeneratedQueryWithNonZeroStreams,    2264)

// VkPhysicalDeviceProtectedMemoryFeatures
#define VK_DEVICE_ANALYTICS_KEYS_PROTECTED_MEMORY_FEATURES(M, C) \
	M(C, ProtectedMemoryFeatures_, protectedMemory, 2265)

// VkPhysicalDeviceProvokingVertexFeaturesEXT
#define VK_DEVICE_ANALYTICS_KEYS_PROVOKING_VERTEX_FEATURES_EXT(M, C) \
	M(C, ProvokingVertexFeaturesEXT_, provokingVertexLast,                       2266) \
	M(C, ProvokingVertexFeaturesEXT_, transformFeedbackPreservesProvokingVertex, 2267)

// VkPhysicalDeviceRelaxedLineRasterizationFeaturesIMG
#define VK_DEVICE_ANALYTICS_KEYS_RELAXED_LINE_RASTERIZATION_FEATURES_IMG(M, C) \
	M(C, RelaxedLineRasterizationFeaturesIMG_, relaxedLineRasterization, 2268)

// VkPhysicalDeviceSamplerYcbcrConversionFeatures
#define VK_DEVICE_ANALYTICS_KEYS_SAMPLER_YCBCR_CONVERSION_FEATURES(M, C) \
	M(C, SamplerYcbcrConversionFeatures_, samplerYcbcrConversion, 2269)

// VkPhysicalDeviceShaderAtomicInt64Features
#define VK_DEVICE_ANALYTICS_KEYS_SHADER_ATOMIC_INT64_FEATURES(M, C) \
	M(C, ShaderAtomicInt64Features_, shaderBufferInt64Atomics, 2270) \
	M(C, ShaderAtomicInt64Features_, shaderSharedInt64Atomics, 2271)

// VkPhysicalDeviceShaderDrawParametersFeatures
#define VK_DEVICE_ANALYTICS_KEYS_SHADER_DRAW_PARAMETERS_FEATURES(M, C) \
	M(C, ShaderDrawParametersFeatures_, shaderDrawParameters, 2272)

// VkPhysicalDeviceShaderFloat16Int8Features
#define VK_DEVICE_ANALYTICS_KEYS_SHADER_FLOAT16_INT8_FEATURES(M, C) \
	M(C, ShaderFloat16Int8Features_, shaderFloat16, 2273) \
	M(C, ShaderFloat16Int8Features_, shaderInt8,    2274)

// VkPhysicalDeviceShaderIntegerDotProductFeatures
#define VK_DEVICE_ANALYTICS_KEYS_SHADER_INTEGER_DOT_PRODUCT_FEATURES(M, C) \
	M(C, ShaderIntegerDotProductFeatures_, shaderIntegerDotProduct, 2275)

// VkPhysicalDeviceShaderSubgroupExtendedTypesFeatures
#define VK_DEVICE_ANALYTICS_KEYS_SHADER_SUBGROUP_EXTENDED_TYPES_FEATURES(M, C) \
	M(C, ShaderSubgroupExtendedTypesFeatures_, shaderSubgroupExtendedTypes, 2276)

// VkPhysicalDeviceShaderSubgroupUniformControlFlowFeaturesKHR
#define VK_DEVICE_ANALYTICS_KEYS_SHADER_SUBGROUP_UNIFORM_CONTROL_FLOW_FEATURES_KHR(M, C) \
	M(C, ShaderSubgroupUniformControlFlowFeaturesKHR_, shaderSubgroupUniformControlFlow, 2277)

// VkPhysicalDeviceTransformFeedbackFeaturesEXT
#define VK_DEVICE_ANALYTICS_KEYS_TRANSFORM_FEEDBACK_FEATURES_EXT(M, C) \
	M(C, TransformFeedbackFeaturesEXT_, transformFeedback, 2278) \
	M(C, TransformFeedbackFeaturesEXT_, geometryStreams,   2279)

// VkPhysicalDeviceVariablePointersFeatures
#define VK_DEVICE_ANALYTICS_KEYS_VARIABLE_POINTERS_FEATURES(M, C) \
	M(C, VariablePointersFeatures_, variablePointersStorageBuffer, 2280) \
	M(C, VariablePointersFeatures_, variablePointers,              2281)

// VkPhysicalDeviceVertexAttributeDivisorFeatures
#define VK_DEVICE_ANALYTICS_KEYS_VERTEX_ATTRIBUTE_DIVISOR_FEATURES(M, C) \
	M(C, VertexAttributeDivisorFeatures_, vertexAttributeInstanceRateDivisor,     2282) \
	M(C, VertexAttributeDivisorFeatures_, vertexAttributeInstanceRateZeroDivisor, 2283)

// VkFormat × VkFormatProperties (linear / optimal / buffer)
#define VK_DEVICE_ANALYTICS_KEYS_FORMATS(M, C) \
	M(C, Format_, VK_FORMAT_R4G4_UNORM_PACK8,           2400) \
	M(C, Format_, VK_FORMAT_R4G4B4A4_UNORM_PACK16,      2403) \
	M(C, Format_, VK_FORMAT_B4G4R4A4_UNORM_PACK16,      2406) \
	M(C, Format_, VK_FORMAT_R5G6B5_UNORM_PACK16,        2409) \
	M(C, Format_, VK_FORMAT_B5G6R5_UNORM_PACK16,        2412) \
	M(C, Format_, VK_FORMAT_R5G5B5A1_UNORM_PACK16,      2415) \
	M(C, Format_, VK_FORMAT_B5G5R5A1_UNORM_PACK16,      2418) \
	M(C, Format_, VK_FORMAT_A1R5G5B5_UNORM_PACK16,      2421) \
	M(C, Format_, VK_FORMAT_R8_UNORM,                   2424) \
	M(C, Format_, VK_FORMAT_R8_SNORM,                   2427) \
	M(C, Format_, VK_FORMAT_R8_USCALED,                 2430) \
	M(C, Format_, VK_FORMAT_R8_SSCALED,                 2433) \
	M(C, Format_, VK_FORMAT_R8_UINT,                    2436) \
	M(C, Format_, VK_FORMAT_R8_SINT,                    2439) \
	M(C, Format_, VK_FORMAT_R8_SRGB,                    2442) \
	M(C, Format_, VK_FORMAT_R8G8_UNORM,                 2445) \
	M(C, Format_, VK_FORMAT_R8G8_SNORM,                 2448) \
	M(C, Format_, VK_FORMAT_R8G8_USCALED,               2451) \
	M(C, Format_, VK_FORMAT_R8G8_SSCALED,               2454) \
	M(C, Format_, VK_FORMAT_R8G8_UINT,                  2457) \
	M(C, Format_, VK_FORMAT_R8G8_SINT,                  2460) \
	M(C, Format_, VK_FORMAT_R8G8_SRGB,                  2463) \
	M(C, Format_, VK_FORMAT_R8G8B8_UNORM,               2466) \
	M(C, Format_, VK_FORMAT_R8G8B8_SNORM,               2469) \
	M(C, Format_, VK_FORMAT_R8G8B8_USCALED,             2472) \
	M(C, Format_, VK_FORMAT_R8G8B8_SSCALED,             2475) \
	M(C, Format_, VK_FORMAT_R8G8B8_UINT,                2478) \
	M(C, Format_, VK_FORMAT_R8G8B8_SINT,                2481) \
	M(C, Format_, VK_FORMAT_R8G8B8_SRGB,                2484) \
	M(C, Format_, VK_FORMAT_B8G8R8_UNORM,               2487) \
	M(C, Format_, VK_FORMAT_B8G8R8_SNORM,               2490) \
	M(C, Format_, VK_FORMAT_B8G8R8_USCALED,             2493) \
	M(C, Format_, VK_FORMAT_B8G8R8_SSCALED,             2496) \
	M(C, Format_, VK_FORMAT_B8G8R8_UINT,                2499) \
	M(C, Format_, VK_FORMAT_B8G8R8_SINT,                2502) \
	M(C, Format_, VK_FORMAT_B8G8R8_SRGB,                2505) \
	M(C, Format_, VK_FORMAT_R8G8B8A8_UNORM,             2508) \
	M(C, Format_, VK_FORMAT_R8G8B8A8_SNORM,             2511) \
	M(C, Format_, VK_FORMAT_R8G8B8A8_USCALED,           2514) \
	M(C, Format_, VK_FORMAT_R8G8B8A8_SSCALED,           2517) \
	M(C, Format_, VK_FORMAT_R8G8B8A8_UINT,              2520) \
	M(C, Format_, VK_FORMAT_R8G8B8A8_SINT,              2523) \
	M(C, Format_, VK_FORMAT_R8G8B8A8_SRGB,              2526) \
	M(C, Format_, VK_FORMAT_B8G8R8A8_UNORM,             2529) \
	M(C, Format_, VK_FORMAT_B8G8R8A8_SNORM,             2532) \
	M(C, Format_, VK_FORMAT_B8G8R8A8_USCALED,           2535) \
	M(C, Format_, VK_FORMAT_B8G8R8A8_SSCALED,           2538) \
	M(C, Format_, VK_FORMAT_B8G8R8A8_UINT,              2541) \
	M(C, Format_, VK_FORMAT_B8G8R8A8_SINT,              2544) \
	M(C, Format_, VK_FORMAT_B8G8R8A8_SRGB,              2547) \
	M(C, Format_, VK_FORMAT_A8B8G8R8_UNORM_PACK32,      2550) \
	M(C, Format_, VK_FORMAT_A8B8G8R8_SNORM_PACK32,      2553) \
	M(C, Format_, VK_FORMAT_A8B8G8R8_USCALED_PACK32,    2556) \
	M(C, Format_, VK_FORMAT_A8B8G8R8_SSCALED_PACK32,    2559) \
	M(C, Format_, VK_FORMAT_A8B8G8R8_UINT_PACK32,       2562) \
	M(C, Format_, VK_FORMAT_A8B8G8R8_SINT_PACK32,       2565) \
	M(C, Format_, VK_FORMAT_A8B8G8R8_SRGB_PACK32,       2568) \
	M(C, Format_, VK_FORMAT_A2R10G10B10_UNORM_PACK32,   2571) \
	M(C, Format_, VK_FORMAT_A2R10G10B10_SNORM_PACK32,   2574) \
	M(C, Format_, VK_FORMAT_A2R10G10B10_USCALED_PACK32, 2577) \
	M(C, Format_, VK_FORMAT_A2R10G10B10_SSCALED_PACK32, 2580) \
	M(C, Format_, VK_FORMAT_A2R10G10B10_UINT_PACK32,    2583) \
	M(C, Format_, VK_FORMAT_A2R10G10B10_SINT_PACK32,    2586) \
	M(C, Format_, VK_FORMAT_A2B10G10R10_UNORM_PACK32,   2589) \
	M(C, Format_, VK_FORMAT_A2B10G10R10_SNORM_PACK32,   2592) \
	M(C, Format_, VK_FORMAT_A2B10G10R10_USCALED_PACK32, 2595) \
	M(C, Format_, VK_FORMAT_A2B10G10R10_SSCALED_PACK32, 2598) \
	M(C, Format_, VK_FORMAT_A2B10G10R10_UINT_PACK32,    2601) \
	M(C, Format_, VK_FORMAT_A2B10G10R10_SINT_PACK32,    2604) \
	M(C, Format_, VK_FORMAT_R16_UNORM,                  2607) \
	M(C, Format_, VK_FORMAT_R16_SNORM,                  2610) \
	M(C, Format_, VK_FORMAT_R16_USCALED,                2613) \
	M(C, Format_, VK_FORMAT_R16_SSCALED,                2616) \
	M(C, Format_, VK_FORMAT_R16_UINT,                   2619) \
	M(C, Format_, VK_FORMAT_R16_SINT,                   2622) \
	M(C, Format_, VK_FORMAT_R16_SFLOAT,                 2625) \
	M(C, Format_, VK_FORMAT_R16G16_UNORM,               2628) \
	M(C, Format_, VK_FORMAT_R16G16_SNORM,               2631) \
	M(C, Format_, VK_FORMAT_R16G16_USCALED,             2634) \
	M(C, Format_, VK_FORMAT_R16G16_SSCALED,             2637) \
	M(C, Format_, VK_FORMAT_R16G16_UINT,                2640) \
	M(C, Format_, VK_FORMAT_R16G16_SINT,                2643) \
	M(C, Format_, VK_FORMAT_R16G16_SFLOAT,              2646) \
	M(C, Format_, VK_FORMAT_R16G16B16_UNORM,            2649) \
	M(C, Format_, VK_FORMAT_R16G16B16_SNORM,            2652) \
	M(C, Format_, VK_FORMAT_R16G16B16_USCALED,          2655) \
	M(C, Format_, VK_FORMAT_R16G16B16_SSCALED,          2658) \
	M(C, Format_, VK_FORMAT_R16G16B16_UINT,             2661) \
	M(C, Format_, VK_FORMAT_R16G16B16_SINT,             2664) \
	M(C, Format_, VK_FORMAT_R16G16B16_SFLOAT,           2667) \
	M(C, Format_, VK_FORMAT_R16G16B16A16_UNORM,         2670) \
	M(C, Format_, VK_FORMAT_R16G16B16A16_SNORM,         2673) \
	M(C, Format_, VK_FORMAT_R16G16B16A16_USCALED,       2676) \
	M(C, Format_, VK_FORMAT_R16G16B16A16_SSCALED,       2679) \
	M(C, Format_, VK_FORMAT_R16G16B16A16_UINT,          2682) \
	M(C, Format_, VK_FORMAT_R16G16B16A16_SINT,          2685) \
	M(C, Format_, VK_FORMAT_R16G16B16A16_SFLOAT,        2688) \
	M(C, Format_, VK_FORMAT_R32_UINT,                   2691) \
	M(C, Format_, VK_FORMAT_R32_SINT,                   2694) \
	M(C, Format_, VK_FORMAT_R32_SFLOAT,                 2697) \
	M(C, Format_, VK_FORMAT_R32G32_UINT,                2700) \
	M(C, Format_, VK_FORMAT_R32G32_SINT,                2703) \
	M(C, Format_, VK_FORMAT_R32G32_SFLOAT,              2706) \
	M(C, Format_, VK_FORMAT_R32G32B32_UINT,             2709) \
	M(C, Format_, VK_FORMAT_R32G32B32_SINT,             2712) \
	M(C, Format_, VK_FORMAT_R32G32B32_SFLOAT,           2715) \
	M(C, Format_, VK_FORMAT_R32G32B32A32_UINT,          2718) \
	M(C, Format_, VK_FORMAT_R32G32B32A32_SINT,          2721) \
	M(C, Format_, VK_FORMAT_R32G32B32A32_SFLOAT,        2724) \
	M(C, Format_, VK_FORMAT_R64_UINT,                   2727) \
	M(C, Format_, VK_FORMAT_R64_SINT,                   2730) \
	M(C, Format_, VK_FORMAT_R64_SFLOAT,                 2733) \
	M(C, Format_, VK_FORMAT_R64G64_UINT,                2736) \
	M(C, Format_, VK_FORMAT_R64G64_SINT,                2739) \
	M(C, Format_, VK_FORMAT_R64G64_SFLOAT,              2742) \
	M(C, Format_, VK_FORMAT_R64G64B64_UINT,             2745) \
	M(C, Format_, VK_FORMAT_R64G64B64_SINT,             2748) \
	M(C, Format_, VK_FORMAT_R64G64B64_SFLOAT,           2751) \
	M(C, Format_, VK_FORMAT_R64G64B64A64_UINT,          2754) \
	M(C, Format_, VK_FORMAT_R64G64B64A64_SINT,          2757) \
	M(C, Format_, VK_FORMAT_R64G64B64A64_SFLOAT,        2760) \
	M(C, Format_, VK_FORMAT_B10G11R11_UFLOAT_PACK32,    2763) \
	M(C, Format_, VK_FORMAT_E5B9G9R9_UFLOAT_PACK32,     2766) \
	M(C, Format_, VK_FORMAT_D16_UNORM,                  2769) \
	M(C, Format_, VK_FORMAT_X8_D24_UNORM_PACK32,        2772) \
	M(C, Format_, VK_FORMAT_D32_SFLOAT,                 2775) \
	M(C, Format_, VK_FORMAT_S8_UINT,                    2778) \
	M(C, Format_, VK_FORMAT_D16_UNORM_S8_UINT,          2781) \
	M(C, Format_, VK_FORMAT_D24_UNORM_S8_UINT,          2784) \
	M(C, Format_, VK_FORMAT_D32_SFLOAT_S8_UINT,         2787) \
	M(C, Format_, VK_FORMAT_BC1_RGB_UNORM_BLOCK,        2790) \
	M(C, Format_, VK_FORMAT_BC1_RGB_SRGB_BLOCK,         2793) \
	M(C, Format_, VK_FORMAT_BC1_RGBA_UNORM_BLOCK,       2796) \
	M(C, Format_, VK_FORMAT_BC1_RGBA_SRGB_BLOCK,        2799) \
	M(C, Format_, VK_FORMAT_BC2_UNORM_BLOCK,            2802) \
	M(C, Format_, VK_FORMAT_BC2_SRGB_BLOCK,             2805) \
	M(C, Format_, VK_FORMAT_BC3_UNORM_BLOCK,            2808) \
	M(C, Format_, VK_FORMAT_BC3_SRGB_BLOCK,             2811) \
	M(C, Format_, VK_FORMAT_BC4_UNORM_BLOCK,            2814) \
	M(C, Format_, VK_FORMAT_BC4_SNORM_BLOCK,            2817) \
	M(C, Format_, VK_FORMAT_BC5_UNORM_BLOCK,            2820) \
	M(C, Format_, VK_FORMAT_BC5_SNORM_BLOCK,            2823) \
	M(C, Format_, VK_FORMAT_BC6H_UFLOAT_BLOCK,          2826) \
	M(C, Format_, VK_FORMAT_BC6H_SFLOAT_BLOCK,          2829) \
	M(C, Format_, VK_FORMAT_BC7_UNORM_BLOCK,            2832) \
	M(C, Format_, VK_FORMAT_BC7_SRGB_BLOCK,             2835) \
	M(C, Format_, VK_FORMAT_ETC2_R8G8B8_UNORM_BLOCK,    2838) \
	M(C, Format_, VK_FORMAT_ETC2_R8G8B8_SRGB_BLOCK,     2841) \
	M(C, Format_, VK_FORMAT_ETC2_R8G8B8A1_UNORM_BLOCK,  2844) \
	M(C, Format_, VK_FORMAT_ETC2_R8G8B8A1_SRGB_BLOCK,   2847) \
	M(C, Format_, VK_FORMAT_ETC2_R8G8B8A8_UNORM_BLOCK,  2850) \
	M(C, Format_, VK_FORMAT_ETC2_R8G8B8A8_SRGB_BLOCK,   2853) \
	M(C, Format_, VK_FORMAT_EAC_R11_UNORM_BLOCK,        2856) \
	M(C, Format_, VK_FORMAT_EAC_R11_SNORM_BLOCK,        2859) \
	M(C, Format_, VK_FORMAT_EAC_R11G11_UNORM_BLOCK,     2862) \
	M(C, Format_, VK_FORMAT_EAC_R11G11_SNORM_BLOCK,     2865) \
	M(C, Format_, VK_FORMAT_ASTC_4x4_UNORM_BLOCK,       2868) \
	M(C, Format_, VK_FORMAT_ASTC_4x4_SRGB_BLOCK,        2871) \
	M(C, Format_, VK_FORMAT_ASTC_5x4_UNORM_BLOCK,       2874) \
	M(C, Format_, VK_FORMAT_ASTC_5x4_SRGB_BLOCK,        2877) \
	M(C, Format_, VK_FORMAT_ASTC_5x5_UNORM_BLOCK,       2880) \
	M(C, Format_, VK_FORMAT_ASTC_5x5_SRGB_BLOCK,        2883) \
	M(C, Format_, VK_FORMAT_ASTC_6x5_UNORM_BLOCK,       2886) \
	M(C, Format_, VK_FORMAT_ASTC_6x5_SRGB_BLOCK,        2889) \
	M(C, Format_, VK_FORMAT_ASTC_6x6_UNORM_BLOCK,       2892) \
	M(C, Format_, VK_FORMAT_ASTC_6x6_SRGB_BLOCK,        2895) \
	M(C, Format_, VK_FORMAT_ASTC_8x5_UNORM_BLOCK,       2898) \
	M(C, Format_, VK_FORMAT_ASTC_8x5_SRGB_BLOCK,        2901) \
	M(C, Format_, VK_FORMAT_ASTC_8x6_UNORM_BLOCK,       2904) \
	M(C, Format_, VK_FORMAT_ASTC_8x6_SRGB_BLOCK,        2907) \
	M(C, Format_, VK_FORMAT_ASTC_8x8_UNORM_BLOCK,       2910) \
	M(C, Format_, VK_FORMAT_ASTC_8x8_SRGB_BLOCK,        2913) \
	M(C, Format_, VK_FORMAT_ASTC_10x5_UNORM_BLOCK,      2916) \
	M(C, Format_, VK_FORMAT_ASTC_10x5_SRGB_BLOCK,       2919) \
	M(C, Format_, VK_FORMAT_ASTC_10x6_UNORM_BLOCK,      2922) \
	M(C, Format_, VK_FORMAT_ASTC_10x6_SRGB_BLOCK,       2925) \
	M(C, Format_, VK_FORMAT_ASTC_10x8_UNORM_BLOCK,      2928) \
	M(C, Format_, VK_FORMAT_ASTC_10x8_SRGB_BLOCK,       2931) \
	M(C, Format_, VK_FORMAT_ASTC_10x10_UNORM_BLOCK,     2934) \
	M(C, Format_, VK_FORMAT_ASTC_10x10_SRGB_BLOCK,      2937) \
	M(C, Format_, VK_FORMAT_ASTC_12x10_UNORM_BLOCK,     2940) \
	M(C, Format_, VK_FORMAT_ASTC_12x10_SRGB_BLOCK,      2943) \
	M(C, Format_, VK_FORMAT_ASTC_12x12_UNORM_BLOCK,     2946) \
	M(C, Format_, VK_FORMAT_ASTC_12x12_SRGB_BLOCK,      2949)

// Device extensions
#define VK_DEVICE_ANALYTICS_KEYS_EXT_DEVICE(M, C) \
	M(C, ExtDevice_, AMDX_dense_geometry_format,                      3000) \
	M(C, ExtDevice_, AMDX_shader_enqueue,                             3001) \
	M(C, ExtDevice_, AMD_anti_lag,                                    3002) \
	M(C, ExtDevice_, AMD_buffer_marker,                               3003) \
	M(C, ExtDevice_, AMD_device_coherent_memory,                      3004) \
	M(C, ExtDevice_, AMD_display_native_hdr,                          3005) \
	M(C, ExtDevice_, AMD_draw_indirect_count,                         3006) \
	M(C, ExtDevice_, AMD_gcn_shader,                                  3007) \
	M(C, ExtDevice_, AMD_gpa_interface,                               3008) \
	M(C, ExtDevice_, AMD_gpu_shader_half_float,                       3009) \
	M(C, ExtDevice_, AMD_gpu_shader_int16,                            3010) \
	M(C, ExtDevice_, AMD_memory_overallocation_behavior,              3011) \
	M(C, ExtDevice_, AMD_mixed_attachment_samples,                    3012) \
	M(C, ExtDevice_, AMD_negative_viewport_height,                    3013) \
	M(C, ExtDevice_, AMD_pipeline_compiler_control,                   3014) \
	M(C, ExtDevice_, AMD_rasterization_order,                         3015) \
	M(C, ExtDevice_, AMD_shader_ballot,                               3016) \
	M(C, ExtDevice_, AMD_shader_core_properties,                      3017) \
	M(C, ExtDevice_, AMD_shader_core_properties2,                     3018) \
	M(C, ExtDevice_, AMD_shader_early_and_late_fragment_tests,        3019) \
	M(C, ExtDevice_, AMD_shader_explicit_vertex_parameter,            3020) \
	M(C, ExtDevice_, AMD_shader_fragment_mask,                        3021) \
	M(C, ExtDevice_, AMD_shader_image_load_store_lod,                 3022) \
	M(C, ExtDevice_, AMD_shader_info,                                 3023) \
	M(C, ExtDevice_, AMD_shader_trinary_minmax,                       3024) \
	M(C, ExtDevice_, AMD_texture_gather_bias_lod,                     3025) \
	M(C, ExtDevice_, ANDROID_external_format_resolve,                 3026) \
	M(C, ExtDevice_, ANDROID_external_memory_android_hardware_buffer, 3027) \
	M(C, ExtDevice_, ARM_data_graph,                                  3028) \
	M(C, ExtDevice_, ARM_data_graph_instruction_set_tosa,             3029) \
	M(C, ExtDevice_, ARM_data_graph_neural_accelerator_statistics,    3030) \
	M(C, ExtDevice_, ARM_data_graph_optical_flow,                     3031) \
	M(C, ExtDevice_, ARM_format_pack,                                 3032) \
	M(C, ExtDevice_, ARM_performance_counters_by_region,              3033) \
	M(C, ExtDevice_, ARM_pipeline_opacity_micromap,                   3034) \
	M(C, ExtDevice_, ARM_rasterization_order_attachment_access,       3035) \
	M(C, ExtDevice_, ARM_render_pass_striped,                         3036) \
	M(C, ExtDevice_, ARM_scheduling_controls,                         3037) \
	M(C, ExtDevice_, ARM_shader_core_builtins,                        3038) \
	M(C, ExtDevice_, ARM_shader_core_properties,                      3039) \
	M(C, ExtDevice_, ARM_shader_instrumentation,                      3040) \
	M(C, ExtDevice_, ARM_tensors,                                     3041) \
	M(C, ExtDevice_, EXT_4444_formats,                                3042) \
	M(C, ExtDevice_, EXT_astc_decode_mode,                            3043) \
	M(C, ExtDevice_, EXT_attachment_feedback_loop_dynamic_state,      3044) \
	M(C, ExtDevice_, EXT_attachment_feedback_loop_layout,             3045) \
	M(C, ExtDevice_, EXT_blend_operation_advanced,                    3046) \
	M(C, ExtDevice_, EXT_border_color_swizzle,                        3047) \
	M(C, ExtDevice_, EXT_buffer_device_address,                       3048) \
	M(C, ExtDevice_, EXT_calibrated_timestamps,                       3049) \
	M(C, ExtDevice_, EXT_color_write_enable,                          3050) \
	M(C, ExtDevice_, EXT_conditional_rendering,                       3051) \
	M(C, ExtDevice_, EXT_conservative_rasterization,                  3052) \
	M(C, ExtDevice_, EXT_custom_border_color,                         3053) \
	M(C, ExtDevice_, EXT_custom_resolve,                              3054) \
	M(C, ExtDevice_, EXT_debug_marker,                                3055) \
	M(C, ExtDevice_, EXT_depth_bias_control,                          3056) \
	M(C, ExtDevice_, EXT_depth_clamp_control,                         3057) \
	M(C, ExtDevice_, EXT_depth_clamp_zero_one,                        3058) \
	M(C, ExtDevice_, EXT_depth_clip_control,                          3059) \
	M(C, ExtDevice_, EXT_depth_clip_enable,                           3060) \
	M(C, ExtDevice_, EXT_depth_range_unrestricted,                    3061) \
	M(C, ExtDevice_, EXT_descriptor_buffer,                           3062) \
	M(C, ExtDevice_, EXT_descriptor_heap,                             3063) \
	M(C, ExtDevice_, EXT_descriptor_indexing,                         3064) \
	M(C, ExtDevice_, EXT_device_address_binding_report,               3065) \
	M(C, ExtDevice_, EXT_device_fault,                                3066) \
	M(C, ExtDevice_, EXT_device_generated_commands,                   3067) \
	M(C, ExtDevice_, EXT_device_memory_report,                        3068) \
	M(C, ExtDevice_, EXT_discard_rectangles,                          3069) \
	M(C, ExtDevice_, EXT_display_control,                             3070) \
	M(C, ExtDevice_, EXT_dynamic_rendering_unused_attachments,        3071) \
	M(C, ExtDevice_, EXT_extended_dynamic_state,                      3072) \
	M(C, ExtDevice_, EXT_extended_dynamic_state2,                     3073) \
	M(C, ExtDevice_, EXT_extended_dynamic_state3,                     3074) \
	M(C, ExtDevice_, EXT_external_memory_acquire_unmodified,          3075) \
	M(C, ExtDevice_, EXT_external_memory_dma_buf,                     3076) \
	M(C, ExtDevice_, EXT_external_memory_host,                        3077) \
	M(C, ExtDevice_, EXT_external_memory_metal,                       3078) \
	M(C, ExtDevice_, EXT_filter_cubic,                                3079) \
	M(C, ExtDevice_, EXT_fragment_density_map,                        3080) \
	M(C, ExtDevice_, EXT_fragment_density_map2,                       3081) \
	M(C, ExtDevice_, EXT_fragment_density_map_offset,                 3082) \
	M(C, ExtDevice_, EXT_fragment_shader_interlock,                   3083) \
	M(C, ExtDevice_, EXT_frame_boundary,                              3084) \
	M(C, ExtDevice_, EXT_full_screen_exclusive,                       3085) \
	M(C, ExtDevice_, EXT_global_priority,                             3086) \
	M(C, ExtDevice_, EXT_global_priority_query,                       3087) \
	M(C, ExtDevice_, EXT_graphics_pipeline_library,                   3088) \
	M(C, ExtDevice_, EXT_hdr_metadata,                                3089) \
	M(C, ExtDevice_, EXT_host_image_copy,                             3090) \
	M(C, ExtDevice_, EXT_host_query_reset,                            3091) \
	M(C, ExtDevice_, EXT_image_2d_view_of_3d,                         3092) \
	M(C, ExtDevice_, EXT_image_compression_control,                   3093) \
	M(C, ExtDevice_, EXT_image_compression_control_swapchain,         3094) \
	M(C, ExtDevice_, EXT_image_drm_format_modifier,                   3095) \
	M(C, ExtDevice_, EXT_image_robustness,                            3096) \
	M(C, ExtDevice_, EXT_image_sliced_view_of_3d,                     3097) \
	M(C, ExtDevice_, EXT_image_view_min_lod,                          3098) \
	M(C, ExtDevice_, EXT_index_type_uint8,                            3099) \
	M(C, ExtDevice_, EXT_inline_uniform_block,                        3100) \
	M(C, ExtDevice_, EXT_legacy_dithering,                            3101) \
	M(C, ExtDevice_, EXT_legacy_vertex_attributes,                    3102) \
	M(C, ExtDevice_, EXT_line_rasterization,                          3103) \
	M(C, ExtDevice_, EXT_load_store_op_none,                          3104) \
	M(C, ExtDevice_, EXT_map_memory_placed,                           3105) \
	M(C, ExtDevice_, EXT_memory_budget,                               3106) \
	M(C, ExtDevice_, EXT_memory_decompression,                        3107) \
	M(C, ExtDevice_, EXT_memory_priority,                             3108) \
	M(C, ExtDevice_, EXT_mesh_shader,                                 3109) \
	M(C, ExtDevice_, EXT_metal_objects,                               3110) \
	M(C, ExtDevice_, EXT_multi_draw,                                  3111) \
	M(C, ExtDevice_, EXT_multisampled_render_to_single_sampled,       3112) \
	M(C, ExtDevice_, EXT_mutable_descriptor_type,                     3113) \
	M(C, ExtDevice_, EXT_nested_command_buffer,                       3114) \
	M(C, ExtDevice_, EXT_non_seamless_cube_map,                       3115) \
	M(C, ExtDevice_, EXT_opacity_micromap,                            3116) \
	M(C, ExtDevice_, EXT_pageable_device_local_memory,                3117) \
	M(C, ExtDevice_, EXT_pci_bus_info,                                3118) \
	M(C, ExtDevice_, EXT_physical_device_drm,                         3119) \
	M(C, ExtDevice_, EXT_pipeline_creation_cache_control,             3120) \
	M(C, ExtDevice_, EXT_pipeline_creation_feedback,                  3121) \
	M(C, ExtDevice_, EXT_pipeline_library_group_handles,              3122) \
	M(C, ExtDevice_, EXT_pipeline_properties,                         3123) \
	M(C, ExtDevice_, EXT_pipeline_protected_access,                   3124) \
	M(C, ExtDevice_, EXT_pipeline_robustness,                         3125) \
	M(C, ExtDevice_, EXT_post_depth_coverage,                         3126) \
	M(C, ExtDevice_, EXT_present_mode_fifo_latest_ready,              3127) \
	M(C, ExtDevice_, EXT_present_timing,                              3128) \
	M(C, ExtDevice_, EXT_primitive_restart_index,                     3129) \
	M(C, ExtDevice_, EXT_primitive_topology_list_restart,             3130) \
	M(C, ExtDevice_, EXT_primitives_generated_query,                  3131) \
	M(C, ExtDevice_, EXT_private_data,                                3132) \
	M(C, ExtDevice_, EXT_provoking_vertex,                            3133) \
	M(C, ExtDevice_, EXT_queue_family_foreign,                        3134) \
	M(C, ExtDevice_, EXT_rasterization_order_attachment_access,       3135) \
	M(C, ExtDevice_, EXT_ray_tracing_invocation_reorder,              3136) \
	M(C, ExtDevice_, EXT_rgba10x6_formats,                            3137) \
	M(C, ExtDevice_, EXT_robustness2,                                 3138) \
	M(C, ExtDevice_, EXT_sample_locations,                            3139) \
	M(C, ExtDevice_, EXT_sampler_filter_minmax,                       3140) \
	M(C, ExtDevice_, EXT_scalar_block_layout,                         3141) \
	M(C, ExtDevice_, EXT_separate_stencil_usage,                      3142) \
	M(C, ExtDevice_, EXT_shader_64bit_indexing,                       3143) \
	M(C, ExtDevice_, EXT_shader_atomic_float,                         3144) \
	M(C, ExtDevice_, EXT_shader_atomic_float2,                        3145) \
	M(C, ExtDevice_, EXT_shader_demote_to_helper_invocation,          3146) \
	M(C, ExtDevice_, EXT_shader_float8,                               3147) \
	M(C, ExtDevice_, EXT_shader_image_atomic_int64,                   3148) \
	M(C, ExtDevice_, EXT_shader_long_vector,                          3149) \
	M(C, ExtDevice_, EXT_shader_module_identifier,                    3150) \
	M(C, ExtDevice_, EXT_shader_object,                               3151) \
	M(C, ExtDevice_, EXT_shader_replicated_composites,                3152) \
	M(C, ExtDevice_, EXT_shader_split_barrier,                        3153) \
	M(C, ExtDevice_, EXT_shader_stencil_export,                       3154) \
	M(C, ExtDevice_, EXT_shader_subgroup_ballot,                      3155) \
	M(C, ExtDevice_, EXT_shader_subgroup_partitioned,                 3156) \
	M(C, ExtDevice_, EXT_shader_subgroup_vote,                        3157) \
	M(C, ExtDevice_, EXT_shader_tile_image,                           3158) \
	M(C, ExtDevice_, EXT_shader_uniform_buffer_unsized_array,         3159) \
	M(C, ExtDevice_, EXT_shader_viewport_index_layer,                 3160) \
	M(C, ExtDevice_, EXT_subgroup_size_control,                       3161) \
	M(C, ExtDevice_, EXT_subpass_merge_feedback,                      3162) \
	M(C, ExtDevice_, EXT_swapchain_maintenance1,                      3163) \
	M(C, ExtDevice_, EXT_texel_buffer_alignment,                      3164) \
	M(C, ExtDevice_, EXT_texture_compression_astc_3d,                 3165) \
	M(C, ExtDevice_, EXT_texture_compression_astc_hdr,                3166) \
	M(C, ExtDevice_, EXT_tooling_info,                                3167) \
	M(C, ExtDevice_, EXT_transform_feedback,                          3168) \
	M(C, ExtDevice_, EXT_validation_cache,                            3169) \
	M(C, ExtDevice_, EXT_vertex_attribute_divisor,                    3170) \
	M(C, ExtDevice_, EXT_vertex_attribute_robustness,                 3171) \
	M(C, ExtDevice_, EXT_vertex_input_dynamic_state,                  3172) \
	M(C, ExtDevice_, EXT_ycbcr_2plane_444_formats,                    3173) \
	M(C, ExtDevice_, EXT_ycbcr_image_arrays,                          3174) \
	M(C, ExtDevice_, EXT_zero_initialize_device_memory,               3175) \
	M(C, ExtDevice_, FUCHSIA_buffer_collection,                       3176) \
	M(C, ExtDevice_, FUCHSIA_external_memory,                         3177) \
	M(C, ExtDevice_, FUCHSIA_external_semaphore,                      3178) \
	M(C, ExtDevice_, GGP_frame_token,                                 3179) \
	M(C, ExtDevice_, GOOGLE_decorate_string,                          3180) \
	M(C, ExtDevice_, GOOGLE_display_timing,                           3181) \
	M(C, ExtDevice_, GOOGLE_hlsl_functionality1,                      3182) \
	M(C, ExtDevice_, GOOGLE_user_type,                                3183) \
	M(C, ExtDevice_, HUAWEI_cluster_culling_shader,                   3184) \
	M(C, ExtDevice_, HUAWEI_hdr_vivid,                                3185) \
	M(C, ExtDevice_, HUAWEI_invocation_mask,                          3186) \
	M(C, ExtDevice_, HUAWEI_subpass_shading,                          3187) \
	M(C, ExtDevice_, IMG_filter_cubic,                                3188) \
	M(C, ExtDevice_, IMG_format_pvrtc,                                3189) \
	M(C, ExtDevice_, IMG_relaxed_line_rasterization,                  3190) \
	M(C, ExtDevice_, INTEL_performance_query,                         3191) \
	M(C, ExtDevice_, INTEL_shader_integer_functions2,                 3192) \
	M(C, ExtDevice_, KHR_16bit_storage,                               3193) \
	M(C, ExtDevice_, KHR_8bit_storage,                                3194) \
	M(C, ExtDevice_, KHR_acceleration_structure,                      3195) \
	M(C, ExtDevice_, KHR_bind_memory2,                                3196) \
	M(C, ExtDevice_, KHR_buffer_device_address,                       3197) \
	M(C, ExtDevice_, KHR_calibrated_timestamps,                       3198) \
	M(C, ExtDevice_, KHR_compute_shader_derivatives,                  3199) \
	M(C, ExtDevice_, KHR_cooperative_matrix,                          3200) \
	M(C, ExtDevice_, KHR_copy_commands2,                              3201) \
	M(C, ExtDevice_, KHR_copy_memory_indirect,                        3202) \
	M(C, ExtDevice_, KHR_create_renderpass2,                          3203) \
	M(C, ExtDevice_, KHR_dedicated_allocation,                        3204) \
	M(C, ExtDevice_, KHR_deferred_host_operations,                    3205) \
	M(C, ExtDevice_, KHR_depth_clamp_zero_one,                        3206) \
	M(C, ExtDevice_, KHR_depth_stencil_resolve,                       3207) \
	M(C, ExtDevice_, KHR_descriptor_update_template,                  3208) \
	M(C, ExtDevice_, KHR_device_address_commands,                     3209) \
	M(C, ExtDevice_, KHR_device_fault,                                3210) \
	M(C, ExtDevice_, KHR_device_group,                                3211) \
	M(C, ExtDevice_, KHR_display_swapchain,                           3212) \
	M(C, ExtDevice_, KHR_draw_indirect_count,                         3213) \
	M(C, ExtDevice_, KHR_driver_properties,                           3214) \
	M(C, ExtDevice_, KHR_dynamic_rendering,                           3215) \
	M(C, ExtDevice_, KHR_dynamic_rendering_local_read,                3216) \
	M(C, ExtDevice_, KHR_external_fence,                              3217) \
	M(C, ExtDevice_, KHR_external_fence_fd,                           3218) \
	M(C, ExtDevice_, KHR_external_fence_win32,                        3219) \
	M(C, ExtDevice_, KHR_external_memory,                             3220) \
	M(C, ExtDevice_, KHR_external_memory_fd,                          3221) \
	M(C, ExtDevice_, KHR_external_memory_win32,                       3222) \
	M(C, ExtDevice_, KHR_external_semaphore,                          3223) \
	M(C, ExtDevice_, KHR_external_semaphore_fd,                       3224) \
	M(C, ExtDevice_, KHR_external_semaphore_win32,                    3225) \
	M(C, ExtDevice_, KHR_format_feature_flags2,                       3226) \
	M(C, ExtDevice_, KHR_fragment_shader_barycentric,                 3227) \
	M(C, ExtDevice_, KHR_fragment_shading_rate,                       3228) \
	M(C, ExtDevice_, KHR_get_memory_requirements2,                    3229) \
	M(C, ExtDevice_, KHR_global_priority,                             3230) \
	M(C, ExtDevice_, KHR_image_format_list,                           3231) \
	M(C, ExtDevice_, KHR_imageless_framebuffer,                       3232) \
	M(C, ExtDevice_, KHR_incremental_present,                         3233) \
	M(C, ExtDevice_, KHR_index_type_uint8,                            3234) \
	M(C, ExtDevice_, KHR_internally_synchronized_queues,              3235) \
	M(C, ExtDevice_, KHR_line_rasterization,                          3236) \
	M(C, ExtDevice_, KHR_load_store_op_none,                          3237) \
	M(C, ExtDevice_, KHR_maintenance1,                                3238) \
	M(C, ExtDevice_, KHR_maintenance10,                               3239) \
	M(C, ExtDevice_, KHR_maintenance11,                               3240) \
	M(C, ExtDevice_, KHR_maintenance2,                                3241) \
	M(C, ExtDevice_, KHR_maintenance3,                                3242) \
	M(C, ExtDevice_, KHR_maintenance4,                                3243) \
	M(C, ExtDevice_, KHR_maintenance5,                                3244) \
	M(C, ExtDevice_, KHR_maintenance6,                                3245) \
	M(C, ExtDevice_, KHR_maintenance7,                                3246) \
	M(C, ExtDevice_, KHR_maintenance8,                                3247) \
	M(C, ExtDevice_, KHR_maintenance9,                                3248) \
	M(C, ExtDevice_, KHR_map_memory2,                                 3249) \
	M(C, ExtDevice_, KHR_multiview,                                   3250) \
	M(C, ExtDevice_, KHR_opacity_micromap,                            3251) \
	M(C, ExtDevice_, KHR_performance_query,                           3252) \
	M(C, ExtDevice_, KHR_pipeline_binary,                             3253) \
	M(C, ExtDevice_, KHR_pipeline_executable_properties,              3254) \
	M(C, ExtDevice_, KHR_pipeline_library,                            3255) \
	M(C, ExtDevice_, KHR_portability_subset,                          3256) \
	M(C, ExtDevice_, KHR_present_id,                                  3257) \
	M(C, ExtDevice_, KHR_present_id2,                                 3258) \
	M(C, ExtDevice_, KHR_present_mode_fifo_latest_ready,              3259) \
	M(C, ExtDevice_, KHR_present_wait,                                3260) \
	M(C, ExtDevice_, KHR_present_wait2,                               3261) \
	M(C, ExtDevice_, KHR_push_descriptor,                             3262) \
	M(C, ExtDevice_, KHR_ray_query,                                   3263) \
	M(C, ExtDevice_, KHR_ray_tracing_maintenance1,                    3264) \
	M(C, ExtDevice_, KHR_ray_tracing_pipeline,                        3265) \
	M(C, ExtDevice_, KHR_ray_tracing_position_fetch,                  3266) \
	M(C, ExtDevice_, KHR_relaxed_block_layout,                        3267) \
	M(C, ExtDevice_, KHR_robustness2,                                 3268) \
	M(C, ExtDevice_, KHR_sampler_mirror_clamp_to_edge,                3269) \
	M(C, ExtDevice_, KHR_sampler_ycbcr_conversion,                    3270) \
	M(C, ExtDevice_, KHR_separate_depth_stencil_layouts,              3271) \
	M(C, ExtDevice_, KHR_shader_abort,                                3272) \
	M(C, ExtDevice_, KHR_shader_atomic_int64,                         3273) \
	M(C, ExtDevice_, KHR_shader_bfloat16,                             3274) \
	M(C, ExtDevice_, KHR_shader_clock,                                3275) \
	M(C, ExtDevice_, KHR_shader_constant_data,                        3276) \
	M(C, ExtDevice_, KHR_shader_draw_parameters,                      3277) \
	M(C, ExtDevice_, KHR_shader_expect_assume,                        3278) \
	M(C, ExtDevice_, KHR_shader_float16_int8,                         3279) \
	M(C, ExtDevice_, KHR_shader_float_controls,                       3280) \
	M(C, ExtDevice_, KHR_shader_float_controls2,                      3281) \
	M(C, ExtDevice_, KHR_shader_fma,                                  3282) \
	M(C, ExtDevice_, KHR_shader_integer_dot_product,                  3283) \
	M(C, ExtDevice_, KHR_shader_maximal_reconvergence,                3284) \
	M(C, ExtDevice_, KHR_shader_non_semantic_info,                    3285) \
	M(C, ExtDevice_, KHR_shader_quad_control,                         3286) \
	M(C, ExtDevice_, KHR_shader_relaxed_extended_instruction,         3287) \
	M(C, ExtDevice_, KHR_shader_subgroup_extended_types,              3288) \
	M(C, ExtDevice_, KHR_shader_subgroup_rotate,                      3289) \
	M(C, ExtDevice_, KHR_shader_subgroup_uniform_control_flow,        3290) \
	M(C, ExtDevice_, KHR_shader_terminate_invocation,                 3291) \
	M(C, ExtDevice_, KHR_shader_untyped_pointers,                     3292) \
	M(C, ExtDevice_, KHR_shared_presentable_image,                    3293) \
	M(C, ExtDevice_, KHR_spirv_1_4,                                   3294) \
	M(C, ExtDevice_, KHR_storage_buffer_storage_class,                3295) \
	M(C, ExtDevice_, KHR_swapchain,                                   3296) \
	M(C, ExtDevice_, KHR_swapchain_maintenance1,                      3297) \
	M(C, ExtDevice_, KHR_swapchain_mutable_format,                    3298) \
	M(C, ExtDevice_, KHR_synchronization2,                            3299) \
	M(C, ExtDevice_, KHR_timeline_semaphore,                          3300) \
	M(C, ExtDevice_, KHR_unified_image_layouts,                       3301) \
	M(C, ExtDevice_, KHR_uniform_buffer_standard_layout,              3302) \
	M(C, ExtDevice_, KHR_variable_pointers,                           3303) \
	M(C, ExtDevice_, KHR_vertex_attribute_divisor,                    3304) \
	M(C, ExtDevice_, KHR_video_decode_av1,                            3305) \
	M(C, ExtDevice_, KHR_video_decode_h264,                           3306) \
	M(C, ExtDevice_, KHR_video_decode_h265,                           3307) \
	M(C, ExtDevice_, KHR_video_decode_queue,                          3308) \
	M(C, ExtDevice_, KHR_video_decode_vp9,                            3309) \
	M(C, ExtDevice_, KHR_video_encode_av1,                            3310) \
	M(C, ExtDevice_, KHR_video_encode_h264,                           3311) \
	M(C, ExtDevice_, KHR_video_encode_h265,                           3312) \
	M(C, ExtDevice_, KHR_video_encode_intra_refresh,                  3313) \
	M(C, ExtDevice_, KHR_video_encode_quantization_map,               3314) \
	M(C, ExtDevice_, KHR_video_encode_queue,                          3315) \
	M(C, ExtDevice_, KHR_video_maintenance1,                          3316) \
	M(C, ExtDevice_, KHR_video_maintenance2,                          3317) \
	M(C, ExtDevice_, KHR_video_queue,                                 3318) \
	M(C, ExtDevice_, KHR_vulkan_memory_model,                         3319) \
	M(C, ExtDevice_, KHR_win32_keyed_mutex,                           3320) \
	M(C, ExtDevice_, KHR_workgroup_memory_explicit_layout,            3321) \
	M(C, ExtDevice_, KHR_zero_initialize_workgroup_memory,            3322) \
	M(C, ExtDevice_, MESA_image_alignment_control,                    3323) \
	M(C, ExtDevice_, MSFT_layered_driver,                             3324) \
	M(C, ExtDevice_, NVX_binary_import,                               3325) \
	M(C, ExtDevice_, NVX_image_view_handle,                           3326) \
	M(C, ExtDevice_, NVX_multiview_per_view_attributes,               3327) \
	M(C, ExtDevice_, NV_acquire_winrt_display,                        3328) \
	M(C, ExtDevice_, NV_clip_space_w_scaling,                         3329) \
	M(C, ExtDevice_, NV_cluster_acceleration_structure,               3330) \
	M(C, ExtDevice_, NV_command_buffer_inheritance,                   3331) \
	M(C, ExtDevice_, NV_compute_occupancy_priority,                   3332) \
	M(C, ExtDevice_, NV_compute_shader_derivatives,                   3333) \
	M(C, ExtDevice_, NV_cooperative_matrix,                           3334) \
	M(C, ExtDevice_, NV_cooperative_matrix2,                          3335) \
	M(C, ExtDevice_, NV_cooperative_matrix_decode_vector,             3336) \
	M(C, ExtDevice_, NV_cooperative_vector,                           3337) \
	M(C, ExtDevice_, NV_copy_memory_indirect,                         3338) \
	M(C, ExtDevice_, NV_corner_sampled_image,                         3339) \
	M(C, ExtDevice_, NV_coverage_reduction_mode,                      3340) \
	M(C, ExtDevice_, NV_cuda_kernel_launch,                           3341) \
	M(C, ExtDevice_, NV_dedicated_allocation,                         3342) \
	M(C, ExtDevice_, NV_dedicated_allocation_image_aliasing,          3343) \
	M(C, ExtDevice_, NV_descriptor_pool_overallocation,               3344) \
	M(C, ExtDevice_, NV_device_diagnostic_checkpoints,                3345) \
	M(C, ExtDevice_, NV_device_diagnostics_config,                    3346) \
	M(C, ExtDevice_, NV_device_generated_commands,                    3347) \
	M(C, ExtDevice_, NV_device_generated_commands_compute,            3348) \
	M(C, ExtDevice_, NV_displacement_micromap,                        3349) \
	M(C, ExtDevice_, NV_extended_sparse_address_space,                3350) \
	M(C, ExtDevice_, NV_external_compute_queue,                       3351) \
	M(C, ExtDevice_, NV_external_memory,                              3352) \
	M(C, ExtDevice_, NV_external_memory_rdma,                         3353) \
	M(C, ExtDevice_, NV_external_memory_win32,                        3354) \
	M(C, ExtDevice_, NV_fill_rectangle,                               3355) \
	M(C, ExtDevice_, NV_fragment_coverage_to_color,                   3356) \
	M(C, ExtDevice_, NV_fragment_shader_barycentric,                  3357) \
	M(C, ExtDevice_, NV_fragment_shading_rate_enums,                  3358) \
	M(C, ExtDevice_, NV_framebuffer_mixed_samples,                    3359) \
	M(C, ExtDevice_, NV_geometry_shader_passthrough,                  3360) \
	M(C, ExtDevice_, NV_glsl_shader,                                  3361) \
	M(C, ExtDevice_, NV_inherited_viewport_scissor,                   3362) \
	M(C, ExtDevice_, NV_linear_color_attachment,                      3363) \
	M(C, ExtDevice_, NV_low_latency,                                  3364) \
	M(C, ExtDevice_, NV_low_latency2,                                 3365) \
	M(C, ExtDevice_, NV_memory_decompression,                         3366) \
	M(C, ExtDevice_, NV_mesh_shader,                                  3367) \
	M(C, ExtDevice_, NV_optical_flow,                                 3368) \
	M(C, ExtDevice_, NV_partitioned_acceleration_structure,           3369) \
	M(C, ExtDevice_, NV_per_stage_descriptor_set,                     3370) \
	M(C, ExtDevice_, NV_present_barrier,                              3371) \
	M(C, ExtDevice_, NV_present_metering,                             3372) \
	M(C, ExtDevice_, NV_push_constant_bank,                           3373) \
	M(C, ExtDevice_, NV_raw_access_chains,                            3374) \
	M(C, ExtDevice_, NV_ray_tracing,                                  3375) \
	M(C, ExtDevice_, NV_ray_tracing_invocation_reorder,               3376) \
	M(C, ExtDevice_, NV_ray_tracing_linear_swept_spheres,             3377) \
	M(C, ExtDevice_, NV_ray_tracing_motion_blur,                      3378) \
	M(C, ExtDevice_, NV_ray_tracing_validation,                       3379) \
	M(C, ExtDevice_, NV_representative_fragment_test,                 3380) \
	M(C, ExtDevice_, NV_sample_mask_override_coverage,                3381) \
	M(C, ExtDevice_, NV_scissor_exclusive,                            3382) \
	M(C, ExtDevice_, NV_shader_atomic_float16_vector,                 3383) \
	M(C, ExtDevice_, NV_shader_image_footprint,                       3384) \
	M(C, ExtDevice_, NV_shader_sm_builtins,                           3385) \
	M(C, ExtDevice_, NV_shader_subgroup_partitioned,                  3386) \
	M(C, ExtDevice_, NV_shading_rate_image,                           3387) \
	M(C, ExtDevice_, NV_viewport_array2,                              3388) \
	M(C, ExtDevice_, NV_viewport_swizzle,                             3389) \
	M(C, ExtDevice_, NV_win32_keyed_mutex,                            3390) \
	M(C, ExtDevice_, OHOS_external_memory,                            3391) \
	M(C, ExtDevice_, QCOM_cooperative_matrix_conversion,              3392) \
	M(C, ExtDevice_, QCOM_data_graph_model,                           3393) \
	M(C, ExtDevice_, QCOM_elapsed_timer_query,                        3394) \
	M(C, ExtDevice_, QCOM_filter_cubic_clamp,                         3395) \
	M(C, ExtDevice_, QCOM_filter_cubic_weights,                       3396) \
	M(C, ExtDevice_, QCOM_fragment_density_map_offset,                3397) \
	M(C, ExtDevice_, QCOM_image_processing,                           3398) \
	M(C, ExtDevice_, QCOM_image_processing2,                          3399) \
	M(C, ExtDevice_, QCOM_image_processing3,                          3400) \
	M(C, ExtDevice_, QCOM_multiview_per_view_render_areas,            3401) \
	M(C, ExtDevice_, QCOM_multiview_per_view_viewports,               3402) \
	M(C, ExtDevice_, QCOM_queue_perf_hint,                            3403) \
	M(C, ExtDevice_, QCOM_render_pass_shader_resolve,                 3404) \
	M(C, ExtDevice_, QCOM_render_pass_store_ops,                      3405) \
	M(C, ExtDevice_, QCOM_render_pass_transform,                      3406) \
	M(C, ExtDevice_, QCOM_rotated_copy_commands,                      3407) \
	M(C, ExtDevice_, QCOM_shader_multiple_wait_queues,                3408) \
	M(C, ExtDevice_, QCOM_tile_memory_heap,                           3409) \
	M(C, ExtDevice_, QCOM_tile_properties,                            3410) \
	M(C, ExtDevice_, QCOM_tile_shading,                               3411) \
	M(C, ExtDevice_, QCOM_ycbcr_degamma,                              3412) \
	M(C, ExtDevice_, QNX_external_memory_screen_buffer,               3413) \
	M(C, ExtDevice_, SEC_amigo_profiling,                             3414) \
	M(C, ExtDevice_, SEC_pipeline_cache_incremental_mode,             3415) \
	M(C, ExtDevice_, SEC_throttle_hint,                               3416) \
	M(C, ExtDevice_, VALVE_descriptor_set_host_mapping,               3417) \
	M(C, ExtDevice_, VALVE_fragment_density_map_layered,              3418) \
	M(C, ExtDevice_, VALVE_mutable_descriptor_type,                   3419) \
	M(C, ExtDevice_, VALVE_shader_mixed_float_dot_product,            3420) \
	M(C, ExtDevice_, VALVE_video_encode_rgb_conversion,               3421)

// Instance extensions
#define VK_DEVICE_ANALYTICS_KEYS_EXT_INSTANCE(M, C) \
	M(C, ExtInstance_, EXT_acquire_drm_display,             3422) \
	M(C, ExtInstance_, EXT_acquire_xlib_display,            3423) \
	M(C, ExtInstance_, EXT_debug_report,                    3424) \
	M(C, ExtInstance_, EXT_debug_utils,                     3425) \
	M(C, ExtInstance_, EXT_direct_mode_display,             3426) \
	M(C, ExtInstance_, EXT_directfb_surface,                3427) \
	M(C, ExtInstance_, EXT_display_surface_counter,         3428) \
	M(C, ExtInstance_, EXT_headless_surface,                3429) \
	M(C, ExtInstance_, EXT_layer_settings,                  3430) \
	M(C, ExtInstance_, EXT_metal_surface,                   3431) \
	M(C, ExtInstance_, EXT_surface_maintenance1,            3432) \
	M(C, ExtInstance_, EXT_swapchain_colorspace,            3433) \
	M(C, ExtInstance_, EXT_validation_features,             3434) \
	M(C, ExtInstance_, EXT_validation_flags,                3435) \
	M(C, ExtInstance_, FUCHSIA_imagepipe_surface,           3436) \
	M(C, ExtInstance_, GGP_stream_descriptor_surface,       3437) \
	M(C, ExtInstance_, GOOGLE_surfaceless_query,            3438) \
	M(C, ExtInstance_, KHR_android_surface,                 3439) \
	M(C, ExtInstance_, KHR_device_group_creation,           3440) \
	M(C, ExtInstance_, KHR_display,                         3441) \
	M(C, ExtInstance_, KHR_external_fence_capabilities,     3442) \
	M(C, ExtInstance_, KHR_external_memory_capabilities,    3443) \
	M(C, ExtInstance_, KHR_external_semaphore_capabilities, 3444) \
	M(C, ExtInstance_, KHR_get_display_properties2,         3445) \
	M(C, ExtInstance_, KHR_get_physical_device_properties2, 3446) \
	M(C, ExtInstance_, KHR_get_surface_capabilities2,       3447) \
	M(C, ExtInstance_, KHR_portability_enumeration,         3448) \
	M(C, ExtInstance_, KHR_surface,                         3449) \
	M(C, ExtInstance_, KHR_surface_maintenance1,            3450) \
	M(C, ExtInstance_, KHR_surface_protected_capabilities,  3451) \
	M(C, ExtInstance_, KHR_wayland_surface,                 3452) \
	M(C, ExtInstance_, KHR_win32_surface,                   3453) \
	M(C, ExtInstance_, KHR_xcb_surface,                     3454) \
	M(C, ExtInstance_, KHR_xlib_surface,                    3455) \
	M(C, ExtInstance_, LUNARG_direct_driver_loading,        3456) \
	M(C, ExtInstance_, MVK_ios_surface,                     3457) \
	M(C, ExtInstance_, MVK_macos_surface,                   3458) \
	M(C, ExtInstance_, NN_vi_surface,                       3459) \
	M(C, ExtInstance_, NV_display_stereo,                   3460) \
	M(C, ExtInstance_, NV_external_memory_capabilities,     3461) \
	M(C, ExtInstance_, OHOS_surface,                        3462) \
	M(C, ExtInstance_, QNX_screen_surface,                  3463) \
	M(C, ExtInstance_, SEC_ubm_surface,                     3464)

#define VK_DEVICE_ANALYTICS_KEYS_LAYERS(M, C) \
  M(C, Layer_, LAYER_KHRONOS_validation,                                   3900) \
  M(C, Layer_, LAYER_KHRONOS_profiles,                                     3901) \
  M(C, Layer_, LAYER_KHRONOS_synchronization2,                             3902) \
  M(C, Layer_, LAYER_KHRONOS_shader_object,                                3903) \
  M(C, Layer_, LAYER_KHRONOS_memory_decompression,                         3904) \
  M(C, Layer_, LAYER_KHRONOS_timeline_semaphore,                           3905) \
  M(C, Layer_, LAYER_LUNARG_api_dump,                                      3906) \
  M(C, Layer_, LAYER_LUNARG_screenshot,                                    3907) \
  M(C, Layer_, LAYER_LUNARG_monitor,                                       3908) \
  M(C, Layer_, LAYER_LUNARG_gfxreconstruct,                                3909) \
  M(C, Layer_, LAYER_LUNARG_device_simulation,                             3910) \
  M(C, Layer_, LAYER_RENDERDOC_Capture,                                    3911) \
  M(C, Layer_, LAYER_OBS_HOOK,                                             3912) \
  M(C, Layer_, LAYER_OBS_vkcapture_64,                                     3913) \
  M(C, Layer_, LAYER_MANGOHUD_overlay_x86_64,                              3914) \
  M(C, Layer_, LAYER_MANGOHUD_overlay_x86,                                 3915) \
  M(C, Layer_, LAYER_MESA_overlay,                                         3916) \
  M(C, Layer_, LAYER_MESA_device_select,                                   3917) \
  M(C, Layer_, LAYER_VALVE_steam_overlay_32,                               3918) \
  M(C, Layer_, LAYER_VALVE_steam_overlay_64,                               3919) \
  M(C, Layer_, LAYER_VALVE_steam_fossilize_32,                             3920) \
  M(C, Layer_, LAYER_VALVE_steam_fossilize_64,                             3921) \
  M(C, Layer_, LAYER_NV_optimus,                                           3922) \
  M(C, Layer_, LAYER_AMD_switchable_graphics_32,                           3925) \
  M(C, Layer_, LAYER_AMD_switchable_graphics_64,                           3926) \
  M(C, Layer_, LAYER_adreno,                                               3928) \
  M(C, Layer_, LAYER_ARM_AGA,                                              3929) \
  M(C, Layer_, LAYER_ARM_mali_perf_doc,                                    3930) \
  M(C, Layer_, LAYER_ANDROID_ndk_vulkan_validation,                        3931) \
  M(C, Layer_, LAYER_EOS_Overlay,                                          3932) \
  M(C, Layer_, LAYER_EOS_overlay_64,                                       3933)

#if PLATFORM_ANDROID
// ARM libgpuinfo, Android only
#define VK_DEVICE_ANALYTICS_KEYS_LIBGPUINFO(M, C) \
	M(C, Android_, gpu_id,               4000) \
	M(C, Android_, num_shader_cores,     4001) \
	M(C, Android_, num_l2_slices,        4002) \
	M(C, Android_, num_l2_bytes,         4003) \
	M(C, Android_, num_bus_bits,         4004) \
	M(C, Android_, num_exec_engines,     4005) \
	M(C, Android_, num_fp32_fmas_per_cy, 4006) \
	M(C, Android_, num_fp16_fmas_per_cy, 4007) \
	M(C, Android_, num_texels_per_cy,    4008) \
	M(C, Android_, num_pixels_per_cy,    4009) \
	M(C, Android_, gpu_name,             4010) \
	M(C, Android_, architecture_name,    4011)
#else
#define VK_DEVICE_ANALYTICS_KEYS_LIBGPUINFO(M, C)
#endif

#define VKA_EMIT(C, Prefix, Name, Num) \
	C(RHI_CONCAT(Prefix, Name), Num)
#define VKA_EMIT_GLOBAL(C, Prefix, Name, Field, Num) \
	VKA_EMIT(C, Prefix, Name, Num)
#define VKA_EMIT_ARR2(C, Prefix, Name, Num) \
	VKA_EMIT(C, Prefix, RHI_CONCAT(Name, _0), Num) \
	VKA_EMIT(C, Prefix, RHI_CONCAT(Name, _1), Num + 1)
#define VKA_EMIT_ARR3(C, Prefix, Name, Num) \
	VKA_EMIT(C, Prefix, RHI_CONCAT(Name, _0), Num) \
	VKA_EMIT(C, Prefix, RHI_CONCAT(Name, _1), Num + 1) \
	VKA_EMIT(C, Prefix, RHI_CONCAT(Name, _2), Num + 2)
#define VKA_EMIT_FORMAT(C, Prefix, Name, Num) \
	VKA_EMIT(C, Prefix, RHI_CONCAT(Name, _linear),  Num) \
	VKA_EMIT(C, Prefix, RHI_CONCAT(Name, _optimal), Num + 1) \
	VKA_EMIT(C, Prefix, RHI_CONCAT(Name, _buffer),  Num + 2)

#define VK_DEVICE_ANALYTICS_KEYS_ALL(C) \
	RHI_DEVICE_ANALYTICS_KEYS_GLOBALS                                          (VKA_EMIT_GLOBAL, C) \
	VK_DEVICE_ANALYTICS_KEYS_PROPS                                             (VKA_EMIT, C) \
	VK_DEVICE_ANALYTICS_KEYS_SPARSE                                            (VKA_EMIT, C) \
	VK_DEVICE_ANALYTICS_KEYS_FEATURES                                          (VKA_EMIT, C) \
	VK_DEVICE_ANALYTICS_KEYS_LIMITS                                            (VKA_EMIT, C) \
	VK_DEVICE_ANALYTICS_KEYS_LIMITS_ARR2                                       (VKA_EMIT_ARR2, C) \
	VK_DEVICE_ANALYTICS_KEYS_LIMITS_ARR3                                       (VKA_EMIT_ARR3, C) \
	VK_DEVICE_ANALYTICS_KEYS_MEM_AND_QUEUES                                    (VKA_EMIT, C) \
	VK_DEVICE_ANALYTICS_KEYS_CORE11_FEATURES                                   (VKA_EMIT, C) \
	VK_DEVICE_ANALYTICS_KEYS_CORE11_PROPS                                      (VKA_EMIT, C) \
	VK_DEVICE_ANALYTICS_KEYS_CORE12_FEATURES                                   (VKA_EMIT, C) \
	VK_DEVICE_ANALYTICS_KEYS_CORE12_PROPS                                      (VKA_EMIT, C) \
	VK_DEVICE_ANALYTICS_KEYS_CORE12_PROPS_CONFORMANCE                          (VKA_EMIT, C) \
	VK_DEVICE_ANALYTICS_KEYS_CORE13_FEATURES                                   (VKA_EMIT, C) \
	VK_DEVICE_ANALYTICS_KEYS_CORE13_PROPS                                      (VKA_EMIT, C) \
	VK_DEVICE_ANALYTICS_KEYS_CORE14_FEATURES                                   (VKA_EMIT, C) \
	VK_DEVICE_ANALYTICS_KEYS_CORE14_PROPS                                      (VKA_EMIT, C) \
	VK_DEVICE_ANALYTICS_KEYS_16_BIT_STORAGE_FEATURES                           (VKA_EMIT, C) \
	VK_DEVICE_ANALYTICS_KEYS_8_BIT_STORAGE_FEATURES                            (VKA_EMIT, C) \
	VK_DEVICE_ANALYTICS_KEYS_CUSTOM_BORDER_COLOR_FEATURES_EXT                  (VKA_EMIT, C) \
	VK_DEVICE_ANALYTICS_KEYS_DESCRIPTOR_INDEXING_FEATURES                      (VKA_EMIT, C) \
	VK_DEVICE_ANALYTICS_KEYS_FLOAT_CONTROLS_PROPERTIES                         (VKA_EMIT, C) \
	VK_DEVICE_ANALYTICS_KEYS_IMAGE2D_VIEW_OF3D_FEATURES_EXT                    (VKA_EMIT, C) \
	VK_DEVICE_ANALYTICS_KEYS_INDEX_TYPE_UINT8_FEATURES                         (VKA_EMIT, C) \
	VK_DEVICE_ANALYTICS_KEYS_LINE_RASTERIZATION_FEATURES                       (VKA_EMIT, C) \
	VK_DEVICE_ANALYTICS_KEYS_MULTIVIEW_FEATURES                                (VKA_EMIT, C) \
	VK_DEVICE_ANALYTICS_KEYS_MULTIVIEW_PROPERTIES                              (VKA_EMIT, C) \
	VK_DEVICE_ANALYTICS_KEYS_PRIMITIVE_TOPOLOGY_LIST_RESTART_FEATURES_EXT      (VKA_EMIT, C) \
	VK_DEVICE_ANALYTICS_KEYS_PRIMITIVES_GENERATED_QUERY_FEATURES_EXT           (VKA_EMIT, C) \
	VK_DEVICE_ANALYTICS_KEYS_PROTECTED_MEMORY_FEATURES                         (VKA_EMIT, C) \
	VK_DEVICE_ANALYTICS_KEYS_PROVOKING_VERTEX_FEATURES_EXT                     (VKA_EMIT, C) \
	VK_DEVICE_ANALYTICS_KEYS_RELAXED_LINE_RASTERIZATION_FEATURES_IMG           (VKA_EMIT, C) \
	VK_DEVICE_ANALYTICS_KEYS_SAMPLER_YCBCR_CONVERSION_FEATURES                 (VKA_EMIT, C) \
	VK_DEVICE_ANALYTICS_KEYS_SHADER_ATOMIC_INT64_FEATURES                      (VKA_EMIT, C) \
	VK_DEVICE_ANALYTICS_KEYS_SHADER_DRAW_PARAMETERS_FEATURES                   (VKA_EMIT, C) \
	VK_DEVICE_ANALYTICS_KEYS_SHADER_FLOAT16_INT8_FEATURES                      (VKA_EMIT, C) \
	VK_DEVICE_ANALYTICS_KEYS_SHADER_INTEGER_DOT_PRODUCT_FEATURES               (VKA_EMIT, C) \
	VK_DEVICE_ANALYTICS_KEYS_SHADER_SUBGROUP_EXTENDED_TYPES_FEATURES           (VKA_EMIT, C) \
	VK_DEVICE_ANALYTICS_KEYS_SHADER_SUBGROUP_UNIFORM_CONTROL_FLOW_FEATURES_KHR (VKA_EMIT, C) \
	VK_DEVICE_ANALYTICS_KEYS_TRANSFORM_FEEDBACK_FEATURES_EXT                   (VKA_EMIT, C) \
	VK_DEVICE_ANALYTICS_KEYS_VARIABLE_POINTERS_FEATURES                        (VKA_EMIT, C) \
	VK_DEVICE_ANALYTICS_KEYS_VERTEX_ATTRIBUTE_DIVISOR_FEATURES                 (VKA_EMIT, C) \
	VK_DEVICE_ANALYTICS_KEYS_FORMATS                                           (VKA_EMIT_FORMAT, C) \
	VK_DEVICE_ANALYTICS_KEYS_EXT_DEVICE                                        (VKA_EMIT, C) \
	VK_DEVICE_ANALYTICS_KEYS_EXT_INSTANCE                                      (VKA_EMIT, C) \
	VK_DEVICE_ANALYTICS_KEYS_LAYERS                                            (VKA_EMIT, C) \
	VK_DEVICE_ANALYTICS_KEYS_LIBGPUINFO                                        (VKA_EMIT, C)

#define VKA_ISSUE_ENUM(Name, Num) Name = (Num),
enum class EVulkanDeviceAnalyticsKey : uint32
{
	VK_DEVICE_ANALYTICS_KEYS_ALL(VKA_ISSUE_ENUM)
};
#undef VKA_ISSUE_ENUM

#if !UE_BUILD_SHIPPING
#define VKA_ISSUE_ENUM_VALUE(Name, Num) static_cast<uint32>(Num),
inline constexpr uint32 GVulkanDeviceAnalyticsKeyValues[] =
{
	VK_DEVICE_ANALYTICS_KEYS_ALL(VKA_ISSUE_ENUM_VALUE)
};
#undef VKA_ISSUE_ENUM_VALUE
#endif

#undef VKA_EMIT_GLOBAL
#undef VKA_EMIT
#undef VKA_EMIT_ARR2
#undef VKA_EMIT_ARR3
#undef VKA_EMIT_FORMAT

}
