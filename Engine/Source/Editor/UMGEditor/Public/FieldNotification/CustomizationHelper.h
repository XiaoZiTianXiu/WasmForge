// Copyright Epic Games, Inc. All Rights Reserved.
// Use of this file is governed by the Unreal Engine End User License Agreement in LICENSE.txt (https://www.unrealengine.com/eula), unless a custom license from Epic governs your use.

#pragma once

#include "CoreMinimal.h"
#include "IDetailCustomization.h"
#include "Styling/SlateTypes.h"
#include "UObject/WeakFieldPtr.h"
#include "WidgetBlueprint.h"

#define UE_API UMGEDITOR_API

class IDetailLayoutBuilder;
class IBlueprintEditor;
class UWidgetBlueprint;
class UK2Node_FunctionEntry;

namespace UE::FieldNotification
{

class FCustomizationHelper
{
public:
	static UE_API const FName MetaData_FieldNotify;
	static UE_API const FName MetaData_BindWidget;
	static UE_API const FName MetaData_BindWidgetOptional;

	FCustomizationHelper(UWidgetBlueprint* InBlueprint)
		: Blueprint(InBlueprint)
	{}

	UE_API void CustomizeVariableDetails(IDetailLayoutBuilder& DetailLayout);
	UE_API void CustomizeFunctionDetails(IDetailLayoutBuilder& DetailLayout);

private:
	UE_API ECheckBoxState IsPropertyFieldNotifyChecked() const;
	UE_API void HandlePropertyFieldNotifyCheckStateChanged(ECheckBoxState CheckBoxState);
	UE_API ECheckBoxState IsFunctionFieldNotifyChecked() const;
	UE_API void HandleFunctionFieldNotifyCheckStateChanged(ECheckBoxState CheckBoxState);

	UE_API bool IsPropertyWidgetType() const;
	UE_API ECheckBoxState IsPropertyBindWidgetChecked() const;
	UE_API void HandlePropertyBindWidgetCheckStateChanged(ECheckBoxState CheckBoxState);
	UE_API ECheckBoxState IsPropertyBindWidgetOptionalChecked() const;
	UE_API void HandlePropertyBindWidgetOptionalCheckStateChanged(ECheckBoxState CheckBoxState);

	UE_API void SetBindWidgetMetaData(const FName& MetaDataKey, bool bEnable);

	UE_API UK2Node_FunctionEntry* FindFunctionEntry(UObject* Obj) const;

private:
	/** The blueprint we are editing */
	TWeakObjectPtr<UWidgetBlueprint> Blueprint;

	/** The property we are editing */
	TArray<TWeakFieldPtr<FProperty>> PropertiesBeingCustomized;

	/** The function we are editing */
	TArray<TWeakObjectPtr<UK2Node_FunctionEntry>> FunctionsBeingCustomized;
};

} //namespace

#undef UE_API
