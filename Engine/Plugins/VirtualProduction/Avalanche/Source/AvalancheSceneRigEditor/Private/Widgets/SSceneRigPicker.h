// Copyright Epic Games, Inc. All Rights Reserved.
// Use of this file is governed by the Unreal Engine End User License Agreement in LICENSE.txt (https://www.unrealengine.com/eula), unless a custom license from Epic governs your use.

#pragma once

#include "Containers/StringFwd.h"
#include "UObject/WeakObjectPtrTemplates.h"
#include "Widgets/SCompoundWidget.h"

class UObject;
class UWorld;
struct FAssetData;

class SSceneRigPicker : public SCompoundWidget
{
	SLATE_BEGIN_ARGS(SSceneRigPicker) {}
	SLATE_END_ARGS()

	void Construct(const FArguments& InArgs, const TWeakObjectPtr<UObject>& InObjectBeingCustomized);

protected:
	bool ShouldFilterAsset(const FAssetData& InAssetData) const;
	FString GetObjectPath() const;
	void OnObjectChanged(const FAssetData& InAssetData) const;

	void OnAddNewSceneRigClick() const;
	void OnRemoveSceneRigClick() const;
	bool IsRemoveButtonEnabled() const;

	UWorld* GetObjectWorld() const;

	TWeakObjectPtr<UObject> ObjectBeingCustomized;
};
