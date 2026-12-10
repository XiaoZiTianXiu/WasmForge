// Copyright Epic Games, Inc. All Rights Reserved.
// Use of this file is governed by the Unreal Engine End User License Agreement in LICENSE.txt (https://www.unrealengine.com/eula), unless a custom license from Epic governs your use.

#include "CurveEditorTweenModels.h"

#include "ContextAwareTweeningModel.h"
#include "CurveEditor.h"
#include "Math/Abstraction/TweenModelRegistry.h"
#include "Math/Models/CurveBufferTweenModel.h"
#include "Math/Models/CurveKeyOffsetTweenModel.h"
#include "Math/Models/CurveTimeOffsetTweenModel.h"
#include "Math/Models/EditorTweenModel.h"

namespace UE::CurveEditorTools
{
namespace TweenDetail
{
static TArray<TweeningUtilsEditor::FTweenModelUIEntry> MakeTweenModels(TWeakPtr<FCurveEditor> InCurveEditor)
{
	using namespace TweeningUtilsEditor;
	
	TArray<FTweenModelUIEntry> Result;
	const auto AddCurveTweenable = [&InCurveEditor, &Result]<EBlendFunction TBlendFunction>
	{
		using FModel = TEditorTweenModel<TContextAwareTweeningModel<TBlendFunction>>;
		TUniquePtr<FModel> TweenModel = MakeUnique<FModel>(
			InCurveEditor,			// TTransactionalTweenModelProxy
			InCurveEditor,			// TTangentFlatteningTweenProxy
			InCurveEditor			// FContextAwareTweeningModel
			);
		Result.Emplace(MoveTemp(TweenModel), FTweenModelDisplayInfo(TBlendFunction));
	};
	// EBlendFunction::BlendToMirror is not listed here: it needs a Control Rig, which this module cannot depend on, so
	// ControlRigEditor contributes it through FTweenModelRegistry (appended below) instead.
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
			InCurveEditor,		// TTransactionalTweenModelProxy
			InCurveEditor		// FCurveTimeOffsetTweenModel
			),
		FTweenModelDisplayInfo(EBlendFunction::TimeOffset)
	);
	AddCurveTweenable.template operator()<EBlendFunction::SmoothRough>();
	AddCurveTweenable.template operator()<EBlendFunction::ControlsToTween>();
	AddCurveTweenable.template operator()<EBlendFunction::BlendToTrajectory>();
	Result.Emplace(
		MakeUnique<TEditorTweenModel<FCurveNoiseTweenModel>>(
			InCurveEditor,		// TTransactionalTweenModelProxy
			InCurveEditor,		// TTangentFlatteningTweenProxy
			InCurveEditor		// FCurveNoiseTweenModel
			),
		FTweenModelDisplayInfo(EBlendFunction::BlendToNoise)
	);
	Result.Emplace(
		MakeUnique<TEditorTweenModel<FCurveWaveTweenModel>>(
			InCurveEditor,		// TTransactionalTweenModelProxy
			InCurveEditor,		// TTangentFlatteningTweenProxy
			InCurveEditor		// FCurveWaveTweenModel
			),
		FTweenModelDisplayInfo(EBlendFunction::BlendToWave)
	);
	Result.Emplace(
		MakeUnique<TEditorTweenModel<FCurveBufferTweenModel>>(
			InCurveEditor,		// TTransactionalTweenModelProxy
			InCurveEditor,		// TTangentFlatteningTweenProxy
			InCurveEditor		// FCurveBufferTweenModel
			),
		FTweenModelDisplayInfo(EBlendFunction::BlendToBuffer)
	);
	// Tween functions contributed by other modules, e.g. Control Rig's Blend To Mirror. This toolbar is built for every
	// curve editor in the editor, so the host identifier is what lets a contribution restrict itself to some of them.
	const TSharedPtr<FCurveEditor> CurveEditorPin = InCurveEditor.Pin();
	FTweenModelRegistry::Get().AppendRegisteredModels(
		CurveEditorPin ? CurveEditorPin->GetHostIdentifier() : NAME_None,
		TAttribute<TWeakPtr<FCurveEditor>>(InCurveEditor),
		Result
		);

	return Result;
}
}
	
FCurveEditorTweenModels::FCurveEditorTweenModels(TWeakPtr<FCurveEditor> InCurveEditor)
	: FTweenModelArray(TweenDetail::MakeTweenModels(InCurveEditor))
{}
}
