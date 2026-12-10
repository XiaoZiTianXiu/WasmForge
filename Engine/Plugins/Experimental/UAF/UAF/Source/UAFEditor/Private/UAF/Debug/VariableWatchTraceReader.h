// Copyright Epic Games, Inc. All Rights Reserved.
// Use of this file is governed by the Unreal Engine End User License Agreement in LICENSE.txt (https://www.unrealengine.com/eula), unless a custom license from Epic governs your use.

#pragma once

#include "Containers/ArrayView.h"
#include "Containers/Map.h"
#include "Param/ParamType.h"
#include "RewindDebugger/UAFTrace.h"
#include "StructUtils/PropertyBag.h"
#include "Variables/AnimNextVariableReference.h"
#include "Variables/UAFVariableScope.h"

class FProperty;
class FUAFProvider;
class IGameplayProvider;
struct FDataInterfaceData;
struct FPropertyVariableData;

namespace TraceServices
{
	class IAnalysisSession;
}

namespace UE::UAF::Editor
{

// Reads watched variable values for a component out of a Rewind Debugger recording, as they were recorded at a given
// trace time. Only the variables UAF traces are available: shared variable containers and input variables.
class FVariableWatchTraceReader
{
public:
	struct FRequest
	{
		FAnimNextVariableReference Variable;
		FAnimNextParamType Type;
		EUAFVariableScope Scope = EUAFVariableScope::Internal;

		// Receives the recorded value. Must be a property of Type.
		const FProperty* DestinationProperty = nullptr;
		uint8* DestinationMemory = nullptr;

		bool bResolved = false;
	};

	// Resolves as many requests as possible from the instances recorded for the component with InComponentTraceId.
	// The component's system is searched first, then any other instance it owns.
	void Read(const TraceServices::IAnalysisSession& InSession, double InTraceTime, uint64 InComponentTraceId, TArrayView<FRequest> InOutRequests);

private:
#if UAF_TRACE_ENABLED
	void ReadPropertyBag(const FUAFProvider& InUAFProvider, const IGameplayProvider& InGameplayProvider, const FPropertyVariableData& InData, TArrayView<FRequest> InOutRequests, TConstArrayView<FString> InSetNames);
	void ReadStruct(const IGameplayProvider& InGameplayProvider, const FPropertyVariableData& InData, TArrayView<FRequest> InOutRequests);
#endif

	// Bags laid out from recorded property descriptions, keyed by description hash. Reused as scratch space for each
	// recorded value with that layout.
	TMap<uint32, FInstancedPropertyBag> RecordedBags;

	// The descriptions are only valid for the session they were read from
	const TraceServices::IAnalysisSession* RecordedBagsSession = nullptr;
};

}
