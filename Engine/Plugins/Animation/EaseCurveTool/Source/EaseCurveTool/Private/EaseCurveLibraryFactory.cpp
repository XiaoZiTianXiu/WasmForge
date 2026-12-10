// Copyright Epic Games, Inc. All Rights Reserved.
// Use of this file is governed by the Unreal Engine End User License Agreement in LICENSE.txt (https://www.unrealengine.com/eula), unless a custom license from Epic governs your use.

#include "EaseCurveLibraryFactory.h"
#include "EaseCurveLibrary.h"

#define LOCTEXT_NAMESPACE "EaseCurveLibraryFactory"

UEaseCurveLibraryFactory::UEaseCurveLibraryFactory()
{
	bCreateNew = true;
	bEditAfterNew = true;
	SupportedClass = UEaseCurveLibrary::StaticClass();
}

FText UEaseCurveLibraryFactory::GetDisplayName() const
{
	return LOCTEXT("DisplayName", "Ease Curve Library");
}

FText UEaseCurveLibraryFactory::GetToolTip() const
{
	return LOCTEXT("Tooltip", "Data asset that holds category and tangent data for ease curve presets");
}

UObject* UEaseCurveLibraryFactory::FactoryCreateNew(UClass* InClass, UObject* InParent, FName InName, EObjectFlags Flags, UObject* Context, FFeedbackContext* Warn)
{
	return NewObject<UEaseCurveLibrary>(InParent, InClass, InName, Flags);
}

bool UEaseCurveLibraryFactory::ShouldShowInNewMenu() const
{
	return true;
}

#undef LOCTEXT_NAMESPACE
