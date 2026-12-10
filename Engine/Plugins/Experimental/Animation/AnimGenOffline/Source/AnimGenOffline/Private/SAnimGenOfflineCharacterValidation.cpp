// Copyright Epic Games, Inc. All Rights Reserved.
// Use of this file is governed by the Unreal Engine End User License Agreement in LICENSE.txt (https://www.unrealengine.com/eula), unless a custom license from Epic governs your use.

#include "SAnimGenOfflineAddCharacterDialog.h"

#include "ProfilingDebugging/CpuProfilerTrace.h"
#include "AnimGenOfflineControlRigAuthoring.h"
#include "AnimGenOfflineCharacterRigSelection.h"
#include "AnimGenOfflinePoseGenerator.h"
#include "AnimGenOfflineModule.h"
#include "AnimGenOfflineRetargeting.h"
#include "Animation/Skeleton.h"
#include "Components/SkeletalMeshComponent.h"
#include "Editor.h"
#include "Engine/Blueprint.h"
#include "Engine/SkeletalMesh.h"
#include "GameFramework/Actor.h"
#include "ReferenceSkeleton.h"
#include "Retargeter/IKRetargeter.h"
#include "Rig/IKRigDefinition.h"
#include "Styling/AppStyle.h"
#include "Styling/StyleColors.h"
#include "UObject/Class.h"
#include "UObject/UObjectGlobals.h"
#include "Widgets/Images/SImage.h"
#include "Widgets/Images/SSpinningImage.h"
#include "Widgets/Layout/SBox.h"
#include "Widgets/SOverlay.h"
#include "Widgets/SBoxPanel.h"
#include "Widgets/Text/STextBlock.h"

#define LOCTEXT_NAMESPACE "AnimGenOfflineCharacterValidation"

namespace UE::AnimGenOffline
{
	USkeletalMesh* SAnimGenOfflineAddCharacterDialog::GetCharacterValidationMesh() const
	{
		if (Options.Source == EAnimGenOfflineCharacterSource::SkeletalMesh)
		{
			return Cast<USkeletalMesh>(Options.SkeletalMeshPath.ResolveObject());
		}
		AActor* Actor = GetPreparedCharacterActor();
		if (!Actor || !IsValid(Actor))
		{
			return nullptr;
		}
		const USkeletalMeshComponent* Component = Options.MainMesh.ResolveComponent(*Actor);
		return Component && IsValid(Component) ? Component->GetSkeletalMeshAsset() : nullptr;
	}

