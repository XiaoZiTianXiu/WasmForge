// Copyright Epic Games, Inc. All Rights Reserved.
// Use of this file is governed by the Unreal Engine End User License Agreement in LICENSE.txt (https://www.unrealengine.com/eula), unless a custom license from Epic governs your use.

#include "Dataflow/DataflowPrimitiveTypes.h"
#include "Dataflow/DataflowAnyTypeRegistry.h"

#include "Dataflow/DataflowNodeFactory.h"
#include "Dataflow/DataflowCategoryRegistry.h"
#include "Dataflow/DataflowNodeColorsRegistry.h"

namespace UE::Dataflow
{
	void RegisterPrimitiveTypes()
	{
		UE_DATAFLOW_REGISTER_ANYTYPE(FDataflowPrimitiveTypes);
		UE_DATAFLOW_REGISTER_ANYTYPE(FDataflowPrimitiveArrayTypes);

		static const FLinearColor CDefaultNodeBodyTintColor = FLinearColor(0.f, 0.f, 0.f, 0.5f);
		static const float CDefaultWireThickness = 2.f;

		DATAFLOW_NODE_REGISTER_CREATION_FACTORY_PIN_SETTINGS_BY_TYPE("FDataflowPrimitiveTypes", FLinearColor(0.6f, 0.f, 0.6f), CDefaultWireThickness);
	}
};




