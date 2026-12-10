// Copyright Epic Games, Inc. All Rights Reserved.
// Use of this file is governed by the Unreal Engine End User License Agreement in LICENSE.txt (https://www.unrealengine.com/eula), unless a custom license from Epic governs your use.

#include "Cloner/Customizations/CEEditorClonerSplineLayoutDetailCustomization.h"

#include "Cloner/Customizations/CEEditorClonerCustomActorPickerNodeBuilder.h"
#include "Cloner/Layouts/CEClonerSplineLayout.h"
#include "Components/SplineComponent.h"
#include "DetailCategoryBuilder.h"
#include "DetailLayoutBuilder.h"

void FCEEditorClonerSplineLayoutDetailCustomization::CustomizeDetails(IDetailLayoutBuilder& InDetailBuilder)
{
	TSharedRef<IPropertyHandle> SplinePropertyHandle = InDetailBuilder.GetProperty(UCEClonerSplineLayout::GetSplineActorWeakName(), UCEClonerSplineLayout::StaticClass());

	if (!SplinePropertyHandle->IsValidHandle())
	{
		return;
	}

	SplinePropertyHandle->MarkHiddenByCustomization();

	IDetailCategoryBuilder& SplineCategoryBuilder = InDetailBuilder.EditCategory(SplinePropertyHandle->GetDefaultCategoryName(), SplinePropertyHandle->GetDefaultCategoryText());

	SplineCategoryBuilder.AddCustomBuilder(MakeShared<FCEEditorClonerCustomActorPickerNodeBuilder>(
		SplinePropertyHandle
		, FOnShouldFilterActor::CreateStatic(&FCEEditorClonerSplineLayoutDetailCustomization::OnFilterSplineActor))
	);
}

bool FCEEditorClonerSplineLayoutDetailCustomization::OnFilterSplineActor(const AActor* InActor)
{
	if (!IsValid(InActor))
	{
		return false;
	}

	return !!InActor->FindComponentByClass<USplineComponent>();
}
