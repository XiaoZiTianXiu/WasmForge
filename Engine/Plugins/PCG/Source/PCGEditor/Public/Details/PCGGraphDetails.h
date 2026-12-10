// Copyright Epic Games, Inc. All Rights Reserved.
// Use of this file is governed by the Unreal Engine End User License Agreement in LICENSE.txt (https://www.unrealengine.com/eula), unless a custom license from Epic governs your use.

#pragma once

#include "IDetailCustomization.h"
#include "UObject/WeakObjectPtrTemplates.h"

class UPCGGraph;

class FPCGGraphDetails : public IDetailCustomization
{
public:
	static TSharedRef<IDetailCustomization> MakeInstance();

	virtual void CustomizeDetails(IDetailLayoutBuilder& DetailBuilder) override;

	/**
	 * Identifier the diff view sets on its details views (via FDetailsViewArgs::ViewIdentifier)
	 * to ask this customization to skip editor-action buttons (Open Graph Parameters, Run
	 * Determinism Test) that don't make sense in a read-only diff context.
	 */
	static const FName DiffViewIdentifier;

private:
	TArray<TWeakObjectPtr<UPCGGraph>> SelectedGraphs;
};