	SAnimGenOfflineAddCharacterDialog::FCharacterValidationResult SAnimGenOfflineAddCharacterDialog::GetCharacterValidationResult(ECharacterValidationCheck Check) const
	{
		if ((Check == ECharacterValidationCheck::BackwardsSolve || Check == ECharacterValidationCheck::RigCompatibility) && !Options.bSetupLayeredControlRig)
		{
			return {ECharacterValidationState::NotApplicable, LOCTEXT("RigDisabled", "Control Rig setup is disabled.")};
		}
		if (Check == ECharacterValidationCheck::Retargeters && !SelectedClass.IsValid())
		{
			return {ECharacterValidationState::NotApplicable, LOCTEXT("NoGenerator", "No pose generator is selected.")};
		}
		if (bValidationRefreshQueued || bValidationSourceRefreshQueued ||
			(bInitializing && (bInitializationRestartQueued || InitializationStage <= EInitializationStage::RecommendMainMesh)) ||
			(Options.PreparedCharacter && Options.PreparedCharacter->GetState() == EAnimGenOfflinePreparationState::Pending))
		{
			return {ECharacterValidationState::Checking, LOCTEXT("ValidationPending", "Waiting for character preparation and validation to finish.")};
		}
		USkeletalMesh* Mesh = GetCharacterValidationMesh();
		if (Mesh && Mesh->IsCompiling())
		{
			return {ECharacterValidationState::Checking, LOCTEXT("MeshCompiling", "Waiting for the skeletal mesh to finish compiling.")};
		}
		const bool bValidMesh = Mesh && IsValid(Mesh);
		switch (Check)
		{
		case ECharacterValidationCheck::SkeletalMesh:
			return bValidMesh
				? FCharacterValidationResult{ECharacterValidationState::Passed, LOCTEXT("MeshLoaded", "The selected animation target has a loaded skeletal mesh.")}
				: FCharacterValidationResult{ECharacterValidationState::Failed, LOCTEXT("MeshRequired", "Select an animation target with a valid skeletal mesh.")};
		case ECharacterValidationCheck::Skeleton:
			if (!Mesh || !bValidMesh)
			{
				return {ECharacterValidationState::Unverified, LOCTEXT("SkeletonNeedsMesh", "Select a valid skeletal mesh to check its skeleton and bones.")};
			}
			return IsValid(Mesh->GetSkeleton()) && Mesh->GetRefSkeleton().GetNum() > 0
				? FCharacterValidationResult{ECharacterValidationState::Passed, LOCTEXT("SkeletonValid", "A skeleton is assigned and the mesh contains bones.")}
				: FCharacterValidationResult{ECharacterValidationState::Failed, LOCTEXT("SkeletonRequired", "The mesh needs a valid skeleton and at least one bone.")};
		case ECharacterValidationCheck::AnimationTarget:
			if (Mesh && bValidMesh && IsValid(Mesh->GetSkeleton()) && Mesh->GetRefSkeleton().GetNum() > 0 && IsCharacterSourceReady())
			{
				return {ECharacterValidationState::Passed, LOCTEXT("TargetSupported", "The animation target can receive generated animation.")};
			}
			return {ECharacterValidationState::Failed, GetCharacterSourceStatusText().IsEmpty()
				? LOCTEXT("TargetRequired", "Select a supported animation target.") : GetCharacterSourceStatusText()};
		case ECharacterValidationCheck::BackwardsSolve:
		case ECharacterValidationCheck::RigCompatibility:
		{
			if (!Mesh || !bValidMesh || !IsValid(Mesh->GetSkeleton()) || Mesh->GetRefSkeleton().GetNum() == 0 || !IsCharacterSourceReady())
			{
				return {ECharacterValidationState::Unverified, LOCTEXT("RigNeedsTarget", "Select a valid animation target before checking the rig.")};
			}
			const bool bUseFK = Options.RigSelection == EAnimGenOfflineRigSelection::FK ||
				(bCharacterRigResolved && ResolvedControlRigAssetPath.IsNull());
			if (bUseFK)
			{
				return {ECharacterValidationState::Passed, Check == ECharacterValidationCheck::BackwardsSolve
					? LOCTEXT("FKBackwardsSolve", "FK bone controls support Backwards Solve.")
					: LOCTEXT("FKCompatibility", "FK bone controls are generated from the selected mesh.")};
			}
			const FSoftObjectPath RigPath = Options.RigSelection == EAnimGenOfflineRigSelection::Auto ? ResolvedControlRigAssetPath : Options.ControlRigAssetPath;
			if (!CharacterValidationRig || ValidationMesh.Get() != Mesh || ValidationRevision != InitializationRevision || ValidationRigPath != RigPath)
			{
				const bool bCheckPending = !RigPath.IsNull() && RigPath.ResolveObject();
				const bool bRigLoading = bInitializing && (Options.RigSelection == EAnimGenOfflineRigSelection::Auto || !RigPath.IsNull());
				return {bCheckPending || bRigLoading ? ECharacterValidationState::Checking : ECharacterValidationState::Unverified, CharacterRigStatus.IsEmpty()
					? LOCTEXT("RigNotVerified", "Select a Control Rig and wait for its metadata to be checked.") : CharacterRigStatus};
			}
			const TOptional<bool> Result = Check == ECharacterValidationCheck::BackwardsSolve
				? CharacterValidationRig->GetBackwardsSolveSupport() : CharacterValidationRig->GetHierarchyCompatibility();
			if (!Result.IsSet())
			{
				return {CharacterValidationRig->IsComplete() ? ECharacterValidationState::Unverified : ECharacterValidationState::Checking, CharacterValidationRig->GetError().IsEmpty()
					? LOCTEXT("RigCheckPending", "Rig metadata is being checked. Compile the rig if its metadata remains unavailable.") : CharacterValidationRig->GetError()};
			}
			if (Check == ECharacterValidationCheck::BackwardsSolve)
			{
				return Result.GetValue()
					? FCharacterValidationResult{ECharacterValidationState::Passed, LOCTEXT("BackwardsSolvePresent", "The rig advertises a Backwards Solve event. Its graph behavior has not been tested.")}
					: FCharacterValidationResult{ECharacterValidationState::Failed, LOCTEXT("BackwardsSolveMissing", "The rig's loaded event metadata does not include Backwards Solve.")};
			}
			return Result.GetValue()
				? FCharacterValidationResult{ECharacterValidationState::Passed, LOCTEXT("HierarchyCompatible", "Imported bones overlap with the mesh and their parent chains match. Rig graph behavior has not been tested.")}
				: FCharacterValidationResult{ECharacterValidationState::Failed, CharacterValidationRig->GetError()};
		}
		case ECharacterValidationCheck::Retargeters:
			if (!bRetargetersValidated)
			{
				return {bInitializing ? ECharacterValidationState::Checking : ECharacterValidationState::Unverified,
					LOCTEXT("RetargetersPending", "Waiting for the generation mesh, retargeter assets, and compatibility checks.")};
			}
			if (!RetargeterValidationError.IsEmpty())
			{
				return {ECharacterValidationState::Failed, RetargeterValidationError};
			}
			return {RetargeterValidationState, RetargeterValidationDetail.IsEmpty()
				? LOCTEXT("RetargetUnverified", "Retargeting has not been verified for the selected meshes.") : RetargeterValidationDetail};
		default:
			return {};
		}
	}

