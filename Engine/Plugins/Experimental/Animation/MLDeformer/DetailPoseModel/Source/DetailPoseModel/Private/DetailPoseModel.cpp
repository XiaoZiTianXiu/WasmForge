// Copyright Epic Games, Inc. All Rights Reserved.
// Use of this file is governed by the Unreal Engine End User License Agreement in LICENSE.txt (https://www.unrealengine.com/eula), unless a custom license from Epic governs your use.
#include "DetailPoseModel.h"
#include "DetailPoseModelVizSettings.h"
#include "DetailPoseModelInstance.h"
#include "DetailPoseModelInputInfo.h"
#include "MLDeformerComponent.h"
#include "MLDeformerAsset.h"
#include "UObject/AssetRegistryTagsContext.h"
#include "UObject/UObjectGlobals.h"

#include UE_INLINE_GENERATED_CPP_BY_NAME(DetailPoseModel)

#define LOCTEXT_NAMESPACE "DetailPoseModel"

// Implement our module.
namespace UE::DetailPoseModel
{
	class DETAILPOSEMODEL_API FDetailPoseModelModule
		: public IModuleInterface
	{
	};
}
IMPLEMENT_MODULE(UE::DetailPoseModel::FDetailPoseModelModule, DetailPoseModel)

// Our log category for this model.
DETAILPOSEMODEL_API DEFINE_LOG_CATEGORY(LogDetailPoseModel)

//////////////////////////////////////////////////////////////////////////////

UDetailPoseModel::UDetailPoseModel(const FObjectInitializer& ObjectInitializer)
	: Super(ObjectInitializer)
{
	// We only want to use global mode in this model.
	Mode = ENeuralMorphMode::Global;

	// Create the visualization settings for this model.
	// Never directly create one of the frameworks base classes such as the FMLDeformerMorphModelVizSettings as
	// that can cause issues with detail customizations.
#if WITH_EDITORONLY_DATA
	SetVizSettings(ObjectInitializer.CreateEditorOnlyDefaultSubobject<UDetailPoseModelVizSettings>(this, TEXT("DetailPoseModelVizSettings")));
#endif
}

UMLDeformerModelInstance* UDetailPoseModel::CreateModelInstance(UMLDeformerComponent* Component)
{
	return NewObject<UDetailPoseModelInstance>(Component);
}

UMLDeformerInputInfo* UDetailPoseModel::CreateInputInfo()
{
	return NewObject<UDetailPoseModelInputInfo>(this, NAME_None, RF_Transactional);
}

#if WITH_EDITOR
bool UDetailPoseModel::IsSettingActive(FName PropertyName) const
{
	if (PropertyName == GET_MEMBER_NAME_CHECKED(UDetailPoseModel, RBFRange))
	{
		return GetUseRBFBlending();
	}
	return Super::IsSettingActive(PropertyName);
}
#endif

#if WITH_EDITORONLY_DATA
	UAnimSequence* UDetailPoseModel::GetDetailPosesAnimSequence() const
	{ 
		return DetailPosesAnimSequence.LoadSynchronous();
	}

	UGeometryCache* UDetailPoseModel::GetDetailPosesGeomCache() const
	{
		return DetailPosesGeomCache.LoadSynchronous();
	}

	FName UDetailPoseModel::GetDetailPosesAnimSequencePropertyName()
	{
		return GET_MEMBER_NAME_CHECKED(UDetailPoseModel, DetailPosesAnimSequence);
	}

	FName UDetailPoseModel::GetDetailPosesGeomCachePropertyName()
	{
		return GET_MEMBER_NAME_CHECKED(UDetailPoseModel, DetailPosesGeomCache);
	}

	FName UDetailPoseModel::GetBlendSpeedPropertyName()
	{
		return GET_MEMBER_NAME_CHECKED(UDetailPoseModel, BlendSpeed);
	}

	FName UDetailPoseModel::GetUseRBFBlendingPropertyName()
	{
		return GET_MEMBER_NAME_CHECKED(UDetailPoseModel, bUseRBF);
	}

	FName UDetailPoseModel::GetRBFRangePropertyName()
	{
		return GET_MEMBER_NAME_CHECKED(UDetailPoseModel, RBFRange);
	}
