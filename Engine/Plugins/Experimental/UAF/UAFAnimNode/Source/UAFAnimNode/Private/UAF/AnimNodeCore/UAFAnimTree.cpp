// Copyright Epic Games, Inc. All Rights Reserved.
// Use of this file is governed by the Unreal Engine End User License Agreement in LICENSE.txt (https://www.unrealengine.com/eula), unless a custom license from Epic governs your use.

#include "UAF/AnimNodeCore/UAFAnimTree.h"

#include "AssetRegistry/AssetData.h"

namespace UE::UAF
{

EUAFAnimTreeInputKind UUAFAnimTree::GetInputKind(const FAssetData& AssetData)
{
	FString TagValue;
	if (!AssetData.GetTagValue(GET_MEMBER_NAME_CHECKED(UUAFAnimTree, InputKind), TagValue))
	{
		return EUAFAnimTreeInputKind::Standalone;
	}

	const int64 Value = StaticEnum<EUAFAnimTreeInputKind>()->GetValueByNameString(TagValue);
	return Value != INDEX_NONE ? static_cast<EUAFAnimTreeInputKind>(Value) : EUAFAnimTreeInputKind::Invalid;
}
	
#if WITH_EDITORONLY_DATA
void UUAFAnimTree::SetEditorData(UObject* InEditorData)
{
	EditorData = InEditorData;
}
#endif
	
}
