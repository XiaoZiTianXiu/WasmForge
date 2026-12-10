// Copyright Epic Games, Inc. All Rights Reserved.
// Use of this file is governed by the Unreal Engine End User License Agreement in LICENSE.txt (https://www.unrealengine.com/eula), unless a custom license from Epic governs your use.

#include "CrossRig/RigMapperPoseAuthoringDriver.h"

#include "Animation/PoseAsset.h"

#include "AdvancedPreviewScene.h"
#include "Animation/AnimBlueprint.h"
#include "Animation/AnimSequence.h"
#include "Animation/DebugSkelMeshComponent.h"
#include "Animation/Skeleton.h"
#include "AnimPreviewInstance.h"
#include "ControlRig.h"
#include "ControlRigAssetReference.h"
#include "ControlRigObjectBinding.h"
#include "CrossRig/RigMapperPoseAuthoringAnimInstance.h"
#include "CrossRig/RigMapperPoseAuthoringTypes.h"
#include "CrossRig/RigMapperPoseCapture.h"
#include "CrossRig/RigMapperRigDescriptorBuilder.h"
#include "Engine/SkeletalMesh.h"
#include "RigMapperAssetAccess.h"
#include "Rigs/RigHierarchy.h"
#include "Rigs/RigHierarchyElements.h"
#include "UObject/ObjectPtr.h"
#include "UObject/UObjectGlobals.h"

namespace UE::RigMapper::PoseAuthoring::Private
{
	const FRigMapperAuthoringChannel* FindChannel(const TArray<FRigMapperAuthoringChannel>& InChannels, const FString& InName)
	{
		return InChannels.FindByPredicate([&InName](const FRigMapperAuthoringChannel& Channel)
		{
			return Channel.Name.Equals(InName, ESearchCase::CaseSensitive);
		});
	}

	bool ExpandValue(const FRigControlValue& InValue, ERigControlType InType, TArray<double>& OutValues)
	{
		OutValues.Reset();
		switch (InType)
		{
		case ERigControlType::Float:
		case ERigControlType::ScaleFloat:
			OutValues.Add(InValue.Get<float>());
			break;
		case ERigControlType::Vector2D:
		case ERigControlType::Position:
		case ERigControlType::Scale:
		case ERigControlType::Rotator:
		{
			const FVector3f Value = InValue.Get<FVector3f>();
			OutValues.Add(Value.X);
			OutValues.Add(Value.Y);
			if (InType != ERigControlType::Vector2D)
			{
				OutValues.Add(Value.Z);
			}
			break;
		}
		case ERigControlType::EulerTransform:
		{
			const FRigControlValue::FEulerTransform_Float Value = InValue.Get<FRigControlValue::FEulerTransform_Float>();
			OutValues.Append({Value.TranslationX, Value.TranslationY, Value.TranslationZ,
				Value.RotationRoll, Value.RotationPitch, Value.RotationYaw, Value.ScaleX, Value.ScaleY, Value.ScaleZ});
			break;
		}
		case ERigControlType::Transform:
		case ERigControlType::TransformNoScale:
		{
			const FTransform Value = InValue.GetAsTransform(InType, ERigControlAxis::X);
			const FVector Translation = Value.GetTranslation();
			const FRotator Rotation = Value.Rotator();
			const FVector Scale = Value.GetScale3D();
			OutValues.Append({Translation.X, Translation.Y, Translation.Z, Rotation.Roll, Rotation.Pitch, Rotation.Yaw});
			if (InType != ERigControlType::TransformNoScale)
			{
				OutValues.Append({Scale.X, Scale.Y, Scale.Z});
			}
			break;
		}
		default:
			// Discrete controls require discrete widgets; a continuous slider must not silently round them.
			return false;
		}
		return true;
	}

	int32 GetLimitIndex(ERigControlType InType, int32 InChannelIndex)
	{
		if ((InType == ERigControlType::Transform || InType == ERigControlType::TransformNoScale
			|| InType == ERigControlType::EulerTransform) && InChannelIndex >= 3 && InChannelIndex <= 5)
		{
			// Transform limits use Pitch/Yaw/Roll, unlike the capture's Roll/Pitch/Yaw channel order.
			return InChannelIndex == 3 ? 5 : InChannelIndex - 1;
		}
		return InChannelIndex;
	}

	double ClampToEnabledLimit(double InValue, ERigControlType InType, int32 InChannelIndex,
		const TArray<FRigControlLimitEnabled>& InLimits, const TArray<double>& InMinValues, const TArray<double>& InMaxValues)
	{
		const int32 LimitIndex = GetLimitIndex(InType, InChannelIndex);
		if (!InLimits.IsValidIndex(LimitIndex) || !InMinValues.IsValidIndex(InChannelIndex) || !InMaxValues.IsValidIndex(InChannelIndex))
		{
			return InValue;
		}
		double Value = InValue;
		if (InLimits[LimitIndex].bMinimum && Value < InMinValues[InChannelIndex])
		{
			Value = InMinValues[InChannelIndex];
		}
		if (InLimits[LimitIndex].bMaximum && Value > InMaxValues[InChannelIndex])
		{
			Value = InMaxValues[InChannelIndex];
		}
		return Value;
	}

