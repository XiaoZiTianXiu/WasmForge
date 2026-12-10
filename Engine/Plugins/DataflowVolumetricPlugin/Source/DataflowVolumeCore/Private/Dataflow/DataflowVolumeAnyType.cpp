// Copyright Epic Games, Inc. All Rights Reserved.
// Use of this file is governed by the Unreal Engine End User License Agreement in LICENSE.txt (https://www.unrealengine.com/eula), unless a custom license from Epic governs your use.

#include "Dataflow/DataflowVolumeAnyType.h"
#include "Dataflow/DataflowAnyTypeRegistry.h"

namespace UE::Dataflow
{
	void RegisterVolumeAnyTypes()
	{
		UE_DATAFLOW_REGISTER_ANYTYPE(FDataflowVolumeTypes);
	}
}