// Copyright Epic Games, Inc. All Rights Reserved.
// Use of this file is governed by the Unreal Engine End User License Agreement in LICENSE.txt (https://www.unrealengine.com/eula), unless a custom license from Epic governs your use.

#pragma once

#include "CoreMinimal.h"
#include "AssetTypeActions_Base.h"

class UNNEModelData;

namespace UE::NNEEditor::Private
{
	class FModelDataAssetTypeActions : public FAssetTypeActions_Base
	{
	public:
		// IAssetTypeActions interface
		virtual FText GetName() const override;
		virtual FColor GetTypeColor() const override;
		virtual UClass* GetSupportedClass() const override;
		virtual uint32 GetCategories() override;
		virtual void OpenAssetEditor(const TArray<UObject*>& InObjects, TSharedPtr<class IToolkitHost> EditWithinLevelEditor) override;
		// End of IAssetTypeActions interface
	};

} // UE::NNEEditor::Private