	FRigControlValue PackValue(const TArray<double>& InValues, ERigControlType InType, const FRigControlValue& InPrevious)
	{
		FRigControlValue Result = InPrevious;
		switch (InType)
		{
		case ERigControlType::Float:
		case ERigControlType::ScaleFloat:
			Result.Set<float>(static_cast<float>(InValues[0]));
			break;
		case ERigControlType::Vector2D:
		case ERigControlType::Position:
		case ERigControlType::Scale:
		case ERigControlType::Rotator:
		{
			FVector3f Value = InPrevious.Get<FVector3f>();
			Value.X = static_cast<float>(InValues[0]);
			Value.Y = static_cast<float>(InValues[1]);
			if (InValues.Num() == 3)
			{
				Value.Z = static_cast<float>(InValues[2]);
			}
			Result.Set<FVector3f>(Value);
			break;
		}
		case ERigControlType::EulerTransform:
		{
			FRigControlValue::FEulerTransform_Float Value;
			Value.TranslationX = static_cast<float>(InValues[0]);
			Value.TranslationY = static_cast<float>(InValues[1]);
			Value.TranslationZ = static_cast<float>(InValues[2]);
			Value.RotationRoll = static_cast<float>(InValues[3]);
			Value.RotationPitch = static_cast<float>(InValues[4]);
			Value.RotationYaw = static_cast<float>(InValues[5]);
			Value.ScaleX = static_cast<float>(InValues[6]);
			Value.ScaleY = static_cast<float>(InValues[7]);
			Value.ScaleZ = static_cast<float>(InValues[8]);
			Result.Set<FRigControlValue::FEulerTransform_Float>(Value);
			break;
		}
		case ERigControlType::Transform:
		case ERigControlType::TransformNoScale:
		{
			const FVector Translation(InValues[0], InValues[1], InValues[2]);
			// FRotator constructor is Pitch/Yaw/Roll; captured scalar order is Roll/Pitch/Yaw.
			const FRotator Rotation(InValues[4], InValues[5], InValues[3]);
			const FVector Scale = InValues.Num() == 9 ? FVector(InValues[6], InValues[7], InValues[8]) : FVector::OneVector;
			const FTransform Transform(Rotation, Translation, Scale);
			Result.SetFromTransform(Transform, InType, ERigControlAxis::X);
			break;
		}
		default:
			checkNoEntry();
			break;
		}
		return Result;
	}

	struct FCaseSensitiveChannelKeyFuncs : TDefaultMapKeyFuncs<FString, int32, false>
	{
		static FORCEINLINE bool Matches(KeyInitType A, KeyInitType B)
		{
			return A.Equals(B, ESearchCase::CaseSensitive);
		}
		static FORCEINLINE uint32 GetKeyHash(KeyInitType Key)
		{
			return GetTypeHash(Key);
		}
	};

	using FChannelIndexMap = TMap<FString, int32, FDefaultSetAllocator, FCaseSensitiveChannelKeyFuncs>;

	static FChannelIndexMap BuildChannelIndex(const TArray<FRigMapperAuthoringChannel>& InChannels)
	{
		FChannelIndexMap Index;
		Index.Reserve(InChannels.Num());
		for (int32 ChannelIndex = 0; ChannelIndex < InChannels.Num(); ++ChannelIndex)
		{
			Index.Add(InChannels[ChannelIndex].Name, ChannelIndex);
		}
		return Index;
	}

	bool ValidateChannels(const TArray<FRigMapperAuthoringChannel>& InChannels,
		const TArray<FRigMapperAuthoringChannel>& InKnownChannels, FString& OutError)
	{
		const FChannelIndexMap KnownIndex = BuildChannelIndex(InKnownChannels);
		TSet<FName> SeenNames;
		for (const FRigMapperAuthoringChannel& Channel : InChannels)
		{
			if (Channel.Name.IsEmpty() || !FMath::IsFinite(Channel.Value) || FMath::Abs(Channel.Value) > MAX_flt)
			{
				OutError = FString::Printf(TEXT("Channel '%s' has an invalid name or non-finite/out-of-float-range value."), *Channel.Name);
				return false;
			}
			const FName EngineName(*Channel.Name);
			if (SeenNames.Contains(EngineName))
			{
				OutError = FString::Printf(TEXT("Duplicate or case-colliding channel '%s'."), *Channel.Name);
				return false;
			}
			SeenNames.Add(EngineName);
			if (!KnownIndex.Contains(Channel.Name))
			{
				OutError = FString::Printf(TEXT("Unknown channel '%s'; names must match the configured rig exactly, including case."), *Channel.Name);
				return false;
			}
		}
		return true;
	}

	void AddChannel(FRigMapperAuthoringSide& InOutSide, const FString& InName, const FString& InOrigin, double InValue)
	{
		// Curve names are FNames and case-insensitive: 'jaw_open' from metadata and 'Jaw_Open' from
		// a pose asset are the same engine curve. Merge them, or ValidateChannels rejects the side.
		if (InOutSide.Channels.FindByPredicate([&InName](const FRigMapperAuthoringChannel& InChannel)
		{
			return InChannel.Name.Equals(InName, ESearchCase::IgnoreCase);
		}))
		{
			return;
		}
		FRigMapperAuthoringChannel& Channel = InOutSide.Channels.AddDefaulted_GetRef();
		Channel.Name = InName;
		Channel.Origin = InOrigin;
		Channel.Value = InValue;
		Channel.NeutralValue = InValue;
		Channel.SliderMin = FMath::Min(0.0, InValue);
		Channel.SliderMax = FMath::Max(1.0, InValue);
		InOutSide.Neutral.SetValue(InName, InValue);
	}

