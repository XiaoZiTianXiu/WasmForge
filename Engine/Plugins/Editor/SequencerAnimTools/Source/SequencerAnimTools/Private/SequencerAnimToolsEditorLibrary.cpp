// Copyright Epic Games, Inc. All Rights Reserved.
// Use of this file is governed by the Unreal Engine End User License Agreement in LICENSE.txt (https://www.unrealengine.com/eula), unless a custom license from Epic governs your use.

#include "SequencerAnimToolsEditorLibrary.h"

#include "Channels/MovieSceneDoubleChannel.h"
#include "Components/SceneComponent.h"
#include "Components/SkeletalMeshComponent.h"
#include "ControlRig.h"
#include "ControlRigSequencerEditorLibrary.h"
#include "GameFramework/Actor.h"
#include "InteractiveToolManager.h"
#include "Internationalization/Internationalization.h"
#include "ISequencer.h"
#include "LevelEditorSequencerIntegration.h"
#include "LevelSequence.h"
#include "Logging/LogMacros.h"
#include "Math/UnrealMathUtility.h"
#include "Misc/FrameRate.h"
#include "MotionTrailTool.h"
#include "MovieScene.h"
#include "Rigs/RigHierarchy.h"
#include "ScopedTransaction.h"
#include "Sections/MovieScene3DTransformSection.h"
#include "Sequencer/MovieSceneControlRigParameterTrack.h"
#include "Sequencer/MovieSceneTransformTrail.h"
#include "Sequencer/SequencerTrailHierarchy.h"
#include "SequencerScriptingAccess.h"
#include "TimePosing/Sequencer/TimePosingSequencerExtension.h"
#include "TimePosing/TimePosingData.h"
#include "TimePosing/TimePosingOffFrameEdit.h"
#include "TimePosing/TimePosingSettings.h"
#include "TimePosing/TimePosingTool.h"
#include "Tools/MotionTrailMenuHelpers.h"
#include "Tools/MotionTrailOptions.h"
#include "Tools/TrailCategory.h"
#include "Trail.h"
#include "TrajectoryDrawInfo.h"
#include "Tracks/MovieScene3DTransformTrack.h"
#include "UObject/UnrealType.h"

#include UE_INLINE_GENERATED_CPP_BY_NAME(SequencerAnimToolsEditorLibrary)

DEFINE_LOG_CATEGORY_STATIC(LogSequencerAnimToolsLibrary, Log, All);

namespace UE::SequencerAnimTools::LibraryScripting
{
	/** The trail categories of the level editor's Sequencer hierarchies (actors and Control Rig controls). */
	constexpr ETrailCategory SequencerTrailCategories = ETrailCategory::Transform | ETrailCategory::ControlRig;

	/** The tool type USequencerToolsEditMode registers for the Edit Pivot tool. */
	static const TCHAR* EditPivotToolName = TEXT("SequencerPivotTool");

	/** Raises "SequencerAnimToolsLibrary: <FunctionName>: <Message>". */
	static void RaiseError(const TCHAR* InFunctionName, const FString& InMessage)
	{
		UE::SequencerScripting::RaiseScriptingChannelError(FString::Printf(TEXT("SequencerAnimToolsLibrary: %s: %s"), InFunctionName, *InMessage));
	}

	/** Returns the level editor Sequencer focused on the sequence; raises and returns null when there is none. */
	static TSharedPtr<ISequencer> RequireFocusedSequencer(ULevelSequence* InLevelSequence, const TCHAR* InFunctionName)
	{
		if (!InLevelSequence)
		{
			RaiseError(InFunctionName, TEXT("The level sequence is null"));
			return nullptr;
		}
		if (!UE::SequencerScripting::CheckObjectAccessForScripting(InLevelSequence, false, TEXT("The level sequence is null")))
		{
			return nullptr;
		}
		for (const TWeakPtr<ISequencer>& WeakSequencer : FLevelEditorSequencerIntegration::Get().GetSequencers())
		{
			const TSharedPtr<ISequencer> Sequencer = WeakSequencer.Pin();
			if (Sequencer.IsValid() && Sequencer->GetFocusedMovieSceneSequence() == InLevelSequence)
			{
				return Sequencer;
			}
		}
		RaiseError(InFunctionName, FString::Printf(TEXT("'%s' is not the sequence focused in Sequencer; open it with LevelSequenceEditorBlueprintLibrary.OpenLevelSequence"),
			*InLevelSequence->GetName()));
		return nullptr;
	}

	/** Returns the running motion trail tool; raises and returns null when trails are hidden. */
	static UMotionTrailTool* RequireTrailTool(const TCHAR* InFunctionName)
	{
		UMotionTrailTool* Tool = UMotionTrailTool::GetActiveTool();
		if (!Tool)
		{
			RaiseError(InFunctionName, TEXT("Motion trails are hidden; call SetMotionTrailsVisible(True) first"));
		}
		return Tool;
	}

	/** Returns the trail hierarchy of the Sequencer focused on the sequence; raises and returns null when there is none. */
	static FSequencerTrailHierarchy* RequireTrailHierarchy(ULevelSequence* InLevelSequence, const TCHAR* InFunctionName, TSharedPtr<ISequencer>& OutSequencer)
	{
		OutSequencer = RequireFocusedSequencer(InLevelSequence, InFunctionName);
		UMotionTrailTool* Tool = OutSequencer.IsValid() ? RequireTrailTool(InFunctionName) : nullptr;
		if (!Tool)
		{
			return nullptr;
		}
		FSequencerTrailHierarchy* Hierarchy = static_cast<FSequencerTrailHierarchy*>(Tool->GetHierarchyForSequencer(OutSequencer.Get()));
		if (!Hierarchy)
		{
			RaiseError(InFunctionName, TEXT("Motion trails are not running for this Sequencer; call SetMotionTrailsVisible(True) again"));
		}
		return Hierarchy;
	}

	/** Returns the live trail with the id in any level editor Sequencer's hierarchy, or null. */
	static FTrail* FindSequencerTrail(const FGuid& InTrailId)
	{
		UMotionTrailTool* Tool = UMotionTrailTool::GetActiveTool();
		if (!Tool)
		{
			return nullptr;
		}
		for (const TWeakPtr<ISequencer>& WeakSequencer : FLevelEditorSequencerIntegration::Get().GetSequencers())
		{
			const TSharedPtr<ISequencer> Sequencer = WeakSequencer.Pin();
			const FTrailHierarchy* Hierarchy = Sequencer.IsValid() ? Tool->GetHierarchyForSequencer(Sequencer.Get()) : nullptr;
			const TUniquePtr<FTrail>* Trail = Hierarchy ? Hierarchy->GetAllTrails().Find(InTrailId) : nullptr;
			if (Trail && Trail->IsValid())
			{
				return Trail->Get();
			}
		}
		return nullptr;
	}

