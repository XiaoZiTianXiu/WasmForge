// Copyright Epic Games, Inc. All Rights Reserved.
// Use of this file is governed by the Unreal Engine End User License Agreement in LICENSE.txt (https://www.unrealengine.com/eula), unless a custom license from Epic governs your use.

#include "PPMChainGraphCustomization.h"

#include "PPMChainGraph.h"
#include "PPMChainGraphInputCustomization.h"
#include "Containers/StringConv.h"
#include "DetailWidgetRow.h"
#include "DetailLayoutBuilder.h"
#include "DetailCategoryBuilder.h"
#include "PropertyHandle.h"
#include "Widgets/Input/SButton.h"
#include "Widgets/Input/SComboButton.h"

#define LOCTEXT_NAMESPACE "PPMChainGraphCustomization"

void FPPMChainGraphCustomization::CustomizeDetails(IDetailLayoutBuilder& DetailBuilder)
{
	TArray<TWeakObjectPtr<UObject>> Objects;
	DetailBuilder.GetObjectsBeingCustomized(Objects);

	TWeakObjectPtr<UPPMChainGraph> ChainGraph = Cast<UPPMChainGraph>(Objects[0].Get());

	DetailBuilder.RegisterInstancedCustomPropertyTypeLayout(
		FPPMChainGraphInput::StaticStruct()->GetFName(),
		FOnGetPropertyTypeCustomizationInstance::CreateLambda([ChainGraph] { return FPPMChainGraphInputCustomization::MakeInstance(ChainGraph); }));
}

#undef LOCTEXT_NAMESPACE