	void EvaluateComponent(UDebugSkelMeshComponent& InComponent)
	{
		InComponent.TickAnimation(0.0f, false);
		InComponent.RefreshBoneTransforms();
		InComponent.UpdateBounds();
		InComponent.MarkRenderTransformDirty();
		InComponent.MarkRenderDynamicDataDirty();
	}
}

bool UE::RigMapper::PoseAuthoring::GatherControlChannels(
	URigHierarchy& InHierarchy, FRigMapperAuthoringSide& OutSide, FString& OutWarning)
{
	using namespace Private;
	OutSide.Channels.Reset();
	OutSide.Neutral.Reset();
	OutSide.Neutral.Provider = ERigMapperPoseCaptureProvider::ControlRigControls;
	int32 ExcludedCount = 0;
	int32 ClampedCount = 0;
	TSet<FName> ExpandedNames;
	for (const FRigControlElement* Control : InHierarchy.GetControlElements())
	{
		if (!InHierarchy.IsAnimatable(Control))
		{
			++ExcludedCount;
			continue;
		}
		const FRigControlSettings Settings = InHierarchy.GetControlSettings(Control->GetKey());
		TArray<double> Values;
		if (!ExpandValue(InHierarchy.GetControlValue(Control->GetKey()), Settings.ControlType, Values))
		{
			++ExcludedCount;
			continue;
		}
		TArray<FString> Names;
		FRigMapperRigDescriptorBuilder::AppendControlChannelNames(Control->GetFName().ToString(), Settings.ControlType, Names);
		TArray<double> MinValues;
		TArray<double> MaxValues;
		ExpandValue(Settings.MinimumValue, Settings.ControlType, MinValues);
		ExpandValue(Settings.MaximumValue, Settings.ControlType, MaxValues);
		for (int32 Index = 0; Index < Names.Num(); ++Index)
		{
			const FName ExpandedName(*Names[Index]);
			if (ExpandedNames.Contains(ExpandedName))
			{
				OutWarning = FString::Printf(TEXT("Control channel '%s' collides with another expanded channel."), *Names[Index]);
				OutSide.Channels.Reset();
				OutSide.Neutral.Reset();
				return false;
			}
			ExpandedNames.Add(ExpandedName);
			const double Clamped = ClampToEnabledLimit(Values[Index], Settings.ControlType, Index,
				Settings.LimitEnabled, MinValues, MaxValues);
			if (!FMath::IsNearlyEqual(Clamped, Values[Index]))
			{
				++ClampedCount;
			}
			AddChannel(OutSide, Names[Index], TEXT("Control Rig"), Clamped);
			FRigMapperAuthoringChannel& Channel = OutSide.Channels.Last();
			Channel.SliderMin = FMath::Min(-1.0, Clamped);
			Channel.SliderMax = FMath::Max(1.0, Clamped);
			const int32 LimitIndex = GetLimitIndex(Settings.ControlType, Index);
			if (Settings.LimitEnabled.IsValidIndex(LimitIndex))
			{
				if (Settings.LimitEnabled[LimitIndex].bMinimum)
				{
					Channel.SliderMin = MinValues[Index];
				}
				if (Settings.LimitEnabled[LimitIndex].bMaximum)
				{
					Channel.SliderMax = MaxValues[Index];
				}
			}
		}
	}
	TArray<FString> WarningParts;
	if (ExcludedCount > 0)
	{
		WarningParts.Add(FString::Printf(TEXT("Excluded %d read-only, proxy, visual, discrete (Bool/Integer), or unsupported controls."),
			ExcludedCount));
	}
	if (ClampedCount > 0)
	{
		WarningParts.Add(FString::Printf(
			TEXT("%d control value(s) were outside enabled limits and were clamped. The rest pose is still usable."),
			ClampedCount));
	}
	OutWarning = FString::Join(WarningParts, TEXT(" "));
	OutSide.Neutral.CapturedAtUtc = FDateTime::UtcNow();
	return !OutSide.Channels.IsEmpty();
}

