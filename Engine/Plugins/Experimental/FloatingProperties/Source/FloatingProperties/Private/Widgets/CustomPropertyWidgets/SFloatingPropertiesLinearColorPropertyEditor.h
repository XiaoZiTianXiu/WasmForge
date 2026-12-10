// Copyright Epic Games, Inc. All Rights Reserved.
// Use of this file is governed by the Unreal Engine End User License Agreement in LICENSE.txt (https://www.unrealengine.com/eula), unless a custom license from Epic governs your use.

#pragma once

#include "Widgets/CustomPropertyWidgets/SFloatingPropertiesColorPropertyEditorBase.h"

class SFloatingPropertiesLinearColorPropertyEditor : public SFloatingPropertiesColorPropertyEditorBase
{
public:
	SLATE_DECLARE_WIDGET(SFloatingPropertiesLinearColorPropertyEditor, SFloatingPropertiesColorPropertyEditorBase)

	SLATE_BEGIN_ARGS(SFloatingPropertiesLinearColorPropertyEditor) {}
	SLATE_END_ARGS()

	static TSharedPtr<SWidget> CreateWidget(TSharedRef<IPropertyHandle> InPropertyHandle);

	void Construct(const FArguments& InArgs, TSharedRef<IPropertyHandle> InPropertyHandle);

protected:
	//~ Begin SFloatingPropertiesColorPropertyEditorBase
	virtual FLinearColor GetColorValue(FProperty* InProperty, UObject* InObject) const override;
	virtual void SetColorValue(FProperty* InProperty, UObject* InObject, const FLinearColor& InNewValue) override;
	//~ End SFloatingPropertiesColorPropertyEditorBase
};
