// Copyright Epic Games, Inc. All Rights Reserved.
// Use of this file is governed by the Unreal Engine End User License Agreement in LICENSE.txt (https://www.unrealengine.com/eula), unless a custom license from Epic governs your use.

#pragma once

#include "CoreMinimal.h"
#include "MetasoundBuilderInterface.h"
#include "MetasoundDataReferenceCollection.h"
#include "MetasoundExecutableOperator.h"
#include "MetasoundFacade.h"
#include "MetasoundNode.h"
#include "MetasoundNodeInterface.h"
#include "MetasoundOperatorInterface.h"
#include "MetasoundTime.h"
#include "MetasoundTrigger.h"

#define UE_API METASOUNDSTANDARDNODES_API


namespace Metasound
{
	class FTriggerToggleNode : public FNodeFacade
	{
		public:
			UE_API FTriggerToggleNode(const FNodeInitData& InInitData);

			UE_API FTriggerToggleNode(FNodeData InNodeData, TSharedRef<const FNodeClassMetadata> InMetadata);

			virtual ~FTriggerToggleNode() = default;

			static UE_API FNodeClassMetadata CreateNodeClassMetadata();
	};
}

#undef UE_API