bool UE::RigMapper::PoseAuthoring::ApplyControlChannels(
	URigHierarchy& InHierarchy, FRigMapperAuthoringSide& InOutSide, FString& OutError)
{
	using namespace Private;
	FRigMapperAuthoringSide Known;
	FString Warning;
	if (!GatherControlChannels(InHierarchy, Known, Warning))
	{
		OutError = Warning.IsEmpty() ? TEXT("The hierarchy has no supported editable controls.") : Warning;
		return false;
	}
	if (!ValidateChannels(InOutSide.Channels, Known.Channels, OutError))
	{
		return false;
	}

	const FChannelIndexMap SideIndex = BuildChannelIndex(InOutSide.Channels);
	TArray<TPair<FRigElementKey, FRigControlValue>> Pending;
	for (const FRigControlElement* Control : InHierarchy.GetControlElements())
	{
		if (!InHierarchy.IsAnimatable(Control))
		{
			continue;
		}
		const FRigControlSettings Settings = InHierarchy.GetControlSettings(Control->GetKey());
		const FRigControlValue Previous = InHierarchy.GetControlValue(Control->GetKey());
		TArray<double> Values;
		if (!ExpandValue(Previous, Settings.ControlType, Values))
		{
			continue;
		}
		TArray<FString> Names;
		FRigMapperRigDescriptorBuilder::AppendControlChannelNames(Control->GetFName().ToString(), Settings.ControlType, Names);
		TArray<double> MinValues;
		TArray<double> MaxValues;
		ExpandValue(Settings.MinimumValue, Settings.ControlType, MinValues);
		ExpandValue(Settings.MaximumValue, Settings.ControlType, MaxValues);
		bool bChanged = false;
		for (int32 Index = 0; Index < Names.Num(); ++Index)
		{
			if (SideIndex.Contains(Names[Index]))
			{
				// Face Board rest poses are often slightly outside LimitEnabled. Clamping keeps the
				// session usable; rejecting would make every such rig look incompatible at Start Posing.
				// The effective value is written back after packing so sliders, session and examples
				// match what the rig actually received (ApplyLimits may differ from the channel clamp).
				bChanged = true;
			}
		}
		if (bChanged)
		{
			for (int32 Index = 0; Index < Names.Num(); ++Index)
			{
				if (const int32* ChannelIndex = SideIndex.Find(Names[Index]))
				{
					Values[Index] = ClampToEnabledLimit(InOutSide.Channels[*ChannelIndex].Value, Settings.ControlType, Index,
						Settings.LimitEnabled, MinValues, MaxValues);
				}
			}
			const FRigControlValue Packed = PackValue(Values, Settings.ControlType, Previous);
			FRigControlValue Limited = Packed;
			Limited.ApplyLimits(Settings.LimitEnabled, Settings.ControlType, Settings.MinimumValue, Settings.MaximumValue);
			TArray<double> PackedValues;
			TArray<double> LimitedValues;
			ExpandValue(Packed, Settings.ControlType, PackedValues);
			ExpandValue(Limited, Settings.ControlType, LimitedValues);
			bool bUseLimited = false;
			for (int32 Index = 0; Index < PackedValues.Num(); ++Index)
			{
				if (!FMath::IsFinite(PackedValues[Index]) || !FMath::IsFinite(LimitedValues[Index]))
				{
					OutError = FString::Printf(TEXT("'%s' cannot be represented without applying the rig's limits."), *Names[Index]);
					return false;
				}
				if (!FMath::IsNearlyEqual(PackedValues[Index], LimitedValues[Index], 0.00001))
				{
					bUseLimited = true;
				}
			}
			const TArray<double>& Effective = bUseLimited ? LimitedValues : PackedValues;
			for (int32 Index = 0; Index < Names.Num() && Index < Effective.Num(); ++Index)
			{
				if (const int32* ChannelIndex = SideIndex.Find(Names[Index]))
				{
					InOutSide.Channels[*ChannelIndex].Value = Effective[Index];
				}
			}
			Pending.Emplace(Control->GetKey(), bUseLimited ? Limited : Packed);
		}
	}
	// All names, values, control types and limits are checked before any hierarchy value is changed.
	for (const TPair<FRigElementKey, FRigControlValue>& Change : Pending)
	{
		InHierarchy.SetControlValue(Change.Key, Change.Value);
	}
	OutError.Reset();
	return true;
}

struct FRigMapperPoseAuthoringDriver::FState
{
	FAdvancedPreviewScene* Scene = nullptr;
	TObjectPtr<UDebugSkelMeshComponent> Component = nullptr;
	TObjectPtr<UControlRig> ControlRig = nullptr;
	TObjectPtr<UAnimSequence> Animation = nullptr;
	TObjectPtr<UPoseAsset> PoseAsset = nullptr;
	FRigMapperAuthoringSide Baseline;
	FRigMapperPoseSnapshot RestPose;
	// Retain explicit neutral overrides for previously driven curves even after they leave the sample inventory.
	FRigMapperPoseSnapshot DrivenCurveNeutrals;
	FString Warning;

	~FState()
	{
		if (Scene && Component)
		{
			Scene->RemoveComponent(Component);
			Component->DestroyComponent();
		}
	}
};

FRigMapperPoseAuthoringDriver::FRigMapperPoseAuthoringDriver() = default;
FRigMapperPoseAuthoringDriver::~FRigMapperPoseAuthoringDriver() = default;

void FRigMapperPoseAuthoringDriver::AddReferencedObjects(FReferenceCollector& Collector)
{
	if (State)
	{
		Collector.AddReferencedObject(State->Component);
		Collector.AddReferencedObject(State->ControlRig);
		Collector.AddReferencedObject(State->Animation);
		Collector.AddReferencedObject(State->PoseAsset);
	}
}

FString FRigMapperPoseAuthoringDriver::GetReferencerName() const
{
	return TEXT("FRigMapperPoseAuthoringDriver");
}