	TSharedRef<SWidget> SAnimGenOfflineAddCharacterDialog::MakeCharacterValidationChecklist()
	{
		const ECharacterValidationCheck Checks[] = {ECharacterValidationCheck::SkeletalMesh, ECharacterValidationCheck::Skeleton,
			ECharacterValidationCheck::AnimationTarget, ECharacterValidationCheck::BackwardsSolve, ECharacterValidationCheck::RigCompatibility, ECharacterValidationCheck::Retargeters};
		const FText Labels[] = {LOCTEXT("MeshCheck", "Valid skeletal mesh"), LOCTEXT("SkeletonCheck", "Valid skeleton and bones"),
			LOCTEXT("TargetCheck", "Supported animation target"), LOCTEXT("BackwardsCheck", "Control Rig has backwards solve"),
			LOCTEXT("CompatibilityCheck", "Control rig compatibility"), LOCTEXT("RetargeterCheck", "Retargeting compatibility")};
		const TSharedRef<SVerticalBox> Checklist = SNew(SVerticalBox);
		for (int32 CheckIndex = 0; CheckIndex < UE_ARRAY_COUNT(Checks); ++CheckIndex)
		{
			const ECharacterValidationCheck Check = Checks[CheckIndex];
			Checklist->AddSlot().AutoHeight().Padding(0.0f, 3.0f)
			[
				SNew(SHorizontalBox)
				.ToolTipText_Lambda([this, Check]()
				{
					return GetCharacterValidationResult(Check).Detail;
				})
				+ SHorizontalBox::Slot().AutoWidth().VAlign(VAlign_Center).Padding(0.0f, 0.0f, 8.0f, 0.0f)
				[
					SNew(SBox).WidthOverride(16.0f).HeightOverride(16.0f)
					[
						SNew(SOverlay)
						+ SOverlay::Slot()
						[
							SNew(SSpinningImage).Image(FAppStyle::GetBrush("Icons.Refresh"))
							.Visibility_Lambda([this, Check]()
							{
								return GetCharacterValidationResult(Check).State == ECharacterValidationState::Checking ? EVisibility::Visible : EVisibility::Collapsed;
							})
						]
						+ SOverlay::Slot()
						[
							SNew(SImage)
							.Visibility_Lambda([this, Check]()
							{
								return GetCharacterValidationResult(Check).State == ECharacterValidationState::Checking ? EVisibility::Collapsed : EVisibility::Visible;
							})
							.Image_Lambda([this, Check]()
							{
								switch (GetCharacterValidationResult(Check).State)
								{
								case ECharacterValidationState::Passed:
									return FAppStyle::GetBrush("Icons.SuccessWithColor");
								case ECharacterValidationState::Failed:
									return FAppStyle::GetBrush("Icons.XCircle");
								case ECharacterValidationState::NotApplicable:
									return FAppStyle::GetBrush("Minus");
								default:
									return FAppStyle::GetBrush("Icons.Help");
								}
							})
							.ColorAndOpacity_Lambda([this, Check]()
							{
								return GetCharacterValidationResult(Check).State == ECharacterValidationState::Failed ? FStyleColors::Error : FStyleColors::Foreground;
							})
						]
					]
				]
				+ SHorizontalBox::Slot().FillWidth(1.0f).VAlign(VAlign_Center)
				[
					SNew(STextBlock).Text(Labels[CheckIndex]).AutoWrapText(true)
				]
				+ SHorizontalBox::Slot().AutoWidth().VAlign(VAlign_Center).Padding(8.0f, 0.0f, 0.0f, 0.0f)
				[
					SNew(STextBlock).ColorAndOpacity(FSlateColor::UseSubduedForeground())
					.Text_Lambda([this, Check]()
					{
						switch (GetCharacterValidationResult(Check).State)
						{
						case ECharacterValidationState::Checking:
							return LOCTEXT("Checking", "Checking...");
						case ECharacterValidationState::Passed:
							return LOCTEXT("Passed", "Passed");
						case ECharacterValidationState::Failed:
							return LOCTEXT("Failed", "Failed");
						case ECharacterValidationState::NotApplicable:
							return LOCTEXT("NotApplicable", "Not applicable");
						default:
							return LOCTEXT("Unverified", "Unverified");
						}
					})
				]
			];
		}
		return Checklist;
	}

