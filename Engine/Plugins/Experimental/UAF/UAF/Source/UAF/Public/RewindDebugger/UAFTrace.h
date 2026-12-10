// Copyright Epic Games, Inc. All Rights Reserved.
// Use of this file is governed by the Unreal Engine End User License Agreement in LICENSE.txt (https://www.unrealengine.com/eula), unless a custom license from Epic governs your use.

#pragma once

#if UE_ENABLE_INCLUDE_ORDER_DEPRECATED_IN_5_7
#include "CoreMinimal.h"
#include "ObjectTrace.h"
#include "StructUtils/PropertyBag.h"
#endif // UE_ENABLE_INCLUDE_ORDER_DEPRECATED_IN_5_7

#include "CoreTypes.h"
#include "Misc/Guid.h"
#include "ObjectTraceDefines.h"
#include "Trace/Trace.h"
#include "Templates/SharedPointer.h"

#define UAF_TRACE_ENABLED (OBJECT_TRACE_ENABLED && !(UE_BUILD_SHIPPING || UE_BUILD_TEST))

#if UAF_TRACE_ENABLED

UE_TRACE_CHANNEL_EXTERN(UAFChannel, UAF_API);

class UObject;
struct FAnimNextModuleInstance;
struct FUAFAssetInstance;
struct FAnimNextGraphInstance;
struct FUAFInstanceVariableContainer;
struct FInstancedPropertyBag;

namespace UE::UAF
{
	
// Shared per-frame debug state threaded through both the node update pass and the op evaluation pass,
// so value traces from nodes and ops resolve to the same outer graph track and recording frame.
struct FUAFAnimDebugContext
{
	// Debug instance id of the outer Run-Anim-Node graph track that owns these values.
	uint64 OuterGraphId = 0;
	// World-elapsed time for the current recording frame.
	double RecordingTime = 0.0;
};

struct FUAFTrace
{
	UAF_API static const FGuid CustomVersionGUID;
	
	UAF_API static void Reset();
	
	UAF_API static void OutputUAFInstance(const FUAFAssetInstance* DataInterface, const UObject* OuterObject);
	UAF_API static void OutputUAFVariables(const FUAFAssetInstance* DataInterface, const UObject* OuterObject);

private:
	UAF_API static bool OutputUAFVariableSet(const TSharedRef<FUAFInstanceVariableContainer>& VariableSet, uint64 InstanceId, const UObject* OuterObject);

	// Traces the instance's Input-scope variables. These live in the root input variable context
	// (not the per-instance containers), so OutputUAFVariableSet never sees them.
	UAF_API static bool OutputUAFInputVariables(const FUAFAssetInstance* Instance, uint64 InstanceId, const UObject* OuterObject);

	// Serializes and traces a variable property bag under the given set name.
	UAF_API static bool OutputVariablePropertyBag(FInstancedPropertyBag& InBag, const TCHAR* InName, uint64 InstanceId, const UObject* OuterObject);
};

}


#define TRACE_UAF_INSTANCE(DataInterface, OuterObject) UE::UAF::FUAFTrace::OutputUAFInstance(DataInterface, OuterObject);
#define TRACE_UAF_VARIABLES(DataInterface, OuterObject) UE::UAF::FUAFTrace::OutputUAFVariables(DataInterface, OuterObject);
#else
#define TRACE_UAF_INSTANCE(DataInterface, OuterObject)
#define TRACE_UAF_VARIABLES(DataInterface, OuterObject)
#endif