UDebugSkelMeshComponent* FRigMapperPoseAuthoringDriver::GetComponent() const
{
	return State ? State->Component.Get() : nullptr;
}

UControlRig* FRigMapperPoseAuthoringDriver::GetControlRig() const
{
	return State ? State->ControlRig.Get() : nullptr;
}

FString FRigMapperPoseAuthoringDriver::GetSetupWarning() const
{
	return State ? State->Warning : FString();
}

bool FRigMapperPoseAuthoringDriver::Initialize(FAdvancedPreviewScene& InScene,
	const FRigMapperAuthoringRigSettings& InSettings, FRigMapperAuthoringSide& OutSide, FString& OutError)
{
	using namespace UE::RigMapper::PoseAuthoring;
	using namespace UE::RigMapper::PoseAuthoring::Private;
	check(IsInGameThread());
	// The settings can come from a script or a session file, so each asset is loaded only if the user can see it.
	USkeletalMesh* Mesh = UE::RigMapper::AssetAccess::LoadVisibleAsset<USkeletalMesh>(InSettings.Mesh);
	if (!Mesh || !Mesh->GetSkeleton() || Mesh->GetRefSkeleton().GetNum() == 0)
	{
		OutError = TEXT("Choose a skeletal mesh with a skeleton and at least one bone.");
		return false;
	}
	if (!FMath::IsFinite(InSettings.TimeSeconds))
	{
		OutError = TEXT("Animation sample time must be finite.");
		return false;
	}
	UPoseAsset* DeformationPoseAsset = nullptr;
	if (!InSettings.PoseAsset.IsNull())
	{
		DeformationPoseAsset = UE::RigMapper::AssetAccess::LoadVisibleAsset<UPoseAsset>(InSettings.PoseAsset);
		if (!DeformationPoseAsset || !DeformationPoseAsset->GetSkeleton()
			|| !Mesh->GetSkeleton()->IsCompatibleForEditor(DeformationPoseAsset->GetSkeleton()))
		{
			OutError = TEXT("Choose a deformation PoseAsset compatible with the mesh skeleton.");
			return false;
		}
		if (InSettings.Provider == ERigMapperAuthoringProvider::AnimationFrame)
		{
			OutError = TEXT("PoseAsset deformation currently supports Raw or Control Curves. Use those providers for this rig.");
			return false;
		}
		if (!InSettings.PostProcessAnimBlueprint.IsNull())
		{
			OutError = TEXT("Choose a PoseAsset or a post-process AnimBlueprint, not both; applying both could deform the face twice.");
			return false;
		}
	}
	TSubclassOf<UAnimInstance> PostProcessClass;
	if (!InSettings.PostProcessAnimBlueprint.IsNull())
	{
		UObject* Asset = UE::RigMapper::AssetAccess::LoadVisibleAsset(InSettings.PostProcessAnimBlueprint);
		if (const UAnimBlueprint* Blueprint = Cast<UAnimBlueprint>(Asset))
		{
			PostProcessClass = Blueprint->GeneratedClass;
		}
		else
		{
			PostProcessClass = Cast<UClass>(Asset);
		}
		if (!PostProcessClass || PostProcessClass->HasAnyClassFlags(CLASS_Abstract))
		{
			OutError = TEXT("The post-process AnimBlueprint must be compiled and concrete.");
			return false;
		}
	}

	// The temporary driver owns all partially constructed objects; failure leaves this driver and OutSide unchanged.
	FRigMapperPoseAuthoringDriver Candidate;
	Candidate.State = MakeUnique<FState>();
	FState& NewState = *Candidate.State;
	NewState.Baseline.Settings = InSettings;
	NewState.PoseAsset = DeformationPoseAsset;
	NewState.Component = NewObject<UDebugSkelMeshComponent>(GetTransientPackage(), NAME_None, RF_Transient);
	NewState.Component->SetSkeletalMesh(Mesh);
	NewState.Component->SetComponentTickEnabled(false);
	NewState.Component->VisibilityBasedAnimTickOption = EVisibilityBasedAnimTickOption::AlwaysTickPoseAndRefreshBones;
	if (PostProcessClass)
	{
		NewState.Component->SetOverridePostProcessAnimBP(PostProcessClass, false);
	}
	// Runs exactly what the settings name: an empty post-process field means none, not the mesh's own.
	NewState.Component->SetDisablePostProcessBlueprint(DeformationPoseAsset != nullptr || !PostProcessClass);
	NewState.Scene = &InScene;
	InScene.AddComponent(NewState.Component, FTransform::Identity);
	NewState.Component->InitAnim(true);

	FControlRigAssetStrongReference RigAsset;
	if (!InSettings.ControlRig.IsNull())
	{
		RigAsset = FControlRigAssetStrongReference(UE::RigMapper::AssetAccess::LoadVisibleAsset(InSettings.ControlRig));
		if (!RigAsset.IsValid())
		{
			OutError = TEXT("The selected Control Rig could not be loaded or is not compiled.");
			return false;
		}
	}
	else if (InSettings.Provider != ERigMapperAuthoringProvider::AnimationFrame)
	{
		RigAsset = FControlRigAssetStrongReference(Mesh->GetDefaultAnimatingRig().LoadSynchronous());
	}

	if (InSettings.Provider == ERigMapperAuthoringProvider::ControlCurves)
	{
		if (!RigAsset.IsValid() || !RigAsset.GetRigClass() || RigAsset.GetRigClass()->HasAnyClassFlags(CLASS_Abstract))
		{
			OutError = TEXT("Select a compiled Control Rig, or choose a mesh with a default animating rig.");
			return false;
		}
		NewState.ControlRig = RigAsset.CreateInstance(NewState.Component, NAME_None, RF_Transient);
		if (!NewState.ControlRig)
		{
			OutError = TEXT("Could not create an independent Control Rig instance.");
			return false;
		}
		NewState.ControlRig->SetObjectBinding(MakeShared<FControlRigObjectBinding>());
		NewState.ControlRig->GetObjectBinding()->BindToObject(NewState.Component);
		// Initialize copies VM work memory from the asset/CDO into this instance's execution context.
		NewState.ControlRig->Initialize(true);
		NewState.ControlRig->RequestInit();
		NewState.Component->SetAnimInstanceClass(URigMapperPoseAuthoringAnimInstance::StaticClass());
		URigMapperPoseAuthoringAnimInstance* Instance = Cast<URigMapperPoseAuthoringAnimInstance>(NewState.Component->GetAnimInstance());
		if (!Instance)
		{
			OutError = TEXT("Could not create the independent Control Rig animation instance.");
			return false;
		}
		Instance->SetControlRig(NewState.ControlRig, NewState.PoseAsset);
		EvaluateComponent(*NewState.Component);
		if (!NewState.ControlRig->GetHierarchy()
			|| !GatherControlChannels(*NewState.ControlRig->GetHierarchy(), NewState.Baseline, NewState.Warning))
		{
			OutError = NewState.Warning.IsEmpty()
				? TEXT("The rig has no supported editable animation controls. Bool, Integer, proxy and visual controls are excluded.")
				: NewState.Warning;
			return false;
		}
	}
	else if (InSettings.Provider == ERigMapperAuthoringProvider::RawCurves)
	{
		NewState.Component->EnablePreview(true, NewState.PoseAsset);
		EvaluateComponent(*NewState.Component);
		FRigMapperPoseSnapshot Evaluated;
		FString CaptureError;
		FRigMapperPoseCapture::CaptureFromComponentCurves(NewState.Component, Evaluated, CaptureError);
		FRigMapperRigDescriptorBuilder::FOptions Options;
		Options.bIncludeBones = false;
		Options.bIncludeControlRigElements = false;
		const FRigMapperRigDescriptor Descriptor = FRigMapperRigDescriptorBuilder::BuildDescriptor(Mesh, Options);
		for (const FRigMapperRigElement& Element : Descriptor.Elements)
		{
			const FRigMapperPoseValue* Value = Evaluated.FindValue(Element.Name);
			// Declared curve metadata has an engine default of zero; absent undeclared curves are never synthesized.
			AddChannel(NewState.Baseline, Element.Name, TEXT("Curve metadata"), Value ? Value->Value : 0.0);
		}
		if (URigHierarchy* Hierarchy = RigAsset.IsValid() ? RigAsset.GetDefaultHierarchy() : nullptr)
		{
			for (const FRigCurveElement* Curve : Hierarchy->GetCurveElements())
			{
				const FString Name = Curve->GetFName().ToString();
				const FRigMapperPoseValue* Value = Evaluated.FindValue(Name);
				AddChannel(NewState.Baseline, Name, TEXT("Rig curve"), Value ? Value->Value : Hierarchy->GetCurveValue(Curve->GetKey()));
			}
		}
		if (NewState.PoseAsset)
		{
			for (const FName& PoseName : NewState.PoseAsset->GetPoseFNames())
			{
				AddChannel(NewState.Baseline, PoseName.ToString(), TEXT("PoseAsset weight"), 0.0);
			}
		}
		NewState.Baseline.Neutral.Provider = ERigMapperPoseCaptureProvider::Curves;
		NewState.Warning = FString::Printf(
			TEXT("%d declared raw curves. Metadata does not prove a deformation path; verify a known expression on this mesh. %s"),
			NewState.Baseline.Channels.Num(),
			// Decide by what was selected: the engine still creates the mesh's own post-process instance
			// when it is disabled, so an existing instance alone does not mean it runs.
			NewState.PoseAsset ? TEXT("Explicit PoseAsset deformation is active.")
				: !PostProcessClass ? TEXT("No post-process AnimBlueprint is selected; RigLogic meshes need one to deform.")
				: NewState.Component->GetPostProcessInstance() ? TEXT("A post-process instance is active.")
				: TEXT("The selected post-process AnimBlueprint did not create an instance; check that it is compatible with this mesh."));
	}
	else if (InSettings.Provider == ERigMapperAuthoringProvider::AnimationFrame)
	{
		NewState.Animation = UE::RigMapper::AssetAccess::LoadVisibleAsset<UAnimSequence>(InSettings.Animation);
		if (!NewState.Animation || !NewState.Animation->GetSkeleton()
			|| !Mesh->GetSkeleton()->IsCompatibleForEditor(NewState.Animation->GetSkeleton()))
		{
			OutError = TEXT("Choose an Animation Sequence compatible with the selected mesh skeleton.");
			return false;
		}
		// Record mesh rest before assigning animation. A sampled expression is never a neutral pose.
		NewState.Component->EnablePreview(true, nullptr);
		EvaluateComponent(*NewState.Component);
		FString RestCaptureError;
		FRigMapperPoseCapture::CaptureFromComponentCurves(NewState.Component, NewState.RestPose, RestCaptureError);
		NewState.Component->EnablePreview(true, NewState.Animation);
		FRigMapperAuthoringSide Sampled = NewState.Baseline;
		if (!Candidate.SampleAnimation(InSettings.TimeSeconds, Sampled, OutError))
		{
			return false;
		}
		NewState.Baseline = MoveTemp(Sampled);
	}
	else
	{
		OutError = TEXT("Unsupported authoring provider.");
		return false;
	}
	if (NewState.Baseline.Channels.IsEmpty())
	{
		OutError = TEXT("No channels were found for this mesh/provider. Select a matching rig or an animation containing curves.");
		return false;
	}
	if (!Candidate.ApplyPose(NewState.Baseline, OutError))
	{
		return false;
	}
	// Control Curves apply writes back packed/limited values that can differ from the gathered
	// neutral. The applied pose is the neutral, or the rig looks posed before the user edits.
	// Other providers keep their captured rest neutrals (Animation Frame sampled ≠ rest).
	if (InSettings.Provider == ERigMapperAuthoringProvider::ControlCurves)
	{
		for (FRigMapperAuthoringChannel& Channel : NewState.Baseline.Channels)
		{
			Channel.NeutralValue = Channel.Value;
			NewState.Baseline.Neutral.SetValue(Channel.Name, Channel.Value);
		}
	}
	NewState.Baseline.Neutral.CapturedAtUtc = FDateTime::UtcNow();
	OutSide = NewState.Baseline;
	Swap(State, Candidate.State);
	OutError.Reset();
	return true;
}