	/** Returns the index of the pinned trail in the motion trail options; raises and returns INDEX_NONE when it is not pinned. */
	static int32 RequirePinnedIndex(const FGuid& InTrailId, const TCHAR* InFunctionName)
	{
		const int32 Index = UMotionTrailToolOptions::GetTrailOptions()->GetIndexFromGuid(InTrailId);
		if (Index == INDEX_NONE)
		{
			RaiseError(InFunctionName, FString::Printf(TEXT("No pinned motion trail has id %s; trail ids change when trails are rebuilt, so read them with GetPinnedMotionTrails"),
				*InTrailId.ToString()));
		}
		return Index;
	}

	/** Raises that the trail could not be pinned, naming MaxNumberPinned when that many trails are pinned. */
	static void RaisePinFailed(const TCHAR* InFunctionName)
	{
		const UMotionTrailToolOptions* Options = UMotionTrailToolOptions::GetTrailOptions();
		if (Options->GetNumPinned() >= Options->MaxNumberPinned)
		{
			RaiseError(InFunctionName, FString::Printf(TEXT("%d motion trails are already pinned (MaxNumberPinned); unpin one, or raise MaxNumberPinned with SetMotionTrailSettings"),
				Options->MaxNumberPinned));
			return;
		}
		RaiseError(InFunctionName, FString::Printf(TEXT("The motion trail could not be pinned (%d of MaxNumberPinned %d trails are pinned)"),
			Options->GetNumPinned(), Options->MaxNumberPinned));
	}

	static FFrameNumber ToTickFrame(const UMovieScene& InMovieScene, FFrameNumber InFrame, EMovieSceneTimeUnit InTimeUnit)
	{
		return InTimeUnit == EMovieSceneTimeUnit::DisplayRate
			? FFrameRate::TransformTime(FFrameTime(InFrame), InMovieScene.GetDisplayRate(), InMovieScene.GetTickResolution()).RoundToFrame()
			: InFrame;
	}

	static FFrameNumber FromTickFrame(const UMovieScene& InMovieScene, FFrameNumber InTick, EMovieSceneTimeUnit InTimeUnit)
	{
		return InTimeUnit == EMovieSceneTimeUnit::DisplayRate
			? FFrameRate::TransformTime(FFrameTime(InTick), InMovieScene.GetTickResolution(), InMovieScene.GetDisplayRate()).RoundToFrame()
			: InTick;
	}

	/**
	 * Returns the Time Posing extension of the Sequencer focused on the sequence; raises and returns null when the sequence is not
	 * focused, or when bRequireActive is set and Time Posing is off. OutSequencer receives the Sequencer.
	 */
	static UE::AIE::TimePosing::FTimePosingSequencerExtension* RequireTimePosing(ULevelSequence* InLevelSequence, bool bRequireActive, const TCHAR* InFunctionName,
		TSharedPtr<ISequencer>& OutSequencer)
	{
		OutSequencer = RequireFocusedSequencer(InLevelSequence, InFunctionName);
		if (!OutSequencer.IsValid())
		{
			return nullptr;
		}
		UE::AIE::TimePosing::FTimePosingSequencerExtension* Extension = UE::AIE::TimePosing::FTimePosingSequencerExtension::Find(OutSequencer);
		if (!Extension)
		{
			RaiseError(InFunctionName, TEXT("Time Posing is not available in this Sequencer"));
			return nullptr;
		}
		if (bRequireActive && (!Extension->IsActive() || !Extension->GetTool()->GetData()))
		{
			RaiseError(InFunctionName, TEXT("Time Posing is off for the sequence; call SetTimePosingActive first"));
			return nullptr;
		}
		return Extension;
	}

	/** Raises and returns true when Time Posing's link mode is Around Range, where the window follows the selection range. */
	static bool RaiseIfRangeLinked(const TCHAR* InFunctionName)
	{
		if (GetDefault<UTimePosingSettings>()->LinkMode == ETimePosingLinkMode::AroundRange)
		{
			RaiseError(InFunctionName, TEXT("LinkMode is AroundRange, where the window follows the selection range; set LinkMode to Fixed or CurrentFrame with SetTimePosingSettings first"));
			return true;
		}
		return false;
	}

	/** Raises and returns false unless the tick frame is strictly inside the Time Posing window. */
	static bool CheckInsideTimePosingWindow(const UTimePosingData& InData, const UMovieScene& InMovieScene, FFrameNumber InTick, EMovieSceneTimeUnit InTimeUnit,
		const TCHAR* InFunctionName)
	{
		if (InTick > InData.FarLeft && InTick < InData.FarRight)
		{
			return true;
		}
		RaiseError(InFunctionName, FString::Printf(TEXT("Frame %d is not inside the Time Posing window, which runs from %d to %d exclusive"),
			FromTickFrame(InMovieScene, InTick, InTimeUnit).Value, FromTickFrame(InMovieScene, InData.FarLeft, InTimeUnit).Value,
			FromTickFrame(InMovieScene, InData.FarRight, InTimeUnit).Value));
		return false;
	}

	/** Assigns InValue to OutTarget and records InName when the value changes. */
	template<typename ValueType>
	void AssignIfChanged(ValueType& OutTarget, const ValueType& InValue, FName InName, TArray<FName>& OutChanged)
	{
		if (!(OutTarget == InValue))
		{
			OutTarget = InValue;
			OutChanged.Add(InName);
		}
	}

	/** Returns the Control Rig track that holds the rig in the movie scene and its binding, or null. */
	static UMovieSceneControlRigParameterTrack* FindControlRigTrack(const UMovieScene& InMovieScene, const UControlRig* InControlRig, FGuid& OutBindingGuid)
	{
		for (const FMovieSceneBinding& Binding : InMovieScene.GetBindings())
		{
			for (UMovieSceneTrack* Track : InMovieScene.FindTracks(UMovieSceneControlRigParameterTrack::StaticClass(), Binding.GetObjectGuid(), NAME_None))
			{
				UMovieSceneControlRigParameterTrack* ControlRigTrack = Cast<UMovieSceneControlRigParameterTrack>(Track);
				if (ControlRigTrack && ControlRigTrack->GetControlRig() == InControlRig)
				{
					OutBindingGuid = Binding.GetObjectGuid();
					return ControlRigTrack;
				}
			}
		}
		return nullptr;
	}

