// Copyright Epic Games, Inc. All Rights Reserved.
// Use of this file is governed by the Unreal Engine End User License Agreement in LICENSE.txt (https://www.unrealengine.com/eula), unless a custom license from Epic governs your use.

#include "VulkanRHIPrivate.h"
#include "VulkanDynamicRHI.h"
#include "VulkanDeviceAnalytics.h"
#include "Hash/Fnv.h"

#if PLATFORM_ANDROID
#include "libgpuinfo.hpp"
#endif

namespace RHI::DeviceAnalytics
{
#if !UE_BUILD_SHIPPING
static_assert(VerifyKeysAreUnique(GVulkanDeviceAnalyticsKeyValues));
#endif

using EKey = EVulkanDeviceAnalyticsKey;

template <typename TKey, typename TValue>
static void EmitVulkan(FRHIDeviceAnalytics& Out, TKey Key, const TValue& Value)
{
	if constexpr (std::is_enum_v<TValue>)
	{
		Out.Add(Key, static_cast<int32>(Value));
	}
	else if constexpr (
		std::is_same_v<TValue, VkDeviceSize> ||
		std::is_same_v<TValue, size_t>)
	{
		Out.Add(Key, static_cast<int64>(Value));
	}
	else if constexpr (std::is_same_v<TValue, float>)
	{
		Out.Add(Key, static_cast<float>(Value));
	}
	else if constexpr (
		std::is_same_v<TValue, uint8_t> ||
		std::is_same_v<TValue, int32_t> ||
		std::is_same_v<TValue, uint32_t> ||
		std::is_same_v<TValue, VkBool32> ||
		std::is_same_v<TValue, VkFlags> ||
		std::is_same_v<TValue, VkSampleMask>)
	{
		Out.Add(Key, static_cast<int32>(Value));
	}
	else if constexpr (
		std::is_same_v<TValue, const char*> || //-V501
		std::is_same_v<TValue, char[VK_MAX_PHYSICAL_DEVICE_NAME_SIZE]> ||
		std::is_same_v<TValue, char[VK_MAX_DRIVER_NAME_SIZE]> ||
		std::is_same_v<TValue, char[VK_MAX_DRIVER_INFO_SIZE]>)
	{
		Out.Add(Key, Value ? FString(StringCast<TCHAR>(Value).Get()) : FString());
	}
	else if constexpr (std::is_same_v<TValue, uint8_t[VK_UUID_SIZE]>)
	// matching "uint8_t pipelineCacheUUID[VK_UUID_SIZE];"
	{
		TStringBuilder<48> Hex;
		for (int32 i = 0; i < VK_UUID_SIZE; ++i)
		{
			Hex.Appendf(TEXT("%02x"), Value[i]);
		}
		Out.Add(Key, Hex.ToView());
	}
	else
	{
		static_assert(sizeof(TValue) == 0, "Unknown type");
	}
}

#define VKA_EMIT(Variable, Prefix, Name, Num) \
	EmitVulkan(Out, EKey::RHI_CONCAT(Prefix, Name), Variable.Name);

#define VKA_EMIT_ARR2(Variable, Prefix, Name, Num) \
	EmitVulkan(Out, EKey::RHI_CONCAT(Prefix, RHI_CONCAT(Name, _0)), Variable.Name[0]); \
	EmitVulkan(Out, EKey::RHI_CONCAT(Prefix, RHI_CONCAT(Name, _1)), Variable.Name[1]);

#define VKA_EMIT_ARR3(Variable, Prefix, Name, Num) \
	EmitVulkan(Out, EKey::RHI_CONCAT(Prefix, RHI_CONCAT(Name, _0)), Variable.Name[0]); \
	EmitVulkan(Out, EKey::RHI_CONCAT(Prefix, RHI_CONCAT(Name, _1)), Variable.Name[1]); \
	EmitVulkan(Out, EKey::RHI_CONCAT(Prefix, RHI_CONCAT(Name, _2)), Variable.Name[2]);

#define VKA_EMIT_FORMAT(PhysicalDevice, Prefix, Name, BaseNum) \
	do { \
		VkFormatProperties FP = {}; \
		VulkanRHI::vkGetPhysicalDeviceFormatProperties(PhysicalDevice, Name, &FP); \
		if (FP.linearTilingFeatures | FP.optimalTilingFeatures | FP.bufferFeatures) \
		{ \
			EmitVulkan(Out, EKey::RHI_CONCAT(Prefix, RHI_CONCAT(Name, _linear)),  FP.linearTilingFeatures); \
			EmitVulkan(Out, EKey::RHI_CONCAT(Prefix, RHI_CONCAT(Name, _optimal)), FP.optimalTilingFeatures); \
			EmitVulkan(Out, EKey::RHI_CONCAT(Prefix, RHI_CONCAT(Name, _buffer)),  FP.bufferFeatures); \
		} \
	} while (0);

#define VKA_EMIT_EXTENSION(OutKey, Prefix, Name, Num) \
	case UE::HashStringFNV1a32("VK_" #Name): \
	{ \
		OutKey = EKey::RHI_CONCAT(Prefix, Name); \
		return true; \
	}

// VkPhysicalDeviceProperties
static void DumpProperties(const VkPhysicalDeviceProperties& Properties, FRHIDeviceAnalytics& Out)
{
	VK_DEVICE_ANALYTICS_KEYS_PROPS(VKA_EMIT, Properties)
	VK_DEVICE_ANALYTICS_KEYS_SPARSE(VKA_EMIT, Properties.sparseProperties)
}

// VkPhysicalDeviceFeatures
static void DumpFeatures(VkPhysicalDevice PhysicalDevice, FRHIDeviceAnalytics& Out)
{
	VkPhysicalDeviceFeatures Features = {};
	VulkanRHI::vkGetPhysicalDeviceFeatures(PhysicalDevice, &Features);

	VK_DEVICE_ANALYTICS_KEYS_FEATURES(VKA_EMIT, Features)
}

// VkPhysicalDeviceLimits
static void DumpLimits(const VkPhysicalDeviceProperties& Properties, FRHIDeviceAnalytics& Out)
{
	VK_DEVICE_ANALYTICS_KEYS_LIMITS(VKA_EMIT, Properties.limits)
	VK_DEVICE_ANALYTICS_KEYS_LIMITS_ARR2(VKA_EMIT_ARR2, Properties.limits)
	VK_DEVICE_ANALYTICS_KEYS_LIMITS_ARR3(VKA_EMIT_ARR3, Properties.limits)
}

// helper, converts MemHeap_Size0 + index -> MemHeap_Size0, MemHeap_Size1, MemHeap_Size2, ... 
static EKey StridedMapKey(const EKey First, const uint16 Index)
{
	return static_cast<EKey>(static_cast<uint32>(First) + Index * VK_DEVICE_ANALYTICS_KEYS_MEM_AND_QUEUES_STRIDE);
}

// vkGetPhysicalDeviceMemoryProperties
static void DumpMemory(VkPhysicalDevice PhysicalDevice, FRHIDeviceAnalytics& Out)
{
	VkPhysicalDeviceMemoryProperties Properties = {};
	VulkanRHI::vkGetPhysicalDeviceMemoryProperties(PhysicalDevice, &Properties);

	EmitVulkan(Out, EKey::Mem_MemoryHeapCount, Properties.memoryHeapCount);
	EmitVulkan(Out, EKey::Mem_MemoryTypeCount, Properties.memoryTypeCount);

	for (uint32 i = 0; i < FMath::Min(Properties.memoryHeapCount, VK_DEVICE_ANALYTICS_KEYS_MEM_AND_QUEUES_COUNT); ++i)
	{
		EmitVulkan(Out, StridedMapKey(EKey::MemHeap_Size0, i), Properties.memoryHeaps[i].size);
		EmitVulkan(Out, StridedMapKey(EKey::MemHeap_Flags0, i), Properties.memoryHeaps[i].flags);
	}

	for (uint32 i = 0; i < FMath::Min(Properties.memoryTypeCount, VK_DEVICE_ANALYTICS_KEYS_MEM_AND_QUEUES_COUNT); ++i)
	{
		EmitVulkan(Out, StridedMapKey(EKey::MemType_HeapIndex0, i), Properties.memoryTypes[i].heapIndex);
		EmitVulkan(Out, StridedMapKey(EKey::MemType_PropertyFlags0, i), Properties.memoryTypes[i].propertyFlags);
	}
}

// vkGetPhysicalDeviceQueueFamilyProperties
static void DumpQueueFamilies(VkPhysicalDevice PhysicalDevice, FRHIDeviceAnalytics& Out)
{
	uint32 Count = 0;
	VulkanRHI::vkGetPhysicalDeviceQueueFamilyProperties(PhysicalDevice, &Count, nullptr);
	if (Count == 0)
	{
		return;
	}

	TArray<VkQueueFamilyProperties> Families;
	Families.SetNumUninitialized(Count);
	VulkanRHI::vkGetPhysicalDeviceQueueFamilyProperties(PhysicalDevice, &Count, Families.GetData());

	EmitVulkan(Out, EKey::QueueFamily_Count, Count);

	for (uint32 i = 0; i < FMath::Min(Count, VK_DEVICE_ANALYTICS_KEYS_MEM_AND_QUEUES_COUNT); ++i)
	{
		const VkQueueFamilyProperties& Q = Families[i];
		EmitVulkan(Out, StridedMapKey(EKey::QueueFamily_QueueFlags0, i), Q.queueFlags);
		EmitVulkan(Out, StridedMapKey(EKey::QueueFamily_QueueCount0, i), Q.queueCount);
		EmitVulkan(Out, StridedMapKey(EKey::QueueFamily_TimestampValidBits0, i), Q.timestampValidBits);
		EmitVulkan(Out, StridedMapKey(EKey::QueueFamily_MinImageTransferGranularityW0, i), Q.minImageTransferGranularity.width);
		EmitVulkan(Out, StridedMapKey(EKey::QueueFamily_MinImageTransferGranularityH0, i), Q.minImageTransferGranularity.height);
		EmitVulkan(Out, StridedMapKey(EKey::QueueFamily_MinImageTransferGranularityD0, i), Q.minImageTransferGranularity.depth);
	}
}

// helper, chains VkBaseOutStructure together
template <typename T>
static bool Chain(void**& Next, T* Struct, const bool bCondition)
{
	if (bCondition)
	{
		*Next = Struct;
		Next = &Struct->pNext;
		return true;
	}
	else
	{
		return false;
	}
}

// vkGetPhysicalDeviceFeatures2 + vkGetPhysicalDeviceProperties2
static void DumpCoreFeaturesAndProperties(VkPhysicalDevice PhysicalDevice, const VkPhysicalDeviceProperties& DeviceProperties, const TSet<uint32>& DeviceExtensions, FRHIDeviceAnalytics& Out)
{
	const uint32_t ApiVersion = DeviceProperties.apiVersion;

	[[maybe_unused]] const bool bApiAtLeast1_1 =
#if VK_VERSION_1_1
		ApiVersion >= VK_API_VERSION_1_1;
#else
		false;
#endif
	[[maybe_unused]] const bool bApiAtLeast1_2 =
#if VK_VERSION_1_2
		ApiVersion >= VK_API_VERSION_1_2;
#else
		false;
#endif
	[[maybe_unused]] const bool bApiAtLeast1_3 =
#if VK_VERSION_1_3
		ApiVersion >= VK_API_VERSION_1_3;
#else
		false;
#endif
	[[maybe_unused]] const bool bApiAtLeast1_4 =
#if VK_VERSION_1_4
		ApiVersion >= VK_API_VERSION_1_4;
#else
		false;
#endif

	auto HasExt = [&DeviceExtensions](const char* Name)
	{
		return DeviceExtensions.Contains(UE::HashStringFNV1a32(FAnsiStringView(Name)));
	};

	// features chain
	VkPhysicalDeviceFeatures2 DeviceFeatures2 = {VK_STRUCTURE_TYPE_PHYSICAL_DEVICE_FEATURES_2};
	void** Next = &DeviceFeatures2.pNext;

#if VK_VERSION_1_1
	VkPhysicalDeviceVulkan11Features DeviceVulkan11Features = {VK_STRUCTURE_TYPE_PHYSICAL_DEVICE_VULKAN_1_1_FEATURES};
	const bool bHasDeviceVulkan11Features = Chain(Next, &DeviceVulkan11Features, (bApiAtLeast1_1));
#endif

#if VK_VERSION_1_2
	VkPhysicalDeviceVulkan12Features DeviceVulkan12Features = {VK_STRUCTURE_TYPE_PHYSICAL_DEVICE_VULKAN_1_2_FEATURES};
	const bool bHasDeviceVulkan12Features = Chain(Next, &DeviceVulkan12Features, (bApiAtLeast1_2));
#endif

#if VK_VERSION_1_3
	VkPhysicalDeviceVulkan13Features DeviceVulkan13Features = {VK_STRUCTURE_TYPE_PHYSICAL_DEVICE_VULKAN_1_3_FEATURES};
	const bool bHasDeviceVulkan13Features = Chain(Next, &DeviceVulkan13Features, (bApiAtLeast1_3));
#endif

#if VK_VERSION_1_4
	VkPhysicalDeviceVulkan14Features DeviceVulkan14Features = {VK_STRUCTURE_TYPE_PHYSICAL_DEVICE_VULKAN_1_4_FEATURES};
	const bool bHasDeviceVulkan14Features = Chain(Next, &DeviceVulkan14Features, (bApiAtLeast1_4));
#endif

#if VK_KHR_16bit_storage
	VkPhysicalDevice16BitStorageFeatures Device16BitStorageFeatures = {VK_STRUCTURE_TYPE_PHYSICAL_DEVICE_16BIT_STORAGE_FEATURES};
	const bool bHas16BitStorage = Chain(Next, &Device16BitStorageFeatures, (bApiAtLeast1_1 || HasExt(VK_KHR_16BIT_STORAGE_EXTENSION_NAME)));
#endif

#if VK_KHR_8bit_storage
	VkPhysicalDevice8BitStorageFeatures Device8BitStorageFeatures = {VK_STRUCTURE_TYPE_PHYSICAL_DEVICE_8BIT_STORAGE_FEATURES};
	const bool bHas8BitStorage = Chain(Next, &Device8BitStorageFeatures, (bApiAtLeast1_2 || HasExt(VK_KHR_8BIT_STORAGE_EXTENSION_NAME)));
#endif

#if VK_EXT_custom_border_color
	VkPhysicalDeviceCustomBorderColorFeaturesEXT DeviceCustomBorderColorFeatures = {VK_STRUCTURE_TYPE_PHYSICAL_DEVICE_CUSTOM_BORDER_COLOR_FEATURES_EXT};
	const bool bHasCustomBorderColor = Chain(Next, &DeviceCustomBorderColorFeatures, HasExt(VK_EXT_CUSTOM_BORDER_COLOR_EXTENSION_NAME));
#endif

#if VK_EXT_descriptor_indexing
	VkPhysicalDeviceDescriptorIndexingFeatures DeviceDescriptorIndexingFeatures = {VK_STRUCTURE_TYPE_PHYSICAL_DEVICE_DESCRIPTOR_INDEXING_FEATURES};
	const bool bHasDescriptorIndexing = Chain(Next, &DeviceDescriptorIndexingFeatures, (bApiAtLeast1_2 || HasExt(VK_EXT_DESCRIPTOR_INDEXING_EXTENSION_NAME)));
#endif

#if VK_EXT_image_2d_view_of_3d
	VkPhysicalDeviceImage2DViewOf3DFeaturesEXT DeviceImage2DViewOf3DFeatures = {VK_STRUCTURE_TYPE_PHYSICAL_DEVICE_IMAGE_2D_VIEW_OF_3D_FEATURES_EXT};
	const bool bHasImage2DViewOf3D = Chain(Next, &DeviceImage2DViewOf3DFeatures, HasExt(VK_EXT_IMAGE_2D_VIEW_OF_3D_EXTENSION_NAME));
#endif

#if VK_KHR_index_type_uint8 || VK_EXT_index_type_uint8
	VkPhysicalDeviceIndexTypeUint8Features DeviceIndexTypeUint8Features = {VK_STRUCTURE_TYPE_PHYSICAL_DEVICE_INDEX_TYPE_UINT8_FEATURES};
	const bool bHasIndexTypeUint8 = Chain(Next, &DeviceIndexTypeUint8Features,
		(bApiAtLeast1_4
			|| HasExt(VK_KHR_INDEX_TYPE_UINT8_EXTENSION_NAME)
			|| HasExt(VK_EXT_INDEX_TYPE_UINT8_EXTENSION_NAME)));
#endif

#if VK_KHR_line_rasterization || VK_EXT_line_rasterization
	VkPhysicalDeviceLineRasterizationFeatures DeviceLineRasterizationFeatures = {VK_STRUCTURE_TYPE_PHYSICAL_DEVICE_LINE_RASTERIZATION_FEATURES};
	const bool bHasLineRasterization = Chain(Next, &DeviceLineRasterizationFeatures,
		(bApiAtLeast1_4
			|| HasExt(VK_KHR_LINE_RASTERIZATION_EXTENSION_NAME)
			|| HasExt(VK_EXT_LINE_RASTERIZATION_EXTENSION_NAME)));
#endif

#if VK_KHR_multiview
	VkPhysicalDeviceMultiviewFeatures DeviceMultiviewFeatures = {VK_STRUCTURE_TYPE_PHYSICAL_DEVICE_MULTIVIEW_FEATURES};
	const bool bHasMultiview = Chain(Next, &DeviceMultiviewFeatures, (bApiAtLeast1_1 || HasExt(VK_KHR_MULTIVIEW_EXTENSION_NAME)));
#endif

#if VK_EXT_primitive_topology_list_restart
	VkPhysicalDevicePrimitiveTopologyListRestartFeaturesEXT DevicePrimitiveTopologyListRestartFeatures = {VK_STRUCTURE_TYPE_PHYSICAL_DEVICE_PRIMITIVE_TOPOLOGY_LIST_RESTART_FEATURES_EXT};
	const bool bHasPrimitiveTopologyListRestart = Chain(Next, &DevicePrimitiveTopologyListRestartFeatures, HasExt(VK_EXT_PRIMITIVE_TOPOLOGY_LIST_RESTART_EXTENSION_NAME));
#endif

#if VK_EXT_primitives_generated_query
	VkPhysicalDevicePrimitivesGeneratedQueryFeaturesEXT DevicePrimitivesGeneratedQueryFeatures = {VK_STRUCTURE_TYPE_PHYSICAL_DEVICE_PRIMITIVES_GENERATED_QUERY_FEATURES_EXT};
	const bool bHasPrimitivesGeneratedQuery = Chain(Next, &DevicePrimitivesGeneratedQueryFeatures, HasExt(VK_EXT_PRIMITIVES_GENERATED_QUERY_EXTENSION_NAME));
#endif

	// Pure core 1.1 — no extension form ever existed for this Features struct.
	VkPhysicalDeviceProtectedMemoryFeatures DeviceProtectedMemoryFeatures = {VK_STRUCTURE_TYPE_PHYSICAL_DEVICE_PROTECTED_MEMORY_FEATURES};
	const bool bHasProtectedMemory = Chain(Next, &DeviceProtectedMemoryFeatures, (bApiAtLeast1_1));

#if VK_EXT_provoking_vertex
	VkPhysicalDeviceProvokingVertexFeaturesEXT DeviceProvokingVertexFeatures = {VK_STRUCTURE_TYPE_PHYSICAL_DEVICE_PROVOKING_VERTEX_FEATURES_EXT};
	const bool bHasProvokingVertex = Chain(Next, &DeviceProvokingVertexFeatures, HasExt(VK_EXT_PROVOKING_VERTEX_EXTENSION_NAME));
#endif

#if VK_IMG_relaxed_line_rasterization
	VkPhysicalDeviceRelaxedLineRasterizationFeaturesIMG DeviceRelaxedLineRasterizationFeatures = {VK_STRUCTURE_TYPE_PHYSICAL_DEVICE_RELAXED_LINE_RASTERIZATION_FEATURES_IMG};
	const bool bHasRelaxedLineRasterization = Chain(Next, &DeviceRelaxedLineRasterizationFeatures, HasExt(VK_IMG_RELAXED_LINE_RASTERIZATION_EXTENSION_NAME));
#endif

#if VK_KHR_sampler_ycbcr_conversion
	VkPhysicalDeviceSamplerYcbcrConversionFeatures DeviceSamplerYcbcrConversionFeatures = {VK_STRUCTURE_TYPE_PHYSICAL_DEVICE_SAMPLER_YCBCR_CONVERSION_FEATURES};
	const bool bHasSamplerYcbcrConversion = Chain(Next, &DeviceSamplerYcbcrConversionFeatures, (bApiAtLeast1_1 || HasExt(VK_KHR_SAMPLER_YCBCR_CONVERSION_EXTENSION_NAME)));
#endif

#if VK_KHR_shader_atomic_int64
	VkPhysicalDeviceShaderAtomicInt64Features DeviceShaderAtomicInt64Features = {VK_STRUCTURE_TYPE_PHYSICAL_DEVICE_SHADER_ATOMIC_INT64_FEATURES};
	const bool bHasShaderAtomicInt64 = Chain(Next, &DeviceShaderAtomicInt64Features, (bApiAtLeast1_2 || HasExt(VK_KHR_SHADER_ATOMIC_INT64_EXTENSION_NAME)));
#endif

	// Pure core 1.1 — VK_KHR_shader_draw_parameters predates the Features struct and only
	// advertises a SPIR-V capability, so there's no legacy struct form to gate on.
	VkPhysicalDeviceShaderDrawParametersFeatures DeviceShaderDrawParametersFeatures = {VK_STRUCTURE_TYPE_PHYSICAL_DEVICE_SHADER_DRAW_PARAMETERS_FEATURES};
	const bool bHasShaderDrawParameters = Chain(Next, &DeviceShaderDrawParametersFeatures, (bApiAtLeast1_1));

#if VK_KHR_shader_float16_int8
	VkPhysicalDeviceShaderFloat16Int8Features DeviceShaderFloat16Int8Features = {VK_STRUCTURE_TYPE_PHYSICAL_DEVICE_SHADER_FLOAT16_INT8_FEATURES};
	const bool bHasShaderFloat16Int8 = Chain(Next, &DeviceShaderFloat16Int8Features, (bApiAtLeast1_2 || HasExt(VK_KHR_SHADER_FLOAT16_INT8_EXTENSION_NAME)));
#endif

#if VK_KHR_shader_integer_dot_product
	VkPhysicalDeviceShaderIntegerDotProductFeatures DeviceShaderIntegerDotProductFeatures = {VK_STRUCTURE_TYPE_PHYSICAL_DEVICE_SHADER_INTEGER_DOT_PRODUCT_FEATURES};
	const bool bHasShaderIntegerDotProduct = Chain(Next, &DeviceShaderIntegerDotProductFeatures, (bApiAtLeast1_3 || HasExt(VK_KHR_SHADER_INTEGER_DOT_PRODUCT_EXTENSION_NAME)));
#endif

#if VK_KHR_shader_subgroup_extended_types
	VkPhysicalDeviceShaderSubgroupExtendedTypesFeatures DeviceShaderSubgroupExtendedTypesFeatures = {VK_STRUCTURE_TYPE_PHYSICAL_DEVICE_SHADER_SUBGROUP_EXTENDED_TYPES_FEATURES};
	const bool bHasShaderSubgroupExtendedTypes = Chain(Next, &DeviceShaderSubgroupExtendedTypesFeatures, (bApiAtLeast1_2 || HasExt(VK_KHR_SHADER_SUBGROUP_EXTENDED_TYPES_EXTENSION_NAME)));
#endif

#if VK_KHR_shader_subgroup_uniform_control_flow
	VkPhysicalDeviceShaderSubgroupUniformControlFlowFeaturesKHR DeviceShaderSubgroupUniformControlFlowFeatures = {VK_STRUCTURE_TYPE_PHYSICAL_DEVICE_SHADER_SUBGROUP_UNIFORM_CONTROL_FLOW_FEATURES_KHR};
	const bool bHasShaderSubgroupUniformControlFlow = Chain(Next, &DeviceShaderSubgroupUniformControlFlowFeatures, HasExt(VK_KHR_SHADER_SUBGROUP_UNIFORM_CONTROL_FLOW_EXTENSION_NAME));
#endif

#if VK_EXT_transform_feedback
	VkPhysicalDeviceTransformFeedbackFeaturesEXT DeviceTransformFeedbackFeatures = {VK_STRUCTURE_TYPE_PHYSICAL_DEVICE_TRANSFORM_FEEDBACK_FEATURES_EXT};
	const bool bHasTransformFeedback = Chain(Next, &DeviceTransformFeedbackFeatures, HasExt(VK_EXT_TRANSFORM_FEEDBACK_EXTENSION_NAME));
#endif

#if VK_KHR_variable_pointers
	VkPhysicalDeviceVariablePointersFeatures DeviceVariablePointersFeatures = {VK_STRUCTURE_TYPE_PHYSICAL_DEVICE_VARIABLE_POINTERS_FEATURES};
	const bool bHasVariablePointers = Chain(Next, &DeviceVariablePointersFeatures, (bApiAtLeast1_1 || HasExt(VK_KHR_VARIABLE_POINTERS_EXTENSION_NAME)));
#endif

#if VK_KHR_vertex_attribute_divisor || VK_EXT_vertex_attribute_divisor
	VkPhysicalDeviceVertexAttributeDivisorFeatures DeviceVertexAttributeDivisorFeatures = {VK_STRUCTURE_TYPE_PHYSICAL_DEVICE_VERTEX_ATTRIBUTE_DIVISOR_FEATURES};
	const bool bHasVertexAttributeDivisor = Chain(Next, &DeviceVertexAttributeDivisorFeatures,
		(bApiAtLeast1_4
			|| HasExt(VK_KHR_VERTEX_ATTRIBUTE_DIVISOR_EXTENSION_NAME)
			|| HasExt(VK_EXT_VERTEX_ATTRIBUTE_DIVISOR_EXTENSION_NAME)));
#endif

	// ---- Properties chain --------------------------------------------------------------
	VkPhysicalDeviceProperties2 DeviceProperties2 = {VK_STRUCTURE_TYPE_PHYSICAL_DEVICE_PROPERTIES_2};
	Next = &DeviceProperties2.pNext;

#if VK_VERSION_1_1
	VkPhysicalDeviceVulkan11Properties DeviceVulkan11Properties = {VK_STRUCTURE_TYPE_PHYSICAL_DEVICE_VULKAN_1_1_PROPERTIES};
	const bool bHasDeviceVulkan11Properties = Chain(Next, &DeviceVulkan11Properties, (bApiAtLeast1_1));
#endif

#if VK_VERSION_1_2
	VkPhysicalDeviceVulkan12Properties DeviceVulkan12Properties = {VK_STRUCTURE_TYPE_PHYSICAL_DEVICE_VULKAN_1_2_PROPERTIES};
	const bool bHasDeviceVulkan12Properties = Chain(Next, &DeviceVulkan12Properties, (bApiAtLeast1_2));
#endif

#if VK_VERSION_1_3
	VkPhysicalDeviceVulkan13Properties DeviceVulkan13Properties = {VK_STRUCTURE_TYPE_PHYSICAL_DEVICE_VULKAN_1_3_PROPERTIES};
	const bool bHasDeviceVulkan13Properties = Chain(Next, &DeviceVulkan13Properties, (bApiAtLeast1_3));
#endif

#if VK_VERSION_1_4
	VkPhysicalDeviceVulkan14Properties DeviceVulkan14Properties = {VK_STRUCTURE_TYPE_PHYSICAL_DEVICE_VULKAN_1_4_PROPERTIES};
	const bool bHasDeviceVulkan14Properties = Chain(Next, &DeviceVulkan14Properties, (bApiAtLeast1_4));
#endif

#if VK_KHR_shader_float_controls
	VkPhysicalDeviceFloatControlsProperties DeviceFloatControlsProperties = {VK_STRUCTURE_TYPE_PHYSICAL_DEVICE_FLOAT_CONTROLS_PROPERTIES};
	const bool bHasFloatControls = Chain(Next, &DeviceFloatControlsProperties, (bApiAtLeast1_2 || HasExt(VK_KHR_SHADER_FLOAT_CONTROLS_EXTENSION_NAME)));
#endif

#if VK_KHR_multiview
	VkPhysicalDeviceMultiviewProperties DeviceMultiviewProperties = {VK_STRUCTURE_TYPE_PHYSICAL_DEVICE_MULTIVIEW_PROPERTIES};
	const bool bHasMultiviewProperties = Chain(Next, &DeviceMultiviewProperties, (bApiAtLeast1_1 || HasExt(VK_KHR_MULTIVIEW_EXTENSION_NAME)));
#endif

	VulkanRHI::vkGetPhysicalDeviceFeatures2(PhysicalDevice, &DeviceFeatures2);
	VulkanRHI::vkGetPhysicalDeviceProperties2(PhysicalDevice, &DeviceProperties2);

#if VK_VERSION_1_1
	if (bHasDeviceVulkan11Features)
	{
		VK_DEVICE_ANALYTICS_KEYS_CORE11_FEATURES(VKA_EMIT, DeviceVulkan11Features)
	}

	if (bHasDeviceVulkan11Properties)
	{
		VK_DEVICE_ANALYTICS_KEYS_CORE11_PROPS(VKA_EMIT, DeviceVulkan11Properties)
	}
#endif

#if VK_VERSION_1_2
	if (bHasDeviceVulkan12Features)
	{
		VK_DEVICE_ANALYTICS_KEYS_CORE12_FEATURES(VKA_EMIT, DeviceVulkan12Features)
	}

	if (bHasDeviceVulkan12Properties)
	{
		VK_DEVICE_ANALYTICS_KEYS_CORE12_PROPS(VKA_EMIT, DeviceVulkan12Properties)
		VK_DEVICE_ANALYTICS_KEYS_CORE12_PROPS_CONFORMANCE(VKA_EMIT, DeviceVulkan12Properties.conformanceVersion)
	}
#endif

#if VK_VERSION_1_3
	if (bHasDeviceVulkan13Features)
	{
		VK_DEVICE_ANALYTICS_KEYS_CORE13_FEATURES(VKA_EMIT, DeviceVulkan13Features)
	}

	if (bHasDeviceVulkan13Properties)
	{
		VK_DEVICE_ANALYTICS_KEYS_CORE13_PROPS(VKA_EMIT, DeviceVulkan13Properties)
	}
#endif

#if VK_VERSION_1_4
	if (bHasDeviceVulkan14Features)
	{
		VK_DEVICE_ANALYTICS_KEYS_CORE14_FEATURES(VKA_EMIT, DeviceVulkan14Features)
	}

	if (bHasDeviceVulkan14Properties)
	{
		VK_DEVICE_ANALYTICS_KEYS_CORE14_PROPS(VKA_EMIT, DeviceVulkan14Properties)
	}
#endif

#if VK_KHR_16bit_storage
	if (bHas16BitStorage)
	{
		VK_DEVICE_ANALYTICS_KEYS_16_BIT_STORAGE_FEATURES(VKA_EMIT, Device16BitStorageFeatures)
	}
#endif
#if VK_KHR_8bit_storage
	if (bHas8BitStorage)
	{
		VK_DEVICE_ANALYTICS_KEYS_8_BIT_STORAGE_FEATURES(VKA_EMIT, Device8BitStorageFeatures)
	}
#endif
#if VK_EXT_custom_border_color
	if (bHasCustomBorderColor)
	{
		VK_DEVICE_ANALYTICS_KEYS_CUSTOM_BORDER_COLOR_FEATURES_EXT(VKA_EMIT, DeviceCustomBorderColorFeatures)
	}
#endif
#if VK_EXT_descriptor_indexing
	if (bHasDescriptorIndexing)
	{
		VK_DEVICE_ANALYTICS_KEYS_DESCRIPTOR_INDEXING_FEATURES(VKA_EMIT, DeviceDescriptorIndexingFeatures)
	}
#endif
#if VK_KHR_shader_float_controls
	if (bHasFloatControls)
	{
		VK_DEVICE_ANALYTICS_KEYS_FLOAT_CONTROLS_PROPERTIES(VKA_EMIT, DeviceFloatControlsProperties)
	}
#endif
#if VK_EXT_image_2d_view_of_3d
	if (bHasImage2DViewOf3D)
	{
		VK_DEVICE_ANALYTICS_KEYS_IMAGE2D_VIEW_OF3D_FEATURES_EXT(VKA_EMIT, DeviceImage2DViewOf3DFeatures)
	}
#endif
#if VK_KHR_index_type_uint8 || VK_EXT_index_type_uint8
	if (bHasIndexTypeUint8)
	{
		VK_DEVICE_ANALYTICS_KEYS_INDEX_TYPE_UINT8_FEATURES(VKA_EMIT, DeviceIndexTypeUint8Features)
	}
#endif
#if VK_KHR_line_rasterization || VK_EXT_line_rasterization
	if (bHasLineRasterization)
	{
		VK_DEVICE_ANALYTICS_KEYS_LINE_RASTERIZATION_FEATURES(VKA_EMIT, DeviceLineRasterizationFeatures)
	}
#endif
#if VK_KHR_multiview
	if (bHasMultiview)
	{
		VK_DEVICE_ANALYTICS_KEYS_MULTIVIEW_FEATURES(VKA_EMIT, DeviceMultiviewFeatures)
	}
	if (bHasMultiviewProperties)
	{
		VK_DEVICE_ANALYTICS_KEYS_MULTIVIEW_PROPERTIES(VKA_EMIT, DeviceMultiviewProperties)
	}
#endif
#if VK_EXT_primitive_topology_list_restart
	if (bHasPrimitiveTopologyListRestart)
	{
		VK_DEVICE_ANALYTICS_KEYS_PRIMITIVE_TOPOLOGY_LIST_RESTART_FEATURES_EXT(VKA_EMIT, DevicePrimitiveTopologyListRestartFeatures)
	}
#endif
#if VK_EXT_primitives_generated_query
	if (bHasPrimitivesGeneratedQuery)
	{
		VK_DEVICE_ANALYTICS_KEYS_PRIMITIVES_GENERATED_QUERY_FEATURES_EXT(VKA_EMIT, DevicePrimitivesGeneratedQueryFeatures)
	}
#endif
	if (bHasProtectedMemory)
	{
		VK_DEVICE_ANALYTICS_KEYS_PROTECTED_MEMORY_FEATURES(VKA_EMIT, DeviceProtectedMemoryFeatures)
	}
#if VK_EXT_provoking_vertex
	if (bHasProvokingVertex)
	{
		VK_DEVICE_ANALYTICS_KEYS_PROVOKING_VERTEX_FEATURES_EXT(VKA_EMIT, DeviceProvokingVertexFeatures)
	}
#endif
#if VK_IMG_relaxed_line_rasterization
	if (bHasRelaxedLineRasterization)
	{
		VK_DEVICE_ANALYTICS_KEYS_RELAXED_LINE_RASTERIZATION_FEATURES_IMG(VKA_EMIT, DeviceRelaxedLineRasterizationFeatures)
	}
#endif
#if VK_KHR_sampler_ycbcr_conversion
	if (bHasSamplerYcbcrConversion)
	{
		VK_DEVICE_ANALYTICS_KEYS_SAMPLER_YCBCR_CONVERSION_FEATURES(VKA_EMIT, DeviceSamplerYcbcrConversionFeatures)
	}
#endif
#if VK_KHR_shader_atomic_int64
	if (bHasShaderAtomicInt64)
	{
		VK_DEVICE_ANALYTICS_KEYS_SHADER_ATOMIC_INT64_FEATURES(VKA_EMIT, DeviceShaderAtomicInt64Features)
	}
#endif
	if (bHasShaderDrawParameters)
	{
		VK_DEVICE_ANALYTICS_KEYS_SHADER_DRAW_PARAMETERS_FEATURES(VKA_EMIT, DeviceShaderDrawParametersFeatures)
	}
#if VK_KHR_shader_float16_int8
	if (bHasShaderFloat16Int8)
	{
		VK_DEVICE_ANALYTICS_KEYS_SHADER_FLOAT16_INT8_FEATURES(VKA_EMIT, DeviceShaderFloat16Int8Features)
	}
#endif
#if VK_KHR_shader_integer_dot_product
	if (bHasShaderIntegerDotProduct)
	{
		VK_DEVICE_ANALYTICS_KEYS_SHADER_INTEGER_DOT_PRODUCT_FEATURES(VKA_EMIT, DeviceShaderIntegerDotProductFeatures)
	}
#endif
#if VK_KHR_shader_subgroup_extended_types
	if (bHasShaderSubgroupExtendedTypes)
	{
		VK_DEVICE_ANALYTICS_KEYS_SHADER_SUBGROUP_EXTENDED_TYPES_FEATURES(VKA_EMIT, DeviceShaderSubgroupExtendedTypesFeatures)
	}
#endif
#if VK_KHR_shader_subgroup_uniform_control_flow
	if (bHasShaderSubgroupUniformControlFlow)
	{
		VK_DEVICE_ANALYTICS_KEYS_SHADER_SUBGROUP_UNIFORM_CONTROL_FLOW_FEATURES_KHR(VKA_EMIT, DeviceShaderSubgroupUniformControlFlowFeatures)
	}
#endif
#if VK_EXT_transform_feedback
	if (bHasTransformFeedback)
	{
		VK_DEVICE_ANALYTICS_KEYS_TRANSFORM_FEEDBACK_FEATURES_EXT(VKA_EMIT, DeviceTransformFeedbackFeatures)
	}
#endif
#if VK_KHR_variable_pointers
	if (bHasVariablePointers)
	{
		VK_DEVICE_ANALYTICS_KEYS_VARIABLE_POINTERS_FEATURES(VKA_EMIT, DeviceVariablePointersFeatures)
	}
#endif
#if VK_KHR_vertex_attribute_divisor || VK_EXT_vertex_attribute_divisor
	if (bHasVertexAttributeDivisor)
	{
		VK_DEVICE_ANALYTICS_KEYS_VERTEX_ATTRIBUTE_DIVISOR_FEATURES(VKA_EMIT, DeviceVertexAttributeDivisorFeatures)
	}
#endif
}

// vkGetPhysicalDeviceFormatProperties
static void DumpFormats(VkPhysicalDevice PhysicalDevice, FRHIDeviceAnalytics& Out)
{
	VK_DEVICE_ANALYTICS_KEYS_FORMATS(VKA_EMIT_FORMAT, PhysicalDevice)
}

// separate functions to save up on codegen
static bool MapKnownDeviceExtension(const uint32 ExtensionNameHash, EKey& OutKey)
{
	switch (ExtensionNameHash)
	{
	VK_DEVICE_ANALYTICS_KEYS_EXT_DEVICE(VKA_EMIT_EXTENSION, OutKey)
	default: return false;
	}
}

static bool MapKnownInstanceExtension(const uint32 ExtensionNameHash, EKey& OutKey)
{
	switch (ExtensionNameHash)
	{
	VK_DEVICE_ANALYTICS_KEYS_EXT_INSTANCE(VKA_EMIT_EXTENSION, OutKey)
	default: return false;
	}
}

static bool MapKnownLayer(const uint32 ExtensionNameHash, EKey& OutKey)
{
	switch (ExtensionNameHash)
	{
		VK_DEVICE_ANALYTICS_KEYS_LAYERS(VKA_EMIT_EXTENSION, OutKey)
		default: return false;
	}
}

static void DumpExtensionsAndLayers(FVulkanDynamicRHI const& RHI, VkPhysicalDevice PhysicalDevice, FRHIDeviceAnalytics& Out, TSet<uint32>& OutDeviceExtensions)
{
	const TArray<VkExtensionProperties> DeviceExts = RHI.RHIGetAllDeviceExtensions(PhysicalDevice);
	Out.Pairs.Reserve(Out.Pairs.Num() + DeviceExts.Num());

	for (const VkExtensionProperties& Prop : DeviceExts)
	{
		const uint32 ExtensionNameHash = UE::HashStringFNV1a32(FAnsiStringView(Prop.extensionName));
		OutDeviceExtensions.Add(ExtensionNameHash); // always report it even if it doesn't match list of VK_DEVICE_ANALYTICS_KEYS_EXT_DEVICE

		EKey Key;
		if (MapKnownDeviceExtension(ExtensionNameHash, Key))
		{
			Out.Add(Key, static_cast<int32>(Prop.specVersion));
		}
		else
		{
			TStringBuilder<128> KeyStr;
			KeyStr << TEXT("ext.device.") << StringCast<TCHAR>(Prop.extensionName).Get();
			Out.Add(KeyStr.ToView(), static_cast<int32>(Prop.specVersion));
		}
	}

	const TArray<VkExtensionProperties> InstanceExts = RHI.RHIGetAllInstanceExtensions();
	Out.Pairs.Reserve(Out.Pairs.Num() + InstanceExts.Num());
	for (const VkExtensionProperties& Prop : InstanceExts)
	{
		const uint32 ExtensionNameHash = UE::HashStringFNV1a32(FAnsiStringView(Prop.extensionName));

		EKey Key;
		if (MapKnownInstanceExtension(ExtensionNameHash, Key))
		{
			Out.Add(Key, static_cast<int32>(Prop.specVersion));
		}
		else
		{
			TStringBuilder<128> KeyStr;
			KeyStr << TEXT("ext.instance.") << StringCast<TCHAR>(Prop.extensionName).Get();
			Out.Add(KeyStr.ToView(), static_cast<int32>(Prop.specVersion));
		}
	}

	// vkEnumerateDeviceLayerProperties is deprecated and should match all instance layers

	uint32 InstanceLayerCount = 0;
	if (VulkanRHI::vkEnumerateInstanceLayerProperties(&InstanceLayerCount, nullptr) == VK_SUCCESS && InstanceLayerCount > 0)
	{
		TArray<VkLayerProperties> InstanceLayers;
		InstanceLayers.SetNumUninitialized(InstanceLayerCount);
		if (VulkanRHI::vkEnumerateInstanceLayerProperties(&InstanceLayerCount, InstanceLayers.GetData()) == VK_SUCCESS)
		{
			for (const VkLayerProperties& Layer : InstanceLayers)
			{
				const uint32 LayerNameHash = UE::HashStringFNV1a32(FAnsiStringView(Layer.layerName));

				EKey Key;
				if (MapKnownLayer(LayerNameHash, Key))
				{
					Out.Add(Key, static_cast<int32>(Layer.implementationVersion));
				}
				else
				{
					TStringBuilder<128> KeyStr;
					KeyStr << TEXT("layer.") << StringCast<TCHAR>(Layer.layerName).Get();
					Out.Add(KeyStr.ToView(), static_cast<int32>(Layer.implementationVersion));
				}
			}
		}
	}
}

#if PLATFORM_ANDROID
// ARM libGPUInfo (Android only)
static void DumpArmGpuInfo(FRHIDeviceAnalytics& Out)
{
	std::unique_ptr<libgpuinfo::instance> Instance = libgpuinfo::instance::create();
	if (!Instance)
	{
		return;
	}

	const libgpuinfo::gpuinfo& Info = Instance->get_info(); // TODO update libgpuinfo! We have an old version
	VK_DEVICE_ANALYTICS_KEYS_LIBGPUINFO(VKA_EMIT, Info)
}
#endif

#undef VKA_EMIT
#undef VKA_EMIT_ARR2
#undef VKA_EMIT_ARR3
#undef VKA_EMIT_FORMAT
#undef VKA_EMIT_EXTENSION

static void BuildAll(FVulkanDynamicRHI const& RHI, FRHIDeviceAnalytics& Out)
{
	const VkPhysicalDevice PhysicalDevice = RHI.RHIGetVkPhysicalDevice();
	if (PhysicalDevice == VK_NULL_HANDLE)
	{
		return;
	}

	TSet<uint32> DeviceExtensions;

	Out.SchemaVersion = GetRHIDeviceAnalyticsCombinedSchemaVersion(RHIDeviceAnalyticsBaseSchemaVersion, RHIDeviceAnalyticsVulkanSchemaVersion);

	VkPhysicalDeviceProperties DeviceProperties = {};
	VulkanRHI::vkGetPhysicalDeviceProperties(PhysicalDevice, &DeviceProperties);

	DumpGlobals(Out);
	DumpExtensionsAndLayers(RHI, PhysicalDevice, Out, DeviceExtensions);
	DumpProperties(DeviceProperties, Out);
	DumpFeatures(PhysicalDevice, Out);
	DumpLimits(DeviceProperties, Out);
	DumpMemory(PhysicalDevice, Out);
	DumpQueueFamilies(PhysicalDevice, Out);
	DumpCoreFeaturesAndProperties(PhysicalDevice, DeviceProperties, DeviceExtensions, Out);
	DumpFormats(PhysicalDevice, Out);
#if PLATFORM_ANDROID
	DumpArmGpuInfo(Out);
#endif
}
}

void FVulkanDynamicRHI::RHIGetDeviceAnalytics(FRHIDeviceAnalytics& OutDeviceAnalytics) const
{
	RHI::DeviceAnalytics::BuildAll(*this, OutDeviceAnalytics);
}