bool FRigMapperPoseAuthoringDriver::ApplyPose(FRigMapperAuthoringSide& InOutSide, FString& OutError)
{
	using namespace UE::RigMapper::PoseAuthoring;
	using namespace UE::RigMapper::PoseAuthoring::Private;
	check(IsInGameThread());
	if (!State || !State->Component)
	{
		OutError = TEXT("Configure a mesh before applying a pose.");
		return false;
	}
	if (InOutSide.Settings.Provider != State->Baseline.Settings.Provider || InOutSide.Settings.Mesh != State->Baseline.Settings.Mesh
		|| InOutSide.Settings.ControlRig != State->Baseline.Settings.ControlRig
		|| InOutSide.Settings.Animation != State->Baseline.Settings.Animation
		|| InOutSide.Settings.PostProcessAnimBlueprint != State->Baseline.Settings.PostProcessAnimBlueprint
		|| InOutSide.Settings.PoseAsset != State->Baseline.Settings.PoseAsset)
	{
		OutError = TEXT("Provider or assets changed; configure a new driver before posing.");
		return false;
	}
	if (!ValidateChannels(InOutSide.Channels, State->Baseline.Channels, OutError))
	{
		return false;
	}
	if (State->ControlRig)
	{
		// The hierarchy was validated in Initialize, but a re-initialized rig can lose it later.
		URigHierarchy* Hierarchy = State->ControlRig->GetHierarchy();
		if (Hierarchy == nullptr)
		{
			OutError = TEXT("The ControlRig has no hierarchy; configure the rig again.");
			return false;
		}
		if (!ApplyControlChannels(*Hierarchy, InOutSide, OutError))
		{
			return false;
		}
	}
	else
	{
		UAnimPreviewInstance* Instance = State->Component->PreviewInstance;
		if (!Instance || State->Component->GetAnimInstance() != Instance)
		{
			OutError = TEXT("The curve preview animation instance is unavailable.");
			return false;
		}
		if (InOutSide.Settings.Provider == ERigMapperAuthoringProvider::AnimationFrame)
		{
			if (InOutSide.Settings.TimeSeconds != State->Baseline.Settings.TimeSeconds)
			{
				OutError = TEXT("Sample the requested animation time before applying frame edits.");
				return false;
			}
			if (!InOutSide.Settings.bFrozenFrame)
			{
				for (const FRigMapperAuthoringChannel& Channel : InOutSide.Channels)
				{
					const FRigMapperAuthoringChannel* Sample = FindChannel(State->Baseline.Channels, Channel.Name);
					if (Channel.Value != Sample->Value)
					{
						OutError = TEXT("Freeze the animation frame before editing sampled curves.");
						return false;
					}
				}
			}
		}
		Instance->SetPlaying(false);
		for (const FRigMapperAuthoringChannel& Channel : InOutSide.Channels)
		{
			// Inclusion is a fitting decision only; every displayed value is explicitly posed.
			Instance->SetPreviewCurveOverride(FName(*Channel.Name), static_cast<float>(Channel.Value), false);
		}
	}
	EvaluateComponent(*State->Component);
	OutError.Reset();
	return true;
}