#endif

void UDetailPoseModel::Serialize(FArchive& Archive)
{
	// If we are saving and have raw deltas, strip the detail pose deltas from them, as we can just generate them when needed.
	// This can keep the editor asset (non cooked) as small as possible.
	TArray<FVector3f> DeltasBackup;
	if (Archive.IsSaving() && GetInputInfo() && !GetMorphTargetDeltas().IsEmpty())
	{
		const UDetailPoseModelInputInfo* DetailPoseModelInputInfo = Cast<UDetailPoseModelInputInfo>(GetInputInfo());
		const int32 NumVertices = DetailPoseModelInputInfo ? DetailPoseModelInputInfo->GetNumBaseMeshVertices() : 0;
		const int64 NumMorphTargets = DetailPoseModelInputInfo ? int64(DetailPoseModelInputInfo->GetNumGlobalMorphTargets()) + 1 : 0;
		const int64 NumDeltas = int64(NumVertices) * NumMorphTargets;
		if (NumVertices > 0 && NumMorphTargets > 0 && NumDeltas <= GetMorphTargetDeltas().Num())
		{
			const TConstArrayView<FVector3f> MorphDeltasWithoutDetailPoses(GetMorphTargetDeltas().GetData(), static_cast<int32>(NumDeltas));
			TArray<FVector3f> StrippedDeltas(MorphDeltasWithoutDetailPoses);
			DeltasBackup = GetMorphTargetDeltas();
			SetMorphTargetDeltas(StrippedDeltas);
		}
	}

	Super::Serialize(Archive);

	// Recover the original deltas we had before we stripped out the detail pose deltas.
	if (!DeltasBackup.IsEmpty())
	{
		SetMorphTargetDeltas(DeltasBackup);
	}
}

void UDetailPoseModel::GetAssetRegistryTags(FAssetRegistryTagsContext Context) const
{
	Super::GetAssetRegistryTags(Context);

	#if WITH_EDITORONLY_DATA
		const FString DetailPosesAnimSequenceString = DetailPosesAnimSequence.ToSoftObjectPath().ToString();
		const FString DetailPosesGeomCacheString = DetailPosesGeomCache.ToSoftObjectPath().ToString();
		Context.AddTag(FAssetRegistryTag("MLDeformer.DetailPoseModel.DetailPosesAnimSequence", DetailPosesAnimSequenceString, FAssetRegistryTag::TT_Alphabetical));
		Context.AddTag(FAssetRegistryTag("MLDeformer.DetailPoseModel.DetailPosesGeometryCache", DetailPosesGeomCacheString, FAssetRegistryTag::TT_Alphabetical));		
	#endif

	const UDetailPoseModelInputInfo* DetailPoseModelInputInfo = Cast<UDetailPoseModelInputInfo>(GetInputInfo());
	if (DetailPoseModelInputInfo)
	{
		Context.AddTag(FAssetRegistryTag("MLDeformer.DetailPoseModel.Trained.NumGlobalMorphTargets", FString::FromInt(DetailPoseModelInputInfo->GetNumGlobalMorphTargets()), FAssetRegistryTag::TT_Numerical));
	}

	Context.AddTag(FAssetRegistryTag("MLDeformer.DetailPoseModel.BlendSpeed", FString::Printf(TEXT("%f"), BlendSpeed), FAssetRegistryTag::TT_Numerical));
	Context.AddTag(FAssetRegistryTag("MLDeformer.DetailPoseModel.RGBRange", FString::Printf(TEXT("%f"), RBFRange), FAssetRegistryTag::TT_Numerical));
	Context.AddTag(FAssetRegistryTag("MLDeformer.DetailPoseModel.UseRBFInterpolation", bUseRBF ? TEXT("True") : TEXT("False"), FAssetRegistryTag::TT_Alphabetical));
}

#undef LOCTEXT_NAMESPACE