	/** Returns why UControlRigSequencerEditorLibrary::SetActorWorldTransforms would raise for the actor, or an empty string when it can key it. */
	static FString GetActorWorldTransformsKeyError(ISequencer& InSequencer, const ULevelSequence& InLevelSequence, AActor& InActor)
	{
		const FGuid BindingGuid = InSequencer.GetHandleToObject(&InActor, /*bCreateHandleIfMissing*/ false);
		if (!InActor.GetRootComponent() || !BindingGuid.IsValid())
		{
			return FString::Printf(TEXT("Actor '%s' is not bound in level sequence '%s'"), *InActor.GetActorLabel(), *InLevelSequence.GetName());
		}
		const UMovieScene3DTransformTrack* Track = InLevelSequence.GetMovieScene()->FindTrack<UMovieScene3DTransformTrack>(BindingGuid);
		if (!Track || Track->GetAllSections().IsEmpty())
		{
			return FString();
		}

		// Same section choice as SetActorWorldTransforms: the section to key if Absolute, else the first Absolute section.
		const auto IsAbsolute = [](const UMovieSceneSection* InSection)
		{
			return InSection && (!InSection->GetBlendType().IsValid() || InSection->GetBlendType().Get() == EMovieSceneBlendType::Absolute);
		};
		const UMovieScene3DTransformSection* Section = Cast<UMovieScene3DTransformSection>(Track->GetSectionToKey());
		if (!IsAbsolute(Section))
		{
			Section = nullptr;
			for (const UMovieSceneSection* TrackSection : Track->GetAllSections())
			{
				if (IsAbsolute(TrackSection))
				{
					Section = Cast<UMovieScene3DTransformSection>(TrackSection);
					break;
				}
			}
		}
		if (!Section)
		{
			return FString::Printf(TEXT("The Transform track of actor '%s' has no Absolute section to key world transforms into"), *InActor.GetActorLabel());
		}
		if (Section->GetChannelProxy().GetChannels<FMovieSceneDoubleChannel>().Num() < 9)
		{
			return FString::Printf(TEXT("The Transform section of actor '%s' has no location, rotation and scale channels"), *InActor.GetActorLabel());
		}
		return FString();
	}
}

void USequencerAnimToolsEditorLibrary::SetMotionTrailsVisible(bool bVisible)
{
	using namespace UE::SequencerAnimTools::LibraryScripting;
	static const TCHAR* FunctionName = TEXT("SetMotionTrailsVisible");

	if (bVisible && FLevelEditorSequencerIntegration::Get().GetSequencers().IsEmpty())
	{
		RaiseError(FunctionName, TEXT("No level sequence is open in Sequencer"));
		return;
	}

	if (bVisible)
	{
		// Toggles on only the hidden categories, leaving visible ones on.
		const ETrailCategory HiddenCategories = SequencerTrailCategories & ~FTrailCategoryRegistry::GetVisibleCategories();
		if (HiddenCategories != ETrailCategory::None)
		{
			UE::Sequencer::MotionTrailMenu::ToggleMotionTrailCategory(HiddenCategories, /*bApplyModifierKeys*/ false);
		}
	}
	else if (FTrailCategoryRegistry::IsCategoryVisible(SequencerTrailCategories))
	{
		UE::Sequencer::MotionTrailMenu::ToggleMotionTrailCategory(SequencerTrailCategories, /*bApplyModifierKeys*/ false);
	}

	if (bVisible && !UMotionTrailTool::GetActiveTool())
	{
		// The categories were visible but the tool had stopped (another tool took its slot, or a Sequencer was reopened).
		UMotionTrailToolOptions* Options = UMotionTrailToolOptions::GetTrailOptions();
		Options->bShowTrails = true;
		FPropertyChangedEvent ChangedEvent(FindFProperty<FProperty>(UMotionTrailToolOptions::StaticClass(), GET_MEMBER_NAME_CHECKED(UMotionTrailToolOptions, bShowTrails)));
		Options->PostEditChangeProperty(ChangedEvent);
		if (!UMotionTrailTool::GetActiveTool())
		{
			RaiseError(FunctionName, TEXT("Motion trails could not start in the level editor"));
		}
	}
}

bool USequencerAnimToolsEditorLibrary::AreMotionTrailsVisible()
{
	using namespace UE::SequencerAnimTools::LibraryScripting;
	return EnumHasAllFlags(FTrailCategoryRegistry::GetVisibleCategories(), SequencerTrailCategories) && UMotionTrailTool::GetActiveTool() != nullptr;
}

FSequencerMotionTrailSettings USequencerAnimToolsEditorLibrary::GetMotionTrailSettings()
{
	const UMotionTrailToolOptions* Options = UMotionTrailToolOptions::GetTrailOptions();
	FSequencerMotionTrailSettings Settings;
	Settings.bShowSelectedTrails = Options->bShowSelectedTrails;
	Settings.TrailStyle = Options->TrailStyle;
	Settings.MotionTrailRange = Options->MotionTrailRange;
	Settings.FramesBefore = Options->FramesBefore;
	Settings.FramesAfter = Options->FramesAfter;
	Settings.TrailThickness = Options->TrailThickness;
	Settings.bShowKeys = Options->bShowKeys;
	Settings.KeySize = Options->KeySize;
	Settings.bShowMarks = Options->bShowMarks;
	Settings.MarkSize = Options->MarkSize;
	Settings.CurrentFrameMarkSize = Options->CurrentFrameMarkSize;
	Settings.CurrentFrameMarkWidth = Options->CurrentFrameMarkWidth;
	Settings.MaxNumberPinned = Options->MaxNumberPinned;
	Settings.DefaultColor = Options->DefaultColor;
	Settings.TimePreColor = Options->TimePreColor;
	Settings.TimePostColor = Options->TimePostColor;
	Settings.DashPreColor = Options->DashPreColor;
	Settings.DashPostColor = Options->DashPostColor;
	Settings.KeyColor = Options->KeyColor;
	Settings.SelectedKeyColor = Options->SelectedKeyColor;
	Settings.MarkColor = Options->MarkColor;
	Settings.CurrentFrameMarkColor = Options->CurrentFrameMarkColor;
	return Settings;
}

