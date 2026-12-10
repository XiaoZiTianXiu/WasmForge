// Copyright Epic Games, Inc. All Rights Reserved.
// Use of this file is governed by the Unreal Engine End User License Agreement in LICENSE.txt (https://www.unrealengine.com/eula), unless a custom license from Epic governs your use.

#include "Dataflow/DataflowEngineAnyTypes.h"

#include "Dataflow/DataflowAnyTypeRegistry.h"

#include UE_INLINE_GENERATED_CPP_BY_NAME(DataflowEngineAnyTypes)

namespace UE::Dataflow
{
	void RegisterEngineAnyTypes()
	{
		UE_DATAFLOW_REGISTER_ANYTYPE(FDataflowDynamicMeshArray);
	}
}