bool FRigMapperPoseAuthoringDriver::SampleAnimation(double InTimeSeconds, FRigMapperAuthoringSide& InOutSide, FString& OutError)
{
	using namespace UE::RigMapper::PoseAuthoring::Private;
	check(IsInGameThread());
	if (!State || !State->Animation || !FMath::IsFinite(InTimeSeconds))
	{
		OutError = TEXT("Configure an animation-frame provider and supply a finite sample time.");
		return false;
	}
	const double Time = FMath::Clamp(InTimeSeconds, 0.0, static_cast<double>(State->Animation->GetPlayLength()));
	FRigMapperPoseSnapshot Snapshot;
	if (!FRigMapperPoseCapture::CaptureFromAnimSequence(State->Animation, static_cast<float>(Time), Snapshot, OutError))
	{
		return false;
	}
	FRigMapperAuthoringSide Sampled;
	Sampled.Settings = State->Baseline.Settings;
	Sampled.Settings.TimeSeconds = Time;
	Sampled.Settings.bFrozenFrame = InOutSide.Settings.bFrozenFrame;
	for (const FRigMapperPoseValue& Value : Snapshot.Values)
	{
		AddChannel(Sampled, Value.Name, TEXT("Animation frame"), Value.Value);
		FRigMapperAuthoringChannel& Channel = Sampled.Channels.Last();
		Channel.bEditable = Sampled.Settings.bFrozenFrame;
		// Set Neutral updates the caller's side, not the driver's original setup baseline.
		const FRigMapperPoseValue* Neutral = InOutSide.Neutral.FindValue(Value.Name);
		if (!Neutral)
		{
			Neutral = State->DrivenCurveNeutrals.FindValue(Value.Name);
		}
		if (!Neutral)
		{
			Neutral = State->Baseline.Neutral.FindValue(Value.Name);
		}
		if (!Neutral)
		{
			Neutral = State->RestPose.FindValue(Value.Name);
		}
		// A curve declared by this animation defaults to zero when absent from mesh rest evaluation.
		// Missing animation channels themselves are not added to the inventory.
		Channel.NeutralValue = Neutral ? Neutral->Value : 0.0;
		Sampled.Neutral.SetValue(Value.Name, Channel.NeutralValue);
		if (const FRigMapperAuthoringChannel* Previous = FindChannel(InOutSide.Channels, Value.Name))
		{
			Channel.bIncluded = Previous->bIncluded;
			Channel.MixerWeight = Previous->MixerWeight;
		}
	}
	Sampled.Neutral.Provider = ERigMapperPoseCaptureProvider::AnimFrame;
	Sampled.Neutral.CapturedAtUtc = InOutSide.Neutral.CapturedAtUtc;
	if (Sampled.Neutral.CapturedAtUtc == FDateTime())
	{
		Sampled.Neutral.CapturedAtUtc = State->Baseline.Neutral.CapturedAtUtc;
	}
	if (Sampled.Neutral.CapturedAtUtc == FDateTime())
	{
		Sampled.Neutral.CapturedAtUtc = FDateTime::UtcNow();
	}
	if (!ValidateChannels(Sampled.Channels, Sampled.Channels, OutError))
	{
		return false;
	}
	UAnimPreviewInstance* Instance = State->Component->PreviewInstance;
	if (!Instance || State->Component->GetAnimInstance() != Instance)
	{
		OutError = TEXT("The animation preview instance is unavailable.");
		return false;
	}
	FRigMapperPoseSnapshot DrivenNeutrals = State->DrivenCurveNeutrals;
	for (FRigMapperPoseValue& Previous : DrivenNeutrals.Values)
	{
		if (const FRigMapperPoseValue* Neutral = InOutSide.Neutral.FindValue(Previous.Name))
		{
			Previous.Value = Neutral->Value;
		}
	}
	for (const FRigMapperPoseValue& Neutral : Sampled.Neutral.Values)
	{
		DrivenNeutrals.SetValue(Neutral.Name, Neutral.Value);
	}
	for (const FRigMapperPoseValue& Neutral : DrivenNeutrals.Values)
	{
		if (!FMath::IsFinite(Neutral.Value) || FMath::Abs(Neutral.Value) > MAX_flt)
		{
			OutError = FString::Printf(TEXT("Neutral for '%s' is non-finite or outside the float range."), *Neutral.Name);
			return false;
		}
	}
	for (const FRigMapperPoseValue& Neutral : DrivenNeutrals.Values)
	{
		if (!FindChannel(Sampled.Channels, Neutral.Name))
		{
			// Removing an override does not clear downstream curve state. Keep the recorded neutral explicit.
			Instance->SetPreviewCurveOverride(FName(*Neutral.Name), static_cast<float>(Neutral.Value), false);
		}
	}
	Instance->SetPlaying(false);
	Instance->SetPosition(static_cast<float>(Time), false);
	for (const FRigMapperAuthoringChannel& Channel : Sampled.Channels)
	{
		Instance->SetPreviewCurveOverride(FName(*Channel.Name), static_cast<float>(Channel.Value), false);
	}
	EvaluateComponent(*State->Component);
	State->DrivenCurveNeutrals = MoveTemp(DrivenNeutrals);
	State->Baseline = Sampled;
	InOutSide = MoveTemp(Sampled);
	OutError.Reset();
	return true;
}