void USequencerAnimToolsEditorLibrary::SetMotionTrailSettings(const FSequencerMotionTrailSettings& InSettings)
{
	using namespace UE::SequencerAnimTools::LibraryScripting;
	static const TCHAR* FunctionName = TEXT("SetMotionTrailSettings");

	UMotionTrailToolOptions* Options = UMotionTrailToolOptions::GetTrailOptions();
	if (InSettings.FramesBefore < 0 || InSettings.FramesAfter < 0)
	{
		RaiseError(FunctionName, TEXT("FramesBefore and FramesAfter must be 0 or more"));
		return;
	}
	const TPair<const TCHAR*, double> Sizes[] = {
		{ TEXT("TrailThickness"), InSettings.TrailThickness }, { TEXT("KeySize"), InSettings.KeySize }, { TEXT("MarkSize"), InSettings.MarkSize },
		{ TEXT("CurrentFrameMarkSize"), InSettings.CurrentFrameMarkSize }, { TEXT("CurrentFrameMarkWidth"), InSettings.CurrentFrameMarkWidth } };
	for (const TPair<const TCHAR*, double>& Size : Sizes)
	{
		if (!FMath::IsFinite(Size.Value) || Size.Value < 0.0)
		{
			RaiseError(FunctionName, FString::Printf(TEXT("%s must be a finite value of 0 or more"), Size.Key));
			return;
		}
	}
	if (InSettings.MaxNumberPinned < 5 || InSettings.MaxNumberPinned > 100)
	{
		RaiseError(FunctionName, TEXT("MaxNumberPinned must be from 5 to 100"));
		return;
	}
	if (InSettings.TrailStyle != Options->TrailStyle && !Options->IsTrailStyleAvailable(InSettings.TrailStyle))
	{
		RaiseError(FunctionName, TEXT("The TimePosing trail style needs Time Posing on; call SetTimePosingActive first"));
		return;
	}

	TArray<FName> Changed;
	AssignIfChanged(Options->bShowSelectedTrails, InSettings.bShowSelectedTrails, GET_MEMBER_NAME_CHECKED(UMotionTrailToolOptions, bShowSelectedTrails), Changed);
	AssignIfChanged(Options->TrailStyle, InSettings.TrailStyle, GET_MEMBER_NAME_CHECKED(UMotionTrailToolOptions, TrailStyle), Changed);
	AssignIfChanged(Options->MotionTrailRange, InSettings.MotionTrailRange, GET_MEMBER_NAME_CHECKED(UMotionTrailToolOptions, MotionTrailRange), Changed);
	AssignIfChanged(Options->FramesBefore, InSettings.FramesBefore, GET_MEMBER_NAME_CHECKED(UMotionTrailToolOptions, FramesBefore), Changed);
	AssignIfChanged(Options->FramesAfter, InSettings.FramesAfter, GET_MEMBER_NAME_CHECKED(UMotionTrailToolOptions, FramesAfter), Changed);
	AssignIfChanged(Options->TrailThickness, InSettings.TrailThickness, GET_MEMBER_NAME_CHECKED(UMotionTrailToolOptions, TrailThickness), Changed);
	AssignIfChanged(Options->bShowKeys, InSettings.bShowKeys, GET_MEMBER_NAME_CHECKED(UMotionTrailToolOptions, bShowKeys), Changed);
	AssignIfChanged(Options->KeySize, InSettings.KeySize, GET_MEMBER_NAME_CHECKED(UMotionTrailToolOptions, KeySize), Changed);
	AssignIfChanged(Options->bShowMarks, InSettings.bShowMarks, GET_MEMBER_NAME_CHECKED(UMotionTrailToolOptions, bShowMarks), Changed);
	AssignIfChanged(Options->MarkSize, InSettings.MarkSize, GET_MEMBER_NAME_CHECKED(UMotionTrailToolOptions, MarkSize), Changed);
	AssignIfChanged(Options->CurrentFrameMarkSize, InSettings.CurrentFrameMarkSize, GET_MEMBER_NAME_CHECKED(UMotionTrailToolOptions, CurrentFrameMarkSize), Changed);
	AssignIfChanged(Options->CurrentFrameMarkWidth, InSettings.CurrentFrameMarkWidth, GET_MEMBER_NAME_CHECKED(UMotionTrailToolOptions, CurrentFrameMarkWidth), Changed);
	AssignIfChanged(Options->MaxNumberPinned, InSettings.MaxNumberPinned, GET_MEMBER_NAME_CHECKED(UMotionTrailToolOptions, MaxNumberPinned), Changed);
	AssignIfChanged(Options->DefaultColor, InSettings.DefaultColor, GET_MEMBER_NAME_CHECKED(UMotionTrailToolOptions, DefaultColor), Changed);
	AssignIfChanged(Options->TimePreColor, InSettings.TimePreColor, GET_MEMBER_NAME_CHECKED(UMotionTrailToolOptions, TimePreColor), Changed);
	AssignIfChanged(Options->TimePostColor, InSettings.TimePostColor, GET_MEMBER_NAME_CHECKED(UMotionTrailToolOptions, TimePostColor), Changed);
	AssignIfChanged(Options->DashPreColor, InSettings.DashPreColor, GET_MEMBER_NAME_CHECKED(UMotionTrailToolOptions, DashPreColor), Changed);
	AssignIfChanged(Options->DashPostColor, InSettings.DashPostColor, GET_MEMBER_NAME_CHECKED(UMotionTrailToolOptions, DashPostColor), Changed);
	AssignIfChanged(Options->KeyColor, InSettings.KeyColor, GET_MEMBER_NAME_CHECKED(UMotionTrailToolOptions, KeyColor), Changed);
	AssignIfChanged(Options->SelectedKeyColor, InSettings.SelectedKeyColor, GET_MEMBER_NAME_CHECKED(UMotionTrailToolOptions, SelectedKeyColor), Changed);
	AssignIfChanged(Options->MarkColor, InSettings.MarkColor, GET_MEMBER_NAME_CHECKED(UMotionTrailToolOptions, MarkColor), Changed);
	AssignIfChanged(Options->CurrentFrameMarkColor, InSettings.CurrentFrameMarkColor, GET_MEMBER_NAME_CHECKED(UMotionTrailToolOptions, CurrentFrameMarkColor), Changed);
	if (Changed.IsEmpty())
	{
		return;
	}

	// Same notifications as editing each field in the Motion Trail panel, with one save.
	for (const FName& PropertyName : Changed)
	{
		Options->OnDisplayPropertyChanged.Broadcast(PropertyName);
	}
	Options->SaveConfig();
}

FGuid USequencerAnimToolsEditorLibrary::PinActorMotionTrail(ULevelSequence* LevelSequence, AActor* Actor)
{
	using namespace UE::SequencerAnimTools;
	using namespace UE::SequencerAnimTools::LibraryScripting;
	static const TCHAR* FunctionName = TEXT("PinActorMotionTrail");

	TSharedPtr<ISequencer> Sequencer;
	FSequencerTrailHierarchy* Hierarchy = RequireTrailHierarchy(LevelSequence, FunctionName, Sequencer);
	if (!Hierarchy || !UE::SequencerScripting::CheckObjectAccessForScripting(Actor, false, TEXT("The actor is null")) || !Actor || !LevelSequence)
	{
		return FGuid();
	}

	const FGuid BindingGuid = Sequencer->GetHandleToObject(Actor, /*bCreateHandleIfMissing*/ false);
	UMovieScene3DTransformTrack* TransformTrack = BindingGuid.IsValid() ? LevelSequence->GetMovieScene()->FindTrack<UMovieScene3DTransformTrack>(BindingGuid) : nullptr;
	if (!TransformTrack)
	{
		RaiseError(FunctionName, FString::Printf(TEXT("Actor '%s' is not bound with a Transform track in the sequence"), *Actor->GetActorLabel()));
		return FGuid();
	}
	USceneComponent* RootComponent = Actor->GetRootComponent();
	if (!RootComponent)
	{
		RaiseError(FunctionName, FString::Printf(TEXT("Actor '%s' has no root component"), *Actor->GetActorLabel()));
		return FGuid();
	}

	const FGuid TrailId = Hierarchy->PinComponentTrail(BindingGuid, RootComponent, TransformTrack);
	if (!TrailId.IsValid())
	{
		RaisePinFailed(FunctionName);
	}
	return TrailId;
}

