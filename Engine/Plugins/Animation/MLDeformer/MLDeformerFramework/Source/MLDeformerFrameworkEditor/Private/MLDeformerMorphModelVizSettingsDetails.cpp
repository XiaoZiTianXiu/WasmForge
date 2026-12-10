// Copyright Epic Games, Inc. All Rights Reserved.
// Use of this file is governed by the Unreal Engine End User License Agreement in LICENSE.txt (https://www.unrealengine.com/eula), unless a custom license from Epic governs your use.

#include "MLDeformerMorphModelVizSettingsDetails.h"
#include "MLDeformerMorphModel.h"
#include "MLDeformerMorphModelEditorModel.h"
#include "MLDeformerModule.h"
#include "MLDeformerComponent.h"
#include "MLDeformerMorphModelInstance.h"
#include "MLDeformerEditorModule.h"
#include "MLDeformerEditorActor.h"
#include "MLDeformerGeomCacheHelpers.h"
#include "MLDeformerMorphModelVizSettings.h"
#include "Components/ExternalMorphSet.h"
#include "Components/SkeletalMeshComponent.h"
#include "DetailLayoutBuilder.h"
#include "DetailCategoryBuilder.h"
#include "DetailWidgetRow.h"
#include "IDetailsView.h"
#include "IDetailGroup.h"
#include "Modules/ModuleManager.h"
#include "Widgets/Layout/SBox.h"
#include "Widgets/Text/STextBlock.h"
#include "PropertyCustomizationHelpers.h"
#include "DetailLayoutBuilder.h"
#include "SWarningOrErrorBox.h"

#define LOCTEXT_NAMESPACE "MLDeformerMorphModelVizSettingsDetails"

namespace UE::MLDeformer
{
	bool FMLDeformerMorphModelVizSettingsDetails::UpdateMemberPointers(const TArray<TWeakObjectPtr<UObject>>& Objects)
	{
		if (!FMLDeformerGeomCacheVizSettingsDetails::UpdateMemberPointers(Objects))
		{
			return false;
		}

		MorphModel = Cast<UMLDeformerMorphModel>(Model);
		MorphModelVizSettings = Cast<UMLDeformerMorphModelVizSettings>(VizSettings);
		return (MorphModel != nullptr && MorphModelVizSettings != nullptr);
	}

	bool FMLDeformerMorphModelVizSettingsDetails::IsMorphTargetsEnabled() const
	{
		return MorphModelVizSettings->GetDrawMorphTargets() && !MorphModel->GetMorphTargetDeltas().IsEmpty();
	}

	void FMLDeformerMorphModelVizSettingsDetails::AddAdditionalSettings()
	{
		IDetailGroup& MorphsGroup = LiveSettingsCategory->AddGroup("Morph Targets", LOCTEXT("MorphTargetsLabel", "Morph Targets"), false, true);
		MorphsGroup.AddPropertyRow(DetailLayoutBuilder->GetProperty(UMLDeformerMorphModelVizSettings::GetDrawMorphTargetsPropertyName(), UMLDeformerMorphModelVizSettings::StaticClass()))
			.EditCondition(!MorphModel->GetMorphTargetDeltas().IsEmpty() && MorphModel->CanDynamicallyUpdateMorphTargets(), nullptr);

		MorphsGroup.AddPropertyRow(DetailLayoutBuilder->GetProperty(UMLDeformerMorphModelVizSettings::GetMorphTargetNumberPropertyName(), UMLDeformerMorphModelVizSettings::StaticClass()))
			.EditCondition(TAttribute<bool>(this, &FMLDeformerMorphModelVizSettingsDetails::IsMorphTargetsEnabled), nullptr);
	
		FMLDeformerMorphModelEditorModel* MorphEditorModel = static_cast<FMLDeformerMorphModelEditorModel*>(EditorModel);
		MorphsGroup.AddWidgetRow()
			.NameContent()
			[			
				SNew(STextBlock)
				.Font(IDetailLayoutBuilder::GetDetailFont())
				.Text(LOCTEXT("ActiveMorphs", "Num Active Morphs"))
			]
			.ValueContent()
			[
				SNew(STextBlock)
				.Font(IDetailLayoutBuilder::GetDetailFont())
				.Text_Lambda
				(
					[MorphEditorModel]()
					{
						FMorphActivityStats Stats;
						if (!MorphEditorModel || !MorphEditorModel->GetMorphActivityStats(Stats, false))
						{
							return FText::FromString(Stats.Error);
						}

						FNumberFormattingOptions TwoDigitsFormat;
						TwoDigitsFormat.SetMaximumFractionalDigits(0);
						return FText::Format(LOCTEXT("ActiveMorphsFormat", "{0} / {1} ({2} %) - LOD {3}"), Stats.ActiveCount, Stats.TotalCount, FText::AsNumber(Stats.Percentage, &TwoDigitsFormat), Stats.EffectiveLOD);
					}
				)
			];
	}
}	//namespace UE::MLDeformer

#undef LOCTEXT_NAMESPACE
