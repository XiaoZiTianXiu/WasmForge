// Copyright Epic Games, Inc. All Rights Reserved.
// Use of this file is governed by the Unreal Engine End User License Agreement in LICENSE.txt (https://www.unrealengine.com/eula), unless a custom license from Epic governs your use.

#include "TimePosing/TimePosingColor.h"

#include "ISequencer.h"
#include "MVVM/ViewModels/SequencerEditorViewModel.h"
#include "Styling/StyleColors.h"
#include "TimePosing/Sequencer/TimePosingSequencerExtension.h"
#include "TimePosing/TimePosingData.h"
#include "TimePosing/TimePosingSettings.h"
#include "TimePosing/TimePosingTool.h"

namespace UE::AIE::TimePosing
{
	const UTimePosingData* FindActiveTimePosingData(const TSharedPtr<ISequencer>& InSequencer)
	{
		const FTimePosingSequencerExtension* Extension = FTimePosingSequencerExtension::FindActive(InSequencer);
		return Extension ? Extension->GetTool()->GetData() : nullptr;
	}

	TOptional<FLinearColor> GetTimePosingColor(const UTimePosingData& InData, FFrameNumber InFrame, const FLinearColor& InNormalColor)
	{
		const TOptional<double> Weight = InData.ComputeWeight(InFrame);
		if (!Weight.IsSet())
		{
			return TOptional<FLinearColor>();
		}

		const UTimePosingSettings* Settings = GetDefault<UTimePosingSettings>();
		const FLinearColor CenterColor = Settings ? Settings->CenterColor : DefaultCenterColor;
		const FLinearColor FalloffColor = Settings ? Settings->FalloffColor : DefaultFalloffColor;

		// Falloff blends from the timeline background (theme Panel color: Sequencer, curve editor, simple view) like the timeline band.
		const FLinearColor BackgroundColor = FStyleColors::Panel.GetSpecifiedColor();
		const bool bInCenter = InFrame >= InData.MiddleLeft && InFrame <= InData.MiddleRight;
		FLinearColor Color = bInCenter ? CenterColor : FMath::Lerp(BackgroundColor, FalloffColor, static_cast<float>(*Weight));
		Color.A = InNormalColor.A;
		return Color;
	}

	uint32 GetTimePosingColorHash(const TSharedPtr<ISequencer>& InSequencer)
	{
		const UTimePosingData* Data = FindActiveTimePosingData(InSequencer);
		if (!Data)
		{
			return 0;
		}

		uint32 Hash = HashCombine(GetTypeHash(Data->FarLeft), GetTypeHash(Data->MiddleLeft));
		Hash = HashCombine(Hash, GetTypeHash(Data->MiddleRight));
		Hash = HashCombine(Hash, GetTypeHash(Data->FarRight));
		Hash = HashCombine(Hash, GetTypeHash(FStyleColors::Panel.GetSpecifiedColor()));
		if (const UTimePosingSettings* Settings = GetDefault<UTimePosingSettings>())
		{
			Hash = HashCombine(Hash, GetTypeHash(Settings->CenterColor));
			Hash = HashCombine(Hash, GetTypeHash(Settings->FalloffColor));
			Hash = HashCombine(Hash, GetTypeHash(static_cast<uint8>(Settings->Falloff)));
		}
		return Hash == 0 ? 1 : Hash;
	}
}