FGuid USequencerAnimToolsEditorLibrary::PinControlRigMotionTrail(ULevelSequence* LevelSequence, UControlRig* ControlRig, FName ControlName)
{
	using namespace UE::SequencerAnimTools;
	using namespace UE::SequencerAnimTools::LibraryScripting;
	static const TCHAR* FunctionName = TEXT("PinControlRigMotionTrail");

	TSharedPtr<ISequencer> Sequencer;
	FSequencerTrailHierarchy* Hierarchy = RequireTrailHierarchy(LevelSequence, FunctionName, Sequencer);
	if (!Hierarchy || !UE::SequencerScripting::CheckObjectAccessForScripting(ControlRig, false, TEXT("The Control Rig is null")))
	{
		return FGuid();
	}

	FRigControlElement* ControlElement = ControlRig->FindControl(ControlName);
	if (!ControlElement)
	{
		RaiseError(FunctionName, FString::Printf(TEXT("Control '%s' does not exist on the Control Rig"), *ControlName.ToString()));
		return FGuid();
	}
	const ERigControlType ControlType = ControlRig->GetHierarchy()->GetControlSettingsTopology(ControlElement).ControlType;
	if (ControlElement->IsAnimationChannel() || (ControlType != ERigControlType::Transform && ControlType != ERigControlType::TransformNoScale
		&& ControlType != ERigControlType::EulerTransform))
	{
		RaiseError(FunctionName, FString::Printf(TEXT("Control '%s' has no motion trail: only Transform, TransformNoScale and EulerTransform controls do"),
			*ControlName.ToString()));
		return FGuid();
	}

	FGuid BindingGuid;
	UMovieSceneControlRigParameterTrack* ControlRigTrack = FindControlRigTrack(*LevelSequence->GetMovieScene(), ControlRig, BindingGuid);
	USkeletalMeshComponent* SkeletalMeshComponent = nullptr;
	if (ControlRigTrack)
	{
		for (const TWeakObjectPtr<>& BoundObject : Sequencer->FindBoundObjects(BindingGuid, Sequencer->GetFocusedTemplateID()))
		{
			SkeletalMeshComponent = Cast<USkeletalMeshComponent>(BoundObject.Get());
			if (const AActor* BoundActor = Cast<AActor>(BoundObject.Get()))
			{
				SkeletalMeshComponent = BoundActor->FindComponentByClass<USkeletalMeshComponent>();
			}
			if (SkeletalMeshComponent)
			{
				break;
			}
		}
	}
	if (!SkeletalMeshComponent)
	{
		RaiseError(FunctionName, TEXT("The Control Rig has no track bound to a skeletal mesh in the sequence"));
		return FGuid();
	}

	const FGuid TrailId = Hierarchy->PinControlRigTrail(SkeletalMeshComponent, ControlRig, ControlRigTrack, ControlName);
	if (!TrailId.IsValid())
	{
		RaisePinFailed(FunctionName);
	}
	return TrailId;
}

FGuid USequencerAnimToolsEditorLibrary::PinSocketMotionTrail(ULevelSequence* LevelSequence, USceneComponent* Component, FName SocketName)
{
	using namespace UE::SequencerAnimTools;
	using namespace UE::SequencerAnimTools::LibraryScripting;
	static const TCHAR* FunctionName = TEXT("PinSocketMotionTrail");

	TSharedPtr<ISequencer> Sequencer;
	FSequencerTrailHierarchy* Hierarchy = RequireTrailHierarchy(LevelSequence, FunctionName, Sequencer);
	if (!Hierarchy || !UE::SequencerScripting::CheckObjectAccessForScripting(Component, false, TEXT("The component is null")))
	{
		return FGuid();
	}
	if (!Component->DoesSocketExist(SocketName))
	{
		RaiseError(FunctionName, FString::Printf(TEXT("Component '%s' has no socket or bone '%s'"), *Component->GetName(), *SocketName.ToString()));
		return FGuid();
	}
	// Skips the MaxNumberPinned check when re-pinning a pinned socket, which replaces its entry.
	UMotionTrailToolOptions* Options = UMotionTrailToolOptions::GetTrailOptions();
	const FGuid ExistingTrail = Hierarchy->FindSocketTrail(Component, SocketName);
	const bool bIsPinned = ExistingTrail.IsValid() && Options->GetIndexFromGuid(ExistingTrail) != INDEX_NONE;
	if (!bIsPinned && Options->GetNumPinned() >= Options->MaxNumberPinned)
	{
		RaisePinFailed(FunctionName);
		return FGuid();
	}

	const FGuid TrailId = Hierarchy->PinComponent(Component, SocketName);
	if (!TrailId.IsValid())
	{
		RaiseError(FunctionName, FString::Printf(TEXT("Component '%s' and its actor have no Control Rig, skeletal animation or Transform track in the sequence"),
			*Component->GetName()));
	}
	return TrailId;
}

void USequencerAnimToolsEditorLibrary::PinSelectedMotionTrails()
{
	using namespace UE::SequencerAnimTools::LibraryScripting;
	if (RequireTrailTool(TEXT("PinSelectedMotionTrails")))
	{
		UMotionTrailToolOptions::GetTrailOptions()->PinSelection(SequencerTrailCategories);
	}
}

TArray<FSequencerPinnedMotionTrail> USequencerAnimToolsEditorLibrary::GetPinnedMotionTrails()
{
	using namespace UE::SequencerAnimTools;
	using namespace UE::SequencerAnimTools::LibraryScripting;

	TArray<FSequencerPinnedMotionTrail> PinnedTrails;
	UMotionTrailToolOptions* Options = UMotionTrailToolOptions::GetTrailOptions();
	for (int32 Index = 0; Index < Options->GetNumPinned(); ++Index)
	{
		const UMotionTrailToolOptions::FPinnedTrail* PinnedTrail = Options->GetPinnedTrail(Index);
		if (!PinnedTrail || !EnumHasAnyFlags(PinnedTrail->Category, SequencerTrailCategories))
		{
			continue;
		}

		FSequencerPinnedMotionTrail& Entry = PinnedTrails.AddDefaulted_GetRef();
		Entry.TrailId = PinnedTrail->TrailGuid;
		Entry.Name = PinnedTrail->TrailName.ToString();
		Entry.Color = PinnedTrail->TrailColor;
		Entry.bHasOffset = PinnedTrail->bHasOffset;
		Entry.SpaceName = PinnedTrail->SpaceName.IsSet() ? PinnedTrail->SpaceName->ToString() : FString();

		// The live trail is current after a rebuild, when the pinned entry keeps its original color and offset.
		if (FTrail* Trail = FindSequencerTrail(PinnedTrail->TrailGuid))
		{
			Entry.bHasOffset = Trail->HasOffsetTransform();
			if (const FTrajectoryDrawInfo* DrawInfo = Trail->GetDrawInfo())
			{
				Entry.Color = DrawInfo->GetColor();
			}
		}
	}
	return PinnedTrails;
}

