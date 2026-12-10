// Copyright Epic Games, Inc. All Rights Reserved.
// Use of this file is governed by the Unreal Engine End User License Agreement in LICENSE.txt (https://www.unrealengine.com/eula), unless a custom license from Epic governs your use.

#pragma once

#include "CoreMinimal.h"
#include "RewindDebugger/UAFTrace.h"
#include "StructUtils/StructView.h"
#include "Templates/EnableIf.h"
#include "Templates/IsEnum.h"
#include "Templates/IsIntegral.h"
#include "UObject/UObjectGlobals.h"
#include "RewindDebugger/UAFTrace.h"
#include <type_traits>

#define UE_API UAFANIMNODE_API

#if UAF_TRACE_ENABLED

class UEnum;
struct FUAFAssetInstance;

namespace UE::UAF
{
	class FUAFAnimNode;
	class FUAFAnimGraphUpdateContext;
	struct FUAFAnimOp;

	UE_API void TraceAnimOps(FUAFAnimGraphUpdateContext& Context, const TArray<FUAFAnimOp*>& AnimOps);
	UE_API void TraceAnimNode(FUAFAnimGraphUpdateContext& Context, FUAFAnimNode* Node);
	
	UE_API void TraceAssetInfo(FUAFAnimGraphUpdateContext& Context, uint64 InstanceId, const UObject* Asset, float Weight, FName PropertyName);

	// POD types (we could add smaller int and float types, but the overhead is enough that it likely doesn't make any difference)
	UE_API void TraceAnimValue(const FUAFAnimDebugContext& DebugContext, uint64 DebugInstanceId, FName PropertyName, bool Value);
	UE_API void TraceAnimValue(const FUAFAnimDebugContext& DebugContext, uint64 DebugInstanceId, FName PropertyName, double Value);
	UE_API void TraceAnimValue(const FUAFAnimDebugContext& DebugContext, uint64 DebugInstanceId, FName PropertyName, int64 Value);
	
	// Complex types
	UE_API void TraceAnimValue(const FUAFAnimDebugContext& DebugContext, uint64 DebugInstanceId, FName PropertyName, const UObject* Value);
	UE_API void TraceAnimValue(const FUAFAnimDebugContext& DebugContext, uint64 DebugInstanceId, FName PropertyName, FConstStructView Value);
	UE_API void TraceAnimValue(const FUAFAnimDebugContext& DebugContext, uint64 DebugInstanceId, FName PropertyName, FName Value);
	UE_API void TraceAnimValue(const FUAFAnimDebugContext& DebugContext, uint64 DebugInstanceId, FName PropertyName, const FString& Value);

	// Enums
	UE_API void TraceAnimValue(const FUAFAnimDebugContext& DebugContext, uint64 DebugInstanceId, FName PropertyName, const UEnum* EnumType, int64 EnumValue);
	
	// Convenience overload so any UENUM types can be traced without passing in the UEnum as a param
	template <typename ValueType, typename = typename TEnableIf<(TIsEnum<ValueType>::Value || TIsIntegral<ValueType>::Value) && !std::is_same_v<ValueType, bool>>::Type>
	void TraceAnimValue(const FUAFAnimDebugContext& DebugContext, uint64 DebugInstanceId, FName PropertyName, ValueType Value)
	{
		if constexpr (TIsEnum<ValueType>::Value)
		{
			TraceAnimValue(DebugContext, DebugInstanceId, PropertyName, StaticEnum<ValueType>(), static_cast<int64>(Value));
		}
		else
		{
			TraceAnimValue(DebugContext, DebugInstanceId, PropertyName, static_cast<int64>(Value));
		}
	}
}

#define UAF_TRACE_ANIMOPS(UpdateContext, AnimOps) UE::UAF::TraceAnimOps(UpdateContext, AnimOps);
#define UAF_TRACE_ANIMNODE(UpdateContext, Node) UE::UAF::TraceAnimNode(UpdateContext, Node);
#define UAF_TRACE_ANIM_VALUE(DebugContext, DebugInstanceId, Name, Value) UE::UAF::TraceAnimValue(DebugContext, DebugInstanceId, Name, Value);
#define UAF_TRACE_ASSETINFO(UpdateContext, DebugInstanceId, Asset, Weight, PropertyName) UE::UAF::TraceAssetInfo(UpdateContext, DebugInstanceId, Asset, Weight, PropertyName);

#else

#define UAF_TRACE_ANIMOPS(Context, AnimOps)
#define UAF_TRACE_ANIMNODE(UpdateContext, Node)
#define UAF_TRACE_ANIM_VALUE(DebugContext, DebugInstanceId, Name, Value)
#define UAF_TRACE_ASSETINFO(...)

#endif

#undef UE_API
