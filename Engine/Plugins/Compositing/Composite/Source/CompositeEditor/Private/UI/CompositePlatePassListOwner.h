// Copyright Epic Games, Inc. All Rights Reserved.
// Use of this file is governed by the Unreal Engine End User License Agreement in LICENSE.txt (https://www.unrealengine.com/eula), unless a custom license from Epic governs your use.

#pragma once

#include "CoreMinimal.h"
#include "SCompositePassTree.h"

/**
 * ICompositePassListOwner implementation for UCompositeLayerPlate that manages its MediaPasses list.
 * The plate's inherited LayerPasses array is managed by the main panel layer tree like every other layer.
 */
class FCompositePlatePassListOwner : public ICompositePassListOwner
{
public:
	FCompositePlatePassListOwner(const TWeakObjectPtr<UCompositeLayerPlate>& InPlate)
		: Plate(InPlate)
	{ }

	//~ ICompositePassListOwner interface

public:
	virtual bool IsObjectValid() override;
	virtual TStrongObjectPtr<UObject> GetObject() override;
	virtual bool IsPassListPropertyName(const FName& InPropertyName) override;

	virtual bool IsValidPassIndex(int32 InGroupIndex, int32 InPassIndex) override;
	virtual UCompositePassBase* GetPass(int32 InGroupIndex, int32 InPassIndex) override;
	virtual int32 GetNumGroups() const override { return INDEX_NONE; }
	virtual TArray<TObjectPtr<UCompositePassBase>>& GetPassesForGroup(int32 InGroupIndex) override;

	virtual FString GetGroupFilterString(int32 InGroupIndex) override { return TEXT(""); }
	virtual const FSlateBrush* GetGroupIcon(int32 InGroupIndex) override { return nullptr; }
	virtual FText GetGroupDisplayName(int32 InGroupIndex) override { return FText::GetEmpty(); }
	virtual FText GetGroupToolTip(int32 InGroupIndex) override;
	virtual FGroupFilterConfig GetGroupFilterConfig(int32 InGroupIndex) override { return FGroupFilterConfig(); }
	virtual int32 GetDefaultGroupForNewPass(const UClass* InPassClass) const override { return INDEX_NONE; }

	virtual bool CanAddPass(const UClass* InPassClass, int32 InGroupIndex, int32 InPassIndex) const override;
	virtual int32 AddPass(const UClass* InPassClass, int32 InGroupIndex, int32 InPassIndex) override;
	virtual TArray<int32> CopyPasses(const TArray<UCompositePassBase*>& InPassesToCopy, int32 InGroupIndex, int32 InPassIndex) override;
	virtual void MovePass(int32 InSourceGroupIndex, int32 InSourcePassIndex, int32 InDestGroupIndex, int32 InDestPassIndex) override;
	virtual void RemovePasses(int32 InGroupIndex, const TArray<int32>& InPassIndices) override;

	//~ End ICompositePassListOwner interface

private:
	/** Gets the FProperty object for the plate's MediaPasses list */
	static FProperty* GetPassListProperty();

private:
	/** The plate UObject whose media pass list is being provided */
	TWeakObjectPtr<UCompositeLayerPlate> Plate;
};