void USequencerAnimToolsEditorLibrary::UnpinMotionTrail(FGuid TrailId)
{
	using namespace UE::SequencerAnimTools::LibraryScripting;
	const int32 Index = RequirePinnedIndex(TrailId, TEXT("UnpinMotionTrail"));
	if (Index != INDEX_NONE)
	{
		UMotionTrailToolOptions::GetTrailOptions()->DeletePinned(Index);
	}
}

void USequencerAnimToolsEditorLibrary::UnpinSelectedMotionTrails()
{
	using namespace UE::SequencerAnimTools::LibraryScripting;
	if (RequireTrailTool(TEXT("UnpinSelectedMotionTrails")))
	{
		UMotionTrailToolOptions::GetTrailOptions()->UnPinSelection(SequencerTrailCategories);
	}
}

void USequencerAnimToolsEditorLibrary::UnpinAllMotionTrails()
{
	using namespace UE::SequencerAnimTools::LibraryScripting;
	UMotionTrailToolOptions::GetTrailOptions()->DeleteAllPinned(SequencerTrailCategories);
}

void USequencerAnimToolsEditorLibrary::SetMotionTrailSpace(FGuid TrailId, AActor* SpaceActor, FName ComponentOrSocketName)
{
	using namespace UE::SequencerAnimTools::LibraryScripting;
	static const TCHAR* FunctionName = TEXT("SetMotionTrailSpace");

	const int32 Index = RequirePinnedIndex(TrailId, FunctionName);
	if (Index != INDEX_NONE && UE::SequencerScripting::CheckObjectAccessForScripting(SpaceActor, false, TEXT("The space actor is null")))
	{
		UMotionTrailToolOptions::GetTrailOptions()->PutPinnnedInSpace(Index, SpaceActor, ComponentOrSocketName);
	}
}

void USequencerAnimToolsEditorLibrary::ClearMotionTrailSpace(FGuid TrailId)
{
	using namespace UE::SequencerAnimTools::LibraryScripting;
	const int32 Index = RequirePinnedIndex(TrailId, TEXT("ClearMotionTrailSpace"));
	if (Index != INDEX_NONE)
	{
		UMotionTrailToolOptions::GetTrailOptions()->PutPinnnedInSpace(Index, nullptr, NAME_None);
	}
}

void USequencerAnimToolsEditorLibrary::SetMotionTrailOffset(FGuid TrailId, FVector Offset)
{
	using namespace UE::SequencerAnimTools;
	using namespace UE::SequencerAnimTools::LibraryScripting;
	static const TCHAR* FunctionName = TEXT("SetMotionTrailOffset");

	const int32 Index = RequirePinnedIndex(TrailId, FunctionName);
	if (Index == INDEX_NONE || !RequireTrailTool(FunctionName))
	{
		return;
	}
	FTrail* Trail = FindSequencerTrail(TrailId);
	if (!Trail)
	{
		RaiseError(FunctionName, FString::Printf(TEXT("Pinned motion trail %s is not drawn in any open Sequencer"), *TrailId.ToString()));
		return;
	}

	// Every trail of a Sequencer hierarchy is an FMovieSceneTransformTrail.
	FMovieSceneTransformTrail* TransformTrail = static_cast<FMovieSceneTransformTrail*>(Trail);
	TransformTrail->SetOffsetTransform(FTransform(Offset));
	TransformTrail->ForceEvaluateNextTick();
	UMotionTrailToolOptions::GetTrailOptions()->GetPinnedTrail(Index)->bHasOffset = !Offset.IsNearlyZero();
}

void USequencerAnimToolsEditorLibrary::ClearMotionTrailOffset(FGuid TrailId)
{
	using namespace UE::SequencerAnimTools::LibraryScripting;
	const int32 Index = RequirePinnedIndex(TrailId, TEXT("ClearMotionTrailOffset"));
	if (Index != INDEX_NONE)
	{
		UMotionTrailToolOptions::GetTrailOptions()->SetHasOffset(Index, false);
	}
}

void USequencerAnimToolsEditorLibrary::SetTimePosingActive(ULevelSequence* LevelSequence, bool bActive)
{
	using namespace UE::SequencerAnimTools::LibraryScripting;
	TSharedPtr<ISequencer> Sequencer;
	if (UE::AIE::TimePosing::FTimePosingSequencerExtension* Extension = RequireTimePosing(LevelSequence, false, TEXT("SetTimePosingActive"), Sequencer))
	{
		Extension->SetActive(bActive);
	}
}

bool USequencerAnimToolsEditorLibrary::IsTimePosingActive(ULevelSequence* LevelSequence)
{
	using namespace UE::SequencerAnimTools::LibraryScripting;
	TSharedPtr<ISequencer> Sequencer;
	const UE::AIE::TimePosing::FTimePosingSequencerExtension* Extension = RequireTimePosing(LevelSequence, false, TEXT("IsTimePosingActive"), Sequencer);
	return Extension && Extension->IsActive();
}

FSequencerTimePosingRange USequencerAnimToolsEditorLibrary::GetTimePosingRange(ULevelSequence* LevelSequence, EMovieSceneTimeUnit TimeUnit)
{
	using namespace UE::SequencerAnimTools::LibraryScripting;

	FSequencerTimePosingRange Range;
	TSharedPtr<ISequencer> Sequencer;
	const UE::AIE::TimePosing::FTimePosingSequencerExtension* Extension = RequireTimePosing(LevelSequence, true, TEXT("GetTimePosingRange"), Sequencer);
	if (Extension && LevelSequence)
	{
		const UTimePosingData* Data = Extension->GetTool()->GetData();
		const UMovieScene& MovieScene = *LevelSequence->GetMovieScene();
		Range.FarLeft = FromTickFrame(MovieScene, Data->FarLeft, TimeUnit);
		Range.MiddleLeft = FromTickFrame(MovieScene, Data->MiddleLeft, TimeUnit);
		Range.MiddleRight = FromTickFrame(MovieScene, Data->MiddleRight, TimeUnit);
		Range.FarRight = FromTickFrame(MovieScene, Data->FarRight, TimeUnit);
	}
	return Range;
}

void USequencerAnimToolsEditorLibrary::SetTimePosingRange(ULevelSequence* LevelSequence, const FSequencerTimePosingRange& InRange, EMovieSceneTimeUnit TimeUnit)
{
	using namespace UE::SequencerAnimTools::LibraryScripting;
	static const TCHAR* FunctionName = TEXT("SetTimePosingRange");

	TSharedPtr<ISequencer> Sequencer;
	UE::AIE::TimePosing::FTimePosingSequencerExtension* Extension = RequireTimePosing(LevelSequence, true, FunctionName, Sequencer);
	if (!Extension || RaiseIfRangeLinked(FunctionName))
	{
		return;
	}

	const UMovieScene& MovieScene = *LevelSequence->GetMovieScene();
	if (!Extension->SetAnchors(ToTickFrame(MovieScene, InRange.FarLeft, TimeUnit), ToTickFrame(MovieScene, InRange.MiddleLeft, TimeUnit),
		ToTickFrame(MovieScene, InRange.MiddleRight, TimeUnit), ToTickFrame(MovieScene, InRange.FarRight, TimeUnit)))
	{
		RaiseError(FunctionName, TEXT("The anchors must keep FarLeft < MiddleLeft <= MiddleRight < FarRight"));
	}
}

