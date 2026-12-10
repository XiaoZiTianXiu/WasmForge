// Copyright Epic Games, Inc. All Rights Reserved.
// Use of this file is governed by the Unreal Engine End User License Agreement in LICENSE.txt (https://www.unrealengine.com/eula), unless a custom license from Epic governs your use.

#pragma once

#include "AssetRegistry/AssetData.h"
#include "Engine/SkeletalMesh.h"
#include "Graph/AnimNextAnimGraph.h"
#include "DetailCategoryBuilder.h"

namespace UE::UAF::Editor
{
	class FPostProcessAnimationCustomization
	{
	public:
		static bool OnShouldFilterPostProcessAnimation(const FAssetData& AssetData);
		static FString GetCurrentPostProcessAnimationPath(USkeletalMesh* SkeletalMesh);
		static void OnSetPostProcessAnimation(const FAssetData& AssetData, TStrongObjectPtr<USkeletalMesh> SkeletalMesh);
		static void OnCustomizeMeshDetails(IDetailLayoutBuilder& DetailLayout, TWeakObjectPtr<USkeletalMesh> SkeletalMeshWeak);
	};
}
