// Copyright Epic Games, Inc. All Rights Reserved.
// Use of this file is governed by the Unreal Engine End User License Agreement in LICENSE.txt (https://www.unrealengine.com/eula), unless a custom license from Epic governs your use.

#include "ControlRigTweenModels.h"

#include "ControlRigTweenModel.h"
#include "Math/Abstraction/TweenModelRegistry.h"
#include "Math/Abstraction/TweenRangeTemplates.h"
#include "Math/Models/CurveBufferTweenModel.h"
#include "Math/Models/CurveKeyOffsetTweenModel.h"
#include "Math/Models/CurveTimeOffsetTweenModel.h"
#include "Math/Models/EditorTweenModel.h"
#include "Misc/SequencerUtils.h"

namespace UE::ControlRigEditor
{
namespace TweenDetail
{
static TAttribute<TWeakPtr<FCurveEditor>> MakeCurveEditorAttribute(TAttribute<TWeakPtr<ISequencer>> InSequencerAttr)
{
	return TAttribute<TWeakPtr<FCurveEditor>>::CreateLambda([SequencerAttr = InSequencerAttr]
	{
		const TSharedPtr<ISequencer> SequencerPin = SequencerAttr.Get().Pin();
		return GetCurveEditorFromSequencer(SequencerPin);
	});
}

static TArray<TweeningUtilsEditor::FTweenModelUIEntry> MakeTweenModels(
	const TAttribute<TWeakPtr<ISequencer>>& InSequencerAttr, const TSharedRef<FControlRigEditMode>& InOwningEditMode
	)
{
	using namespace TweeningUtilsEditor;

	TArray<FTweenModelUIEntry> Result;
	const TAttribute<TWeakPtr<FCurveEditor>> CurveEditorAttr = MakeCurveEditorAttribute(InSequencerAttr);
	const auto AddCurveTweenable = [&InSequencerAttr, &InOwningEditMode, &CurveEditorAttr, &Result]<EBlendFunction TBlendFunction>
	{
		using FModel = TEditorTweenModel<TControlRigTweenModel<TBlendFunction>>;
		TUniquePtr<FModel> TweenModel = MakeUnique<FModel>(
			CurveEditorAttr,										// TTransactionalTweenModelProxy
			CurveEditorAttr,										// TTangentFlatteningTweenProxy
			InSequencerAttr, InOwningEditMode						// FControlRigTweenModel
			);
		Result.Emplace(MoveTemp(TweenModel), FTweenModelDisplayInfo(TBlendFunction));
	};
	static_assert(static_cast<int32>(EBlendFunction::Num) == 15, "You probably want to add the new tween function here.");

	// Could use TweeningUtilsEditor::ForEachCurveTweenable, but the functions are supposed to be listed in this specific order.
	AddCurveTweenable.template operator()<EBlendFunction::BlendNeighbor>();
	AddCurveTweenable.template operator()<EBlendFunction::ScaleFromNeighborLeft>();
	AddCurveTweenable.template operator()<EBlendFunction::ScaleFromNeighborRight>();
	AddCurveTweenable.template operator()<EBlendFunction::PushPull>();
	AddCurveTweenable.template operator()<EBlendFunction::BlendEase>();
	AddCurveTweenable.template operator()<EBlendFunction::EasyEase>();
	AddCurveTweenable.template operator()<EBlendFunction::BlendRelative>();
	Result.Emplace(
		MakeUnique<TEditorTweenModelNoTangentFlattening<FCurveTimeOffsetTweenModel>>(
			CurveEditorAttr,		// TTransactionalTweenModelProxy
			CurveEditorAttr			// FCurveTimeOffsetTweenModel
			),
		FTweenModelDisplayInfo(EBlendFunction::TimeOffset)
	);
	AddCurveTweenable.template operator()<EBlendFunction::SmoothRough>();
	AddCurveTweenable.template operator()<EBlendFunction::ControlsToTween>();
	AddCurveTweenable.template operator()<EBlendFunction::BlendToTrajectory>();
	Result.Emplace(
		MakeUnique<TEditorTweenModel<FCurveNoiseTweenModel>>(
			CurveEditorAttr,		// TTransactionalTweenModelProxy
			CurveEditorAttr,		// TTangentFlatteningTweenProxy
			CurveEditorAttr			// FCurveNoiseTweenModel
			),
		FTweenModelDisplayInfo(EBlendFunction::BlendToNoise)
	);
	Result.Emplace(
		MakeUnique<TEditorTweenModel<FCurveWaveTweenModel>>(
			CurveEditorAttr,		// TTransactionalTweenModelProxy
			CurveEditorAttr,		// TTangentFlatteningTweenProxy
			CurveEditorAttr			// FCurveWaveTweenModel
			),
		FTweenModelDisplayInfo(EBlendFunction::BlendToWave)
	);
	Result.Emplace(
		MakeUnique<TEditorTweenModel<FCurveBufferTweenModel>>(
			CurveEditorAttr,		// TTransactionalTweenModelProxy
			CurveEditorAttr,		// TTangentFlatteningTweenProxy
			CurveEditorAttr			// FCurveBufferTweenModel
			),
		FTweenModelDisplayInfo(EBlendFunction::BlendToBuffer)
	);
	// Tween functions contributed by other modules, e.g. Blend To Mirror. Registered from FControlRigEditorModule so
	// that the Curve Editor's toolbar lists them too - see FTweenModelRegistry.
	FTweenModelRegistry::Get().AppendRegisteredModels(GetControlRigTweenToolbarHostId(), CurveEditorAttr, Result);

	return Result;
}
}

FControlRigTweenModels::FControlRigTweenModels(
	const TAttribute<TWeakPtr<ISequencer>>& InSequencerAttr, const TSharedRef<FControlRigEditMode>& InOwningEditMode
	)
	: FTweenModelArray(TweenDetail::MakeTweenModels(InSequencerAttr, InOwningEditMode))
{}
}