void USequencerAnimToolsEditorLibrary::FrameTimePosingRangeOnSelectedKeys(ULevelSequence* LevelSequence)
{
	using namespace UE::SequencerAnimTools::LibraryScripting;
	static const TCHAR* FunctionName = TEXT("FrameTimePosingRangeOnSelectedKeys");

	TSharedPtr<ISequencer> Sequencer;
	UE::AIE::TimePosing::FTimePosingSequencerExtension* Extension = RequireTimePosing(LevelSequence, true, FunctionName, Sequencer);
	if (Extension && !RaiseIfRangeLinked(FunctionName) && !Extension->FrameSelectedKeys())
	{
		RaiseError(FunctionName, TEXT("No keys are selected in Sequencer or the Curve Editor"));
	}
}

double USequencerAnimToolsEditorLibrary::GetTimePosingWeight(ULevelSequence* LevelSequence, FFrameNumber Frame, EMovieSceneTimeUnit TimeUnit)
{
	using namespace UE::SequencerAnimTools::LibraryScripting;

	TSharedPtr<ISequencer> Sequencer;
	const UE::AIE::TimePosing::FTimePosingSequencerExtension* Extension = RequireTimePosing(LevelSequence, true, TEXT("GetTimePosingWeight"), Sequencer);
	if (!Extension)
	{
		return 0.0;
	}
	const UTimePosingData* Data = Extension->GetTool()->GetData();
	return Data->ComputeWeight(ToTickFrame(*LevelSequence->GetMovieScene(), Frame, TimeUnit)).Get(0.0);
}

void USequencerAnimToolsEditorLibrary::TimePoseActorWorldTransform(ULevelSequence* LevelSequence, AActor* Actor, FFrameNumber Frame, const FTransform& WorldTransform,
	EMovieSceneTimeUnit TimeUnit)
{
	using namespace UE::SequencerAnimTools::LibraryScripting;
	static const TCHAR* FunctionName = TEXT("TimePoseActorWorldTransform");

	TSharedPtr<ISequencer> Sequencer;
	const UE::AIE::TimePosing::FTimePosingSequencerExtension* Extension = RequireTimePosing(LevelSequence, true, FunctionName, Sequencer);
	if (!Extension)
	{
		return;
	}
	const UMovieScene& MovieScene = *LevelSequence->GetMovieScene();
	const FFrameNumber Tick = ToTickFrame(MovieScene, Frame, TimeUnit);
	if (!CheckInsideTimePosingWindow(*Extension->GetTool()->GetData(), MovieScene, Tick, TimeUnit, FunctionName))
	{
		return;
	}

	// The scope spreads the committed change at Tick when it ends.
	UE::AIE::TimePosing::FTimePosingOffFrameEditScope TimePosingScope(Sequencer, MakeArrayView(&Tick, 1));
	UControlRigSequencerEditorLibrary::SetActorWorldTransform(LevelSequence, Actor, Frame, WorldTransform, TimeUnit);
}

void USequencerAnimToolsEditorLibrary::TimePoseControlRigWorldTransform(ULevelSequence* LevelSequence, UControlRig* ControlRig, FName ControlName, FFrameNumber Frame,
	const FTransform& WorldTransform, EMovieSceneTimeUnit TimeUnit)
{
	using namespace UE::SequencerAnimTools::LibraryScripting;
	static const TCHAR* FunctionName = TEXT("TimePoseControlRigWorldTransform");

	TSharedPtr<ISequencer> Sequencer;
	const UE::AIE::TimePosing::FTimePosingSequencerExtension* Extension = RequireTimePosing(LevelSequence, true, FunctionName, Sequencer);
	if (!Extension)
	{
		return;
	}
	const UMovieScene& MovieScene = *LevelSequence->GetMovieScene();
	const FFrameNumber Tick = ToTickFrame(MovieScene, Frame, TimeUnit);
	if (!CheckInsideTimePosingWindow(*Extension->GetTool()->GetData(), MovieScene, Tick, TimeUnit, FunctionName))
	{
		return;
	}

	// The scope spreads the committed change at Tick when it ends.
	UE::AIE::TimePosing::FTimePosingOffFrameEditScope TimePosingScope(Sequencer, MakeArrayView(&Tick, 1));
	UControlRigSequencerEditorLibrary::SetControlRigWorldTransform(LevelSequence, ControlRig, ControlName, Frame, WorldTransform, TimeUnit, /*bSetKey*/ true);
}

FSequencerTimePosingSettings USequencerAnimToolsEditorLibrary::GetTimePosingSettings()
{
	const UTimePosingSettings* TimePosingSettings = GetDefault<UTimePosingSettings>();
	FSequencerTimePosingSettings Settings;
	Settings.CenterWidth = TimePosingSettings->TimePoseCenterWidth;
	Settings.FalloffWidth = TimePosingSettings->TimePoseFalloffWidth;
	Settings.Falloff = TimePosingSettings->Falloff;
	Settings.LinkMode = TimePosingSettings->LinkMode;
	Settings.bSetKeyOnBoundaries = TimePosingSettings->bSetKeyOnBoundaries;
	Settings.CenterColor = TimePosingSettings->CenterColor;
	Settings.FalloffColor = TimePosingSettings->FalloffColor;
	return Settings;
}

