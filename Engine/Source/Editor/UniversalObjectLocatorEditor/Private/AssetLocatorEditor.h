// Copyright Epic Games, Inc. All Rights Reserved.
// Use of this file is governed by the Unreal Engine End User License Agreement in LICENSE.txt (https://www.unrealengine.com/eula), unless a custom license from Epic governs your use.

#pragma once

#include "CoreTypes.h"
#include "UniversalObjectLocatorEditor.h"

struct FAssetData;

namespace UE::UniversalObjectLocator
{

class IUniversalObjectLocatorCustomization;

class FAssetLocatorEditor : public ILocatorFragmentEditor
{
	ELocatorFragmentEditorType GetLocatorFragmentEditorType() const override;

	bool IsDragSupported(TSharedPtr<FDragDropOperation> DragOperation, UObject* Context) const override;

	UObject* ResolveDragOperation(TSharedPtr<FDragDropOperation> DragOperation, UObject* Context) const override;

	TSharedPtr<SWidget> MakeEditUI(const FEditUIParameters& InParameters) override;

	FText GetDisplayText(const FUniversalObjectLocatorFragment* InFragment = nullptr) const override;

	FText GetDisplayTooltip(const FUniversalObjectLocatorFragment* InFragment = nullptr) const override;

	FSlateIcon GetDisplayIcon(const FUniversalObjectLocatorFragment* InFragment = nullptr) const override;

	UClass* ResolveClass(const FUniversalObjectLocatorFragment& InFragment, UObject* InContext) const override;

	FUniversalObjectLocatorFragment MakeDefaultLocatorFragment() const override;

private:
	FAssetData GetAsset(TWeakPtr<IFragmentEditorHandle> InWeakHandle) const;

	void OnSetAsset(const FAssetData& InNewObject, TWeakPtr<IFragmentEditorHandle> InWeakHandle);
};

} // namespace UE::UniversalObjectLocator

