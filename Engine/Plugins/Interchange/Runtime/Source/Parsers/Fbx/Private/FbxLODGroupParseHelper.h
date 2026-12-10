// Copyright Epic Games, Inc. All Rights Reserved.
// Use of this file is governed by the Unreal Engine End User License Agreement in LICENSE.txt (https://www.unrealengine.com/eula), unless a custom license from Epic governs your use.

#pragma once

#include "CoreMinimal.h"
#include "Types/InterchangeLODMeshData.h"


class UInterchangeBaseNodeContainer;
class UInterchangeTransformNode;
class UInterchangeBoneNode;
class UInterchangeSceneNode;

namespace UE::Interchange
{
	struct FFbxSkeletonParseHelper;
}

namespace UE
{
	namespace Interchange
	{
		struct FFbxLODGroupParseHelper
		{
			TMap<int32, TArray<FInterchangeLODMeshData>> SubMeshesPerLodIndices;

			void ProcessLODGroup(UInterchangeBaseNodeContainer* NodeContainer, FFbxSkeletonParseHelper& SkeletonParseHelper, UInterchangeTransformNode* InstantiatingNode);
		};
	}//ns Interchange
}//ns UE
