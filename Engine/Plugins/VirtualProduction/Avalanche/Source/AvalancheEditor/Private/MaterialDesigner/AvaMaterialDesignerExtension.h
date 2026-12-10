// Copyright Epic Games, Inc. All Rights Reserved.
// Use of this file is governed by the Unreal Engine End User License Agreement in LICENSE.txt (https://www.unrealengine.com/eula), unless a custom license from Epic governs your use.

#pragma once

#include "IAvaEditorExtension.h"

class UDynamicMaterialInstance;
class UDynamicMaterialModelBase;
struct FDMObjectMaterialProperty;

class FAvaMaterialDesignerExtension : public FAvaEditorExtension
{
public:
	UE_AVA_INHERITS(FAvaMaterialDesignerExtension, FAvaEditorExtension);

	void OpenEditor();

	//~ Begin IAvaEditorExtension
	virtual void Activate() override;
	virtual void ExtendToolbarMenu(UToolMenu& InMenu) override;
	//~ End IAvaEditorExtension

private:
	bool IsDynamicMaterialModelValid(UDynamicMaterialModelBase* InMaterialModel);

	bool SetDynamicMaterialValue(const FDMObjectMaterialProperty& InObjectMaterialProperty, UDynamicMaterialInstance* InMaterial);

	void InitWorldSubsystem();
};
