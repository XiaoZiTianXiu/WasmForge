// Copyright Epic Games, Inc. All Rights Reserved.
// Use of this file is governed by the Unreal Engine End User License Agreement in LICENSE.txt (https://www.unrealengine.com/eula), unless a custom license from Epic governs your use.

#pragma once

#include "CoreTypes.h"
#include "UniversalObjectLocatorEditor.h"

namespace UE::UniversalObjectLocator
{

class FAnimInstanceLocatorEditor : public ILocatorFragmentEditor
{
public:
	ELocatorFragmentEditorType GetLocatorFragmentEditorType() const override;
	
	bool IsDragSupported(TSharedPtr<FDragDropOperation> DragOperation, UObject* Context) const override;

	UObject* ResolveDragOperation(TSharedPtr<FDragDropOperation> DragOperation, UObject* Context) const override;

	TSharedPtr<SWidget> MakeEditUI(const FEditUIParameters& InParameters) override;

	FText GetDisplayText(const FUniversalObjectLocatorFragment* InFragment) const override;

	FText GetDisplayTooltip(const FUniversalObjectLocatorFragment* InFragment) const override;

	FSlateIcon GetDisplayIcon(const FUniversalObjectLocatorFragment* InFragment) const override;

	UClass* ResolveClass(const FUniversalObjectLocatorFragment& InFragment, UObject* InContext) const override;

	FUniversalObjectLocatorFragment MakeDefaultLocatorFragment() const override;
};


} // namespace UE::UniversalObjectLocator