	bool SAnimGenOfflineAddCharacterDialog::IsCharacterSourceObject(const UObject* Object) const
	{
		const AActor* Actor = GetPreparedCharacterActor();
		const UClass* ActorClass = Options.ActorClassPath.ResolveClass();
		for (const UObject* Outer = Object; Actor && Outer; Outer = Outer->GetOuter())
		{
			for (const AActor* Ancestor = Cast<AActor>(Outer); Ancestor; Ancestor = Ancestor->GetParentActor())
			{
				if (Ancestor == Actor)
				{
					return true;
				}
			}
		}
		return Object && ((Actor && (Object == Actor || Object->IsIn(Actor))) ||
			(ActorClass && (Object == ActorClass || Object->IsIn(ActorClass) ||
				(ActorClass->ClassGeneratedBy && (Object == ActorClass->ClassGeneratedBy || Object->IsIn(ActorClass->ClassGeneratedBy))))));
	}

	bool SAnimGenOfflineAddCharacterDialog::IsCharacterValidationObject(const UObject* Object) const
	{
		if (IsCharacterRetargetObject(Object))
		{
			return true;
		}
		const UObject* SelectedRig = Options.ControlRigAssetPath.ResolveObject();
		const UObject* ResolvedRig = ResolvedControlRigAssetPath.ResolveObject();
		for (const UObject* Outer = Object; Outer; Outer = Outer->GetOuter())
		{
			const UClass* OuterClass = Cast<UClass>(Outer);
			if ((SelectedRig && (Outer == SelectedRig || (OuterClass && OuterClass->ClassGeneratedBy == SelectedRig))) ||
				(ResolvedRig && (Outer == ResolvedRig || (OuterClass && OuterClass->ClassGeneratedBy == ResolvedRig))))
			{
				return true;
			}
		}
		return false;
	}

