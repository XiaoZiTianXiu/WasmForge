// Copyright Epic Games, Inc. All Rights Reserved.
// Use of this file is governed by the Unreal Engine End User License Agreement in LICENSE.txt (https://www.unrealengine.com/eula), unless a custom license from Epic governs your use.

#include "InterchangeTextureNode.h"
#include "Nodes/InterchangeBaseNodeContainer.h"
#include "Misc/Paths.h"

#include UE_INLINE_GENERATED_CPP_BY_NAME(InterchangeTextureNode)

bool UInterchangeTextureNode::ExtractNodeUidAndNameFromFilePath(const FStringView TextureFilePath, FString& OutNodeUid, FString& OutNodeName)
{
	if (TextureFilePath.IsEmpty())
	{
		return false;
	}

	FString NormalizeFilePath = FString(TextureFilePath);
	FPaths::NormalizeFilename(NormalizeFilePath);

	OutNodeName = FPaths::GetBaseFilename(NormalizeFilePath);
	const FString HashString = FMD5::HashAnsiString(*NormalizeFilePath).Left(6);
	OutNodeUid = MakeNodeUid(OutNodeName + "_" + HashString);

	return true;
}
