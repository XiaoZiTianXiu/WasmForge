// Copyright Epic Games, Inc. All Rights Reserved.
// Use of this file is governed by the Unreal Engine End User License Agreement in LICENSE.txt (https://www.unrealengine.com/eula), unless a custom license from Epic governs your use.

#pragma once

#include "Tools/UAssetEditor.h"

#include "CameraVariableCollectionEditor.generated.h"

class FBaseAssetToolkit;
class UCameraVariableCollection;

/**
 * Editor for a camera variable collection.
 */
UCLASS(Transient)
class UCameraVariableCollectionEditor : public UAssetEditor
{
	GENERATED_BODY()

public:

	void Initialize(TObjectPtr<UCameraVariableCollection> InVariableCollection);

	UCameraVariableCollection* GetVariableCollection() const { return VariableCollection; }

public:

	// UAssetEditor interface
	virtual void GetObjectsToEdit(TArray<UObject*>& InObjectsToEdit) override;
	virtual TSharedPtr<FBaseAssetToolkit> CreateToolkit() override;

private:

	TObjectPtr<UCameraVariableCollection> VariableCollection;
};