	bool SAnimGenOfflineAddCharacterDialog::IsCharacterRetargetObject(const UObject* Object) const
	{
		if (!Object)
		{
			return false;
		}
		if (IsCharacterSourceObject(Object))
		{
			return true;
		}
		const USkeletalMesh* Mesh = GetCharacterValidationMesh();
		const UClass* GeneratorClass = SelectedClass.Get();
		const UAnimGenOfflinePoseGenerator* Generator = GeneratorClass ? Cast<UAnimGenOfflinePoseGenerator>(GeneratorClass->GetDefaultObject(false)) : nullptr;
		const USkeletalMesh* GenerationMesh = Generator ? Cast<USkeletalMesh>(Generator->GetGenerationSkeletalMeshPath().ResolveObject()) : nullptr;
		const UIKRetargeter* ForwardRetargeter = Cast<UIKRetargeter>(Options.ForwardRetargeterPath.ResolveObject());
		const UIKRetargeter* ReverseRetargeter = Cast<UIKRetargeter>(Options.ReverseRetargeterPath.ResolveObject());
		const UObject* ObservedObjects[] = {Mesh, Mesh && !Mesh->IsCompiling() ? Mesh->GetSkeleton() : nullptr,
			GenerationMesh && !GenerationMesh->IsCompiling() ? GenerationMesh->GetSkeleton() : nullptr,
			ForwardRetargeter ? ForwardRetargeter->GetIKRig(ERetargetSourceOrTarget::Source) : nullptr,
			ForwardRetargeter ? ForwardRetargeter->GetIKRig(ERetargetSourceOrTarget::Target) : nullptr,
			ReverseRetargeter ? ReverseRetargeter->GetIKRig(ERetargetSourceOrTarget::Source) : nullptr,
			ReverseRetargeter ? ReverseRetargeter->GetIKRig(ERetargetSourceOrTarget::Target) : nullptr,
			GeneratorClass, Generator, GeneratorClass ? GeneratorClass->ClassGeneratedBy : nullptr,
			Generator ? Generator->GetGenerationSkeletalMeshPath().ResolveObject() : nullptr,
			Options.ForwardRetargeterPath.ResolveObject(), Options.ReverseRetargeterPath.ResolveObject()};
		for (const UObject* Outer = Object; Outer; Outer = Outer->GetOuter())
		{
			const UClass* OuterClass = Cast<UClass>(Outer);
			for (const UObject* Observed : ObservedObjects)
			{
				if (Observed && (Observed == Outer || (OuterClass && OuterClass->ClassGeneratedBy == Observed)))
				{
					return true;
				}
				const UIKRigDefinition* ObservedRig = Cast<UIKRigDefinition>(Observed);
				const USkeletalMesh* PreviewMesh = ObservedRig ? ObservedRig->PreviewSkeletalMesh.Get() : nullptr;
				if (PreviewMesh && (Outer == PreviewMesh || (!PreviewMesh->IsCompiling() && Outer == PreviewMesh->GetSkeleton())))
				{
					return true;
				}
			}
		}
		return false;
	}

	void SAnimGenOfflineAddCharacterDialog::QueueCharacterValidationRefresh(UObject* Object)
	{
		if (!bClosing && IsCharacterValidationObject(Object))
		{
			bValidationRefreshQueued = true;
			bValidationSourceRefreshQueued |= IsCharacterSourceObject(Object);
			bRetargetCacheInvalidationQueued |= IsCharacterRetargetObject(Object);
		}
	}

	void SAnimGenOfflineAddCharacterDialog::StartCharacterValidation()
	{
		ValidationPropertyChangedHandle = FCoreUObjectDelegates::OnObjectPropertyChanged.AddSPLambda(this,
			[this](UObject* Object, FPropertyChangedEvent& Event)
			{
				QueueCharacterValidationRefresh(Object);
			});
		ValidationTransactedHandle = FCoreUObjectDelegates::OnObjectTransacted.AddSPLambda(this,
			[this](UObject* Object, const FTransactionObjectEvent& Event)
			{
				QueueCharacterValidationRefresh(Object);
			});
		ValidationObjectsReplacedHandle = FCoreUObjectDelegates::OnObjectsReplaced.AddSPLambda(this,
			[this](const TMap<UObject*, UObject*>& Replacements)
			{
				for (const TPair<UObject*, UObject*>& Replacement : Replacements)
				{
					QueueCharacterValidationRefresh(Replacement.Key);
				}
			});
		if (GEditor)
		{
			ValidationBlueprintCompileHandle = GEditor->OnBlueprintPreCompile().AddSPLambda(this,
				[this](UBlueprint* Blueprint)
				{
					QueueCharacterValidationRefresh(Blueprint);
				});
		}
		ValidationTimer = FTSTicker::GetCoreTicker().AddTicker(FTickerDelegate::CreateSP(this,
			&SAnimGenOfflineAddCharacterDialog::TickCharacterValidation), 0.1f);
	}