void USequencerAnimToolsEditorLibrary::SetTimePosingSettings(const FSequencerTimePosingSettings& InSettings)
{
	using namespace UE::SequencerAnimTools::LibraryScripting;
	static const TCHAR* FunctionName = TEXT("SetTimePosingSettings");

	if (!FMath::IsFinite(InSettings.CenterWidth) || InSettings.CenterWidth < 0.0)
	{
		RaiseError(FunctionName, TEXT("CenterWidth must be a finite value of 0 or more"));
		return;
	}
	if (!FMath::IsFinite(InSettings.FalloffWidth) || InSettings.FalloffWidth < 0.01)
	{
		RaiseError(FunctionName, TEXT("FalloffWidth must be a finite value of 0.01 or more"));
		return;
	}

	UTimePosingSettings* TimePosingSettings = GetMutableDefault<UTimePosingSettings>();
	TArray<FName> Changed;
	AssignIfChanged(TimePosingSettings->TimePoseCenterWidth, InSettings.CenterWidth, GET_MEMBER_NAME_CHECKED(UTimePosingSettings, TimePoseCenterWidth), Changed);
	AssignIfChanged(TimePosingSettings->TimePoseFalloffWidth, InSettings.FalloffWidth, GET_MEMBER_NAME_CHECKED(UTimePosingSettings, TimePoseFalloffWidth), Changed);
	AssignIfChanged(TimePosingSettings->Falloff, InSettings.Falloff, GET_MEMBER_NAME_CHECKED(UTimePosingSettings, Falloff), Changed);
	AssignIfChanged(TimePosingSettings->LinkMode, InSettings.LinkMode, GET_MEMBER_NAME_CHECKED(UTimePosingSettings, LinkMode), Changed);
	AssignIfChanged(TimePosingSettings->bSetKeyOnBoundaries, InSettings.bSetKeyOnBoundaries, GET_MEMBER_NAME_CHECKED(UTimePosingSettings, bSetKeyOnBoundaries), Changed);
	AssignIfChanged(TimePosingSettings->CenterColor, InSettings.CenterColor, GET_MEMBER_NAME_CHECKED(UTimePosingSettings, CenterColor), Changed);
	AssignIfChanged(TimePosingSettings->FalloffColor, InSettings.FalloffColor, GET_MEMBER_NAME_CHECKED(UTimePosingSettings, FalloffColor), Changed);
	if (Changed.IsEmpty())
	{
		return;
	}

	// Same notifications as the Time Posing menu, with one save.
	for (const FName& PropertyName : Changed)
	{
		FPropertyChangedEvent ChangedEvent(FindFProperty<FProperty>(UTimePosingSettings::StaticClass(), PropertyName));
		TimePosingSettings->PostEditChangeProperty(ChangedEvent);
	}
	TimePosingSettings->SaveConfig();
}

void USequencerAnimToolsEditorLibrary::TransformActorsAboutPivot(ULevelSequence* LevelSequence, const TArray<AActor*>& Actors, const TArray<FFrameNumber>& Frames,
	const FTransform& Delta, const FTransform& PivotTransform, bool bKeepOrientation, EMovieSceneTimeUnit TimeUnit)
{
	using namespace UE::SequencerAnimTools::LibraryScripting;
	static const TCHAR* FunctionName = TEXT("TransformActorsAboutPivot");

	const TSharedPtr<ISequencer> Sequencer = RequireFocusedSequencer(LevelSequence, FunctionName);
	if (!Sequencer.IsValid() || !UE::SequencerScripting::CheckObjectAccessForScripting(LevelSequence, true, TEXT("The level sequence is null")) || !LevelSequence)
	{
		return;
	}
	if (Actors.IsEmpty())
	{
		RaiseError(FunctionName, TEXT("Actors is empty"));
		return;
	}
	if (Frames.IsEmpty())
	{
		RaiseError(FunctionName, TEXT("Frames is empty"));
		return;
	}
	for (const AActor* Actor : Actors)
	{
		if (!UE::SequencerScripting::CheckObjectAccessForScripting(Actor, false, TEXT("An actor is null")))
		{
			return;
		}
	}

	TArray<AActor*> KeyableActors;
	TArray<FString> SkippedErrors;
	for (AActor* Actor : Actors)
	{
		FString KeyError = GetActorWorldTransformsKeyError(*Sequencer, *LevelSequence, *Actor);
		if (KeyError.IsEmpty())
		{
			KeyableActors.Add(Actor);
		}
		else
		{
			SkippedErrors.Add(MoveTemp(KeyError));
		}
	}
	if (KeyableActors.IsEmpty())
	{
		RaiseError(FunctionName, FString::Printf(TEXT("No actor can be keyed: %s"), *FString::Join(SkippedErrors, TEXT("; "))));
		return;
	}
	for (const FString& SkippedError : SkippedErrors)
	{
		UE_LOGF(LogSequencerAnimToolsLibrary, Error, "SequencerAnimToolsLibrary: %ls: %ls; the actor is skipped", FunctionName, *SkippedError);
	}

	const FTransform PivotInverse = PivotTransform.Inverse();
	TArray<TArray<FTransform>> NewTransforms;
	NewTransforms.Reserve(KeyableActors.Num());
	for (AActor* Actor : KeyableActors)
	{
		const TArray<FTransform> WorldTransforms = UControlRigSequencerEditorLibrary::GetActorWorldTransforms(LevelSequence, Actor, Frames, TimeUnit);
		if (WorldTransforms.Num() != Frames.Num())
		{
			return;
		}
		TArray<FTransform>& ActorTransforms = NewTransforms.AddDefaulted_GetRef();
		ActorTransforms.Reserve(Frames.Num());
		for (const FTransform& World : WorldTransforms)
		{
			const FTransform Moved = World * PivotInverse * Delta * PivotTransform;
			ActorTransforms.Add(bKeepOrientation ? FTransform(World.GetRotation(), Moved.GetLocation(), World.GetScale3D()) : Moved);
		}
	}

	const FScopedTransaction Transaction(NSLOCTEXT("SequencerAnimToolsEditorLibrary", "TransformActorsAboutPivot", "Transform Actors About Pivot"));
	for (int32 ActorIndex = 0; ActorIndex < KeyableActors.Num(); ++ActorIndex)
	{
		UControlRigSequencerEditorLibrary::SetActorWorldTransforms(LevelSequence, KeyableActors[ActorIndex], Frames, NewTransforms[ActorIndex], TimeUnit);
	}
}

void USequencerAnimToolsEditorLibrary::SetEditPivotToolActive(bool bActive)
{
	using namespace UE::SequencerAnimTools::LibraryScripting;
	static const TCHAR* FunctionName = TEXT("SetEditPivotToolActive");

	UInteractiveToolManager* ToolManager = UMotionTrailTool::GetLevelEditorToolManager();
	const bool bIsActive = ToolManager && ToolManager->GetActiveToolName(EToolSide::Left) == EditPivotToolName;
	if (bActive == bIsActive)
	{
		return;
	}
	if (!bActive)
	{
		if (ToolManager)
		{
			ToolManager->DeactivateTool(EToolSide::Left, EToolShutdownType::Completed);
		}
		return;
	}

	if (!ToolManager || FLevelEditorSequencerIntegration::Get().GetSequencers().IsEmpty())
	{
		RaiseError(FunctionName, TEXT("No level sequence is open in Sequencer"));
		return;
	}
	if (!ToolManager->SelectActiveToolType(EToolSide::Left, EditPivotToolName) || !ToolManager->ActivateTool(EToolSide::Left)
		|| ToolManager->GetActiveToolName(EToolSide::Left) != EditPivotToolName)
	{
		RaiseError(FunctionName, TEXT("The Edit Pivot tool did not start; select the actors or Control Rig controls to pivot first"));
	}
}

bool USequencerAnimToolsEditorLibrary::IsEditPivotToolActive()
{
	using namespace UE::SequencerAnimTools::LibraryScripting;
	UInteractiveToolManager* ToolManager = UMotionTrailTool::GetLevelEditorToolManager();
	return ToolManager && ToolManager->GetActiveToolName(EToolSide::Left) == EditPivotToolName;
}
