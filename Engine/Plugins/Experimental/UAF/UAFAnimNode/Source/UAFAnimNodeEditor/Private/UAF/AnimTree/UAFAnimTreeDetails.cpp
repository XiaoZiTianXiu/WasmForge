// Copyright Epic Games, Inc. All Rights Reserved.
// Use of this file is governed by the Unreal Engine End User License Agreement in LICENSE.txt (https://www.unrealengine.com/eula), unless a custom license from Epic governs your use.

#include "UAF/AnimTree/UAFAnimTreeDetails.h"

#include "DetailCategoryBuilder.h"
#include "DetailLayoutBuilder.h"
#include "HAL/IConsoleManager.h"
#include "PropertyHandle.h"
#include "UAF/AnimNodeCore/UAFAnimTree.h"

#define LOCTEXT_NAMESPACE "UAFAnimTreeDetails"

namespace UE::UAF::AnimNodeEditor
{
	namespace Private
	{
		static bool GShowAnimTreeAssetDetails = false;
		static FAutoConsoleVariableRef CVar_ShowAnimTreeAssetDetails(
			TEXT("UAF.ShowAnimTreeAssetDetails"),
			GShowAnimTreeAssetDetails,
			TEXT("Whether to show the compiled anim node in the details panel when an anim tree asset is selected"));

		static const FName CompiledNodeCategoryName("CompiledAnimNode");
	}

	TSharedRef<IDetailCustomization> FUAFAnimTreeDetails::MakeInstance()
	{
		return MakeShared<FUAFAnimTreeDetails>();
	}

	void FUAFAnimTreeDetails::CustomizeDetails(IDetailLayoutBuilder& DetailBuilder)
	{
		TArray<FName> CategoryNames;
		DetailBuilder.GetCategoryNames(CategoryNames);
		for (const FName& CategoryName : CategoryNames)
		{
			DetailBuilder.HideCategory(CategoryName);
		}

		if (!Private::GShowAnimTreeAssetDetails)
		{
			return;
		}

		// Re-added under a category of its own, since the one it came from has just been hidden.
		const TSharedRef<IPropertyHandle> NodeDescHandle = DetailBuilder.GetProperty(GET_MEMBER_NAME_CHECKED(UUAFAnimTree, NodeDesc));
		DetailBuilder.EditCategory(Private::CompiledNodeCategoryName, LOCTEXT("CompiledAnimNodeCategory", "Compiled Anim Node"))
			.AddProperty(NodeDescHandle);
	}
}

#undef LOCTEXT_NAMESPACE