	void SAnimGenOfflineAddCharacterDialog::StopCharacterValidation()
	{
		FTSTicker::GetCoreTicker().RemoveTicker(ValidationTimer);
		ValidationTimer.Reset();
		FCoreUObjectDelegates::OnObjectPropertyChanged.Remove(ValidationPropertyChangedHandle);
		FCoreUObjectDelegates::OnObjectTransacted.Remove(ValidationTransactedHandle);
		FCoreUObjectDelegates::OnObjectsReplaced.Remove(ValidationObjectsReplacedHandle);
		if (GEditor)
		{
			GEditor->OnBlueprintPreCompile().Remove(ValidationBlueprintCompileHandle);
		}
		CharacterValidationRig.Reset();
	}

	bool SAnimGenOfflineAddCharacterDialog::TickCharacterValidation(float DeltaTime)
	{
		TRACE_CPUPROFILER_EVENT_SCOPE(AnimGenOffline_CharacterValidationTick);
		if (bClosing)
		{
			return false;
		}
		if (IsGarbageCollecting() || bAddingCharacter || bAdvancingInitialization)
		{
			return true;
		}
		if (bValidationRefreshQueued || bValidationSourceRefreshQueued)
		{
			FAnimGenOfflineRetargetCache* Cache = FAnimGenOfflineModule::GetRetargetCache();
			if (Cache && bRetargetCacheInvalidationQueued)
			{
				Cache->Invalidate(GetCharacterValidationMesh());
				const UClass* GeneratorClass = SelectedClass.Get();
				const UAnimGenOfflinePoseGenerator* Generator = GeneratorClass ? Cast<UAnimGenOfflinePoseGenerator>(GeneratorClass->GetDefaultObject(false)) : nullptr;
				if (Generator)
				{
					Cache->Invalidate(Cast<USkeletalMesh>(Generator->GetGenerationSkeletalMeshPath().ResolveObject()));
				}
			}
			bRetargetCacheInvalidationQueued = false;
			const bool bRefreshSource = bValidationSourceRefreshQueued;
			bValidationRefreshQueued = false;
			bValidationSourceRefreshQueued = false;
			CharacterValidationRig.Reset();
			ValidationRevision = MAX_uint64;
			if (bRefreshSource)
			{
				PrepareCharacterSource();
			}
			else
			{
				RefreshCharacterRigSelection();
			}
		}
		if (bInitializing && (bInitializationRestartQueued || InitializationStage <= EInitializationStage::RecommendMainMesh))
		{
			CharacterValidationRig.Reset();
			ValidationRevision = MAX_uint64;
			return true;
		}
		USkeletalMesh* Mesh = GetCharacterValidationMesh();
		const FSoftObjectPath RigPath = Options.bSetupLayeredControlRig && Options.RigSelection != EAnimGenOfflineRigSelection::FK
			? (Options.RigSelection == EAnimGenOfflineRigSelection::Auto ? ResolvedControlRigAssetPath : Options.ControlRigAssetPath) : FSoftObjectPath();
		UObject* RigAsset = RigPath.ResolveObject();
		if (Mesh != ValidationMesh.Get() || RigAsset != ValidationRigAsset.Get() || RigPath != ValidationRigPath || ValidationRevision != InitializationRevision)
		{
			CharacterValidationRig.Reset();
			ValidationMesh = Mesh;
			ValidationRigAsset = RigAsset;
			ValidationRigPath = RigPath;
			ValidationRevision = InitializationRevision;
		}
		if (Mesh && IsValid(Mesh) && RigAsset && IsValid(RigAsset) && !Mesh->IsCompiling())
		{
			const TSharedPtr<FAnimGenOfflineControlRigCompatibilityValidator> ResolvedValidator = InitializationRigResolver
				? InitializationRigResolver->GetResolvedValidator() : nullptr;
			if (ResolvedValidator && ResolvedValidator->MatchesInputs(*RigAsset, *Mesh))
			{
				CharacterValidationRig = ResolvedValidator;
			}
			else if (!CharacterValidationRig && (!InitializationRigResolver || InitializationRigResolver->IsComplete()))
			{
				CharacterValidationRig = MakeShared<FAnimGenOfflineControlRigCompatibilityValidator>(*RigAsset, *Mesh, true);
			}
		}
		if (CharacterValidationRig)
		{
			CharacterValidationRig->Tick();
			if (CharacterValidationRig->IsInvalidated())
			{
				bValidationRefreshQueued = true;
			}
		}
		return true;
	}
}

#undef LOCTEXT_NAMESPACE
