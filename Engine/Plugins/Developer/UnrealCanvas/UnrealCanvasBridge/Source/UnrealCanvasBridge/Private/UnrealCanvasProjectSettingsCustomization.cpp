// Copyright Epic Games, Inc. All Rights Reserved.
// Use of this file is governed by the Unreal Engine End User License Agreement in LICENSE.txt (https://www.unrealengine.com/eula), unless a custom license from Epic governs your use.

#include "UnrealCanvasProjectSettingsCustomization.h"

#include "UnrealCanvasProjectSettings.h"
#include "UnrealCanvasTargetDropdown.h"

#include "DetailCategoryBuilder.h"
#include "DetailLayoutBuilder.h"
#include "DetailWidgetRow.h"
#include "PropertyHandle.h"

#define LOCTEXT_NAMESPACE "UnrealCanvasProjectSettingsCustomization"

TSharedRef<IDetailCustomization> FUnrealCanvasProjectSettingsCustomization::MakeInstance()
{
	return MakeShared<FUnrealCanvasProjectSettingsCustomization>();
}

void FUnrealCanvasProjectSettingsCustomization::CustomizeDetails(IDetailLayoutBuilder& DetailBuilder)
{
	IDetailCategoryBuilder& Cat = DetailBuilder.EditCategory(
		TEXT("Project"), FText::GetEmpty(), ECategoryPriority::Important);

	TargetHandle = DetailBuilder.GetProperty(GET_MEMBER_NAME_CHECKED(UUnrealCanvasProjectSettings, ProjectTarget));
	DetailBuilder.HideProperty(TargetHandle);

	const FString NoneOption = TEXT("(none)");
	const TSharedPtr<FString> InitiallySelected = UnrealCanvasTargetDropdown::BuildOptions(
		NoneOption, GetDefault<UUnrealCanvasProjectSettings>()->ProjectTarget, TargetOptions);

	Cat.AddCustomRow(LOCTEXT("ProjectTargetRow", "Unreal Canvas Project Target"))
	.NameContent()
	[
		TargetHandle->CreatePropertyNameWidget()
	]
	.ValueContent()
	.MinDesiredWidth(300.0f)
	[
		UnrealCanvasTargetDropdown::Make(
			&TargetOptions, InitiallySelected, TargetHandle, NoneOption,
			[]() { return GetDefault<UUnrealCanvasProjectSettings>()->ProjectTarget; },
			&TargetCombo)
	];
}

#undef LOCTEXT_NAMESPACE
