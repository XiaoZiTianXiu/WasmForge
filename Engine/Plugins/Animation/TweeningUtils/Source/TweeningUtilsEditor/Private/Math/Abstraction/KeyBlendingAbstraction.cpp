// Copyright Epic Games, Inc. All Rights Reserved.
// Use of this file is governed by the Unreal Engine End User License Agreement in LICENSE.txt (https://www.unrealengine.com/eula), unless a custom license from Epic governs your use.

#include "Math/Abstraction/KeyBlendingAbstraction.h"

#include "Containers/UnrealString.h"
#include "Internationalization/Internationalization.h"
#include "Internationalization/Text.h"
#include "Math/Color.h"
#include "Misc/Optional.h"
#include "Styling/SlateBrush.h"
#include "Templates/SharedPointer.h"
#include "TweeningUtilsCommands.h"
#include "TweeningUtilsStyle.h"

#define LOCTEXT_NAMESPACE "FStaticBlendFunctionData"

namespace UE::TweeningUtilsEditor
{
struct FStaticBlendFunctionData
{
	const EBlendFunction Type;
	const TWeakPtr<FUICommandInfo> Command; // Don't keep the command in a strong pointer case FTweeningUtilsCommands singleton gets destroyed
	const FText Label;
	const FText Abbreviation;
	const FText Description;
	const FString StringEncoding;
	const FString StyleBaseName;
	
	FStaticBlendFunctionData(
		EBlendFunction InType,
		TSharedPtr<FUICommandInfo> InCommand,
		FText InLabel,
		FText InAbbreviation,
		FText InDescription,
		FString InStringEncoding
		)
		: Type(InType)
		, Command(MoveTemp(InCommand))
		, Label(MoveTemp(InLabel))
		, Abbreviation(MoveTemp(InAbbreviation))
		, Description(MoveTemp(InDescription))
		, StringEncoding(MoveTemp(InStringEncoding))
		, StyleBaseName(FString::Printf(TEXT("TweeningUtils.%s"), InCommand ? *InCommand->GetCommandName().ToString() : TEXT("")))
	{
		check(InCommand.IsValid());
	}
	
	const FSlateBrush* GetUntintedIconForTweenFunction() const
	{
		const FString StyleString = StyleBaseName + TEXT(".Icon");
		return FTweeningUtilsStyle::Get().GetBrush(*StyleString);
	}

	FLinearColor GetTintColorForTweenFunction() const
	{
		const FString StyleString = StyleBaseName + TEXT(".Color");
		return FTweeningUtilsStyle::Get().GetColor(*StyleString);
	}
};

static FStaticBlendFunctionData& GetFunctionData(EBlendFunction InFunction)
{
	static_assert(static_cast<int32>(EBlendFunction::Num) == 15, "Extend this array");
	constexpr int32 Num = static_cast<int32>(EBlendFunction::Num);
	static FStaticBlendFunctionData Data[Num] =
	{
		FStaticBlendFunctionData(
			EBlendFunction::BlendNeighbor, FTweeningUtilsCommands::Get().SetTweenBlendNeighbor,
			LOCTEXT("BlendNeighbor.Label", "Blend Neighbor"),
			LOCTEXT("BlendNeighbour.Abbreviation", "BN"),
			LOCTEXT("BlendNeighbour.Description", "Blend to the next or previous values for selected keys."),
			TEXT("BlendNeighbour")
		),
		FStaticBlendFunctionData(
			EBlendFunction::PushPull, FTweeningUtilsCommands::Get().SetTweenPushPull,
			LOCTEXT("PushPull.Label", "Push / Pull"),
			LOCTEXT("PushPull.Abbreviation", "PP"),
			LOCTEXT("PushPull.Description", "Push or pull the values to the interpolation between the previous and next keys"),
			TEXT("PushPull")
		),
		FStaticBlendFunctionData(
			EBlendFunction::BlendEase, FTweeningUtilsCommands::Get().SetTweenBlendEase,
			LOCTEXT("BlendEase.Label", "Blend Ease"),
			LOCTEXT("BlendEase.Abbreviation", "BE"),
			LOCTEXT("BlendEase.Description", "Blend with an ease falloff to the next or previous value for selected keys"),
			TEXT("BlendEase")
		),
		FStaticBlendFunctionData(
			EBlendFunction::ControlsToTween, FTweeningUtilsCommands::Get().SetControlsToTween,
			LOCTEXT("ControlsToTween.Label", "Tween"),
			LOCTEXT("ControlsToTween.Abbreviation", "TW"),
			LOCTEXT("ControlsToTween.Description", "Interpolates between the previous and next keys"),
			TEXT("Tween")
		),
		FStaticBlendFunctionData(
			EBlendFunction::BlendRelative, FTweeningUtilsCommands::Get().SetTweenBlendRelative,
			LOCTEXT("BlendRelative.Label", "Move Relative"),
			LOCTEXT("BlendRelative.Abbreviation", "BR"),
			LOCTEXT("BlendRelative.Description", "Move relative to the next or previous value for selected keys"),
			TEXT("BlendRelative")
		),
		FStaticBlendFunctionData(
			EBlendFunction::SmoothRough, FTweeningUtilsCommands::Get().SetTweenSmoothRough,
			LOCTEXT("SmoothRough.Label", "Smooth Rough"),
			LOCTEXT("SmoothRough.Abbreviation", "SR"),
			LOCTEXT("SmoothRough.Description", "Push adjacent blended keys further together or apart. Smooth is useful for softening noise, like in mocap animations."),
			TEXT("SmoothRough")
		),
		FStaticBlendFunctionData(
			EBlendFunction::TimeOffset, FTweeningUtilsCommands::Get().SetTweenTimeOffset,
			LOCTEXT("TimeOffset.Label", "Time Offset"),
			LOCTEXT("TimeOffset.Abbreviation", "TO"),
			LOCTEXT("TimeOffset.Description", "Shifts the curve to the left / right by changing the keys' Y values and maintaining frame position."),
			TEXT("TimeOffset")
		),
		FStaticBlendFunctionData(
			EBlendFunction::EasyEase, FTweeningUtilsCommands::Get().SetTweenEasyEase,
			LOCTEXT("EasyEase.Label", "Easy Ease"),
			LOCTEXT("EasyEase.Abbreviation", "EE"),
			LOCTEXT("EasyEase.Description", "Re-positions blended keys onto an ease-in/ease-out S-curve between the previous and next keys, speeding up in the middle."),
			TEXT("EasyEase")
		),
		FStaticBlendFunctionData(
			EBlendFunction::BlendToTrajectory, FTweeningUtilsCommands::Get().SetTweenBlendToTrajectory,
			LOCTEXT("BlendToTrajectory.Label", "Blend To Trajectory"),
			LOCTEXT("BlendToTrajectory.Abbreviation", "BT"),
			LOCTEXT("BlendToTrajectory.Description", "Blends keys onto the trajectory line through the two keys before (+) or after (-) the selection."),
			TEXT("BlendToTrajectory")
		),
		FStaticBlendFunctionData(
			EBlendFunction::BlendToNoise, FTweeningUtilsCommands::Get().SetTweenBlendToNoise,
			LOCTEXT("BlendToNoise.Label", "Blend To Noise"),
			LOCTEXT("BlendToNoise.Abbreviation", "BNO"),
			LOCTEXT("BlendToNoise.Description", "Offsets the selected keys by Perlin noise sampled at each key's frame number, with a fresh random seed each drag."),
			TEXT("BlendToNoise")
		),
		FStaticBlendFunctionData(
			EBlendFunction::BlendToWave, FTweeningUtilsCommands::Get().SetTweenBlendToWave,
			LOCTEXT("BlendToWave.Label", "Blend To Wave"),
			LOCTEXT("BlendToWave.Abbreviation", "BW"),
			LOCTEXT("BlendToWave.Description", "Offsets the selected keys along a sinusoid sampled at each key's frame number."),
			TEXT("BlendToWave")
		),
		FStaticBlendFunctionData(
			EBlendFunction::BlendToBuffer, FTweeningUtilsCommands::Get().SetTweenBlendToBuffer,
			LOCTEXT("BlendToBuffer.Label", "Blend To Buffer"),
			LOCTEXT("BlendToBuffer.Abbreviation", "BB"),
			LOCTEXT("BlendToBuffer.Description", "Blends the selected keys (or all drawn curves, if none are selected) toward their buffered curves."),
			TEXT("BlendToBuffer")
		),
		FStaticBlendFunctionData(
			EBlendFunction::ScaleFromNeighborLeft, FTweeningUtilsCommands::Get().SetTweenScaleFromNeighborLeft,
			LOCTEXT("ScaleFromNeighborLeft.Label", "Scale From Neighbor Left"),
			LOCTEXT("ScaleFromNeighborLeft.Abbreviation", "SNL"),
			LOCTEXT("ScaleFromNeighborLeft.Description", "Scales the selected keys toward the unselected key on their left, landing on it at half strength and overshooting at full."),
			TEXT("ScaleFromNeighborLeft")
		),
		FStaticBlendFunctionData(
			EBlendFunction::ScaleFromNeighborRight, FTweeningUtilsCommands::Get().SetTweenScaleFromNeighborRight,
			LOCTEXT("ScaleFromNeighborRight.Label", "Scale From Neighbor Right"),
			LOCTEXT("ScaleFromNeighborRight.Abbreviation", "SNR"),
			LOCTEXT("ScaleFromNeighborRight.Description", "Scales the selected keys toward the unselected key on their right, landing on it at half strength and overshooting at full."),
			TEXT("ScaleFromNeighborRight")
		),
		FStaticBlendFunctionData(
			EBlendFunction::BlendToMirror, FTweeningUtilsCommands::Get().SetTweenBlendToMirror,
			LOCTEXT("BlendToMirror.Label", "Blend To Mirror"),
			LOCTEXT("BlendToMirror.Abbreviation", "BM"),
			LOCTEXT("BlendToMirror.Description", "Blends the selected keys (or the selected controls at the current time) toward their mirrored pose."),
			TEXT("BlendToMirror")
		)
	};

	const int32 Index = static_cast<int32>(InFunction);
	return Data[Index];
}

FString BlendFunctionToString(EBlendFunction InFunction)
{
	return GetFunctionData(InFunction).StringEncoding;
}

TOptional<EBlendFunction> LexBlendFunction(const FString& InString)
{
	for (int32 FuncIndex = 0; FuncIndex < static_cast<int32>(EBlendFunction::Num); ++FuncIndex)
	{
		const EBlendFunction Function = static_cast<EBlendFunction>(FuncIndex);
		if (InString == GetFunctionData(Function).StringEncoding)
		{
			return Function;
		}
	}
	return {};
}

TSharedPtr<FUICommandInfo> GetCommandForBlendFunction(EBlendFunction InFunction)
{
	const TSharedPtr<FUICommandInfo> Command = GetFunctionData(InFunction).Command.Pin();
	ensure(Command);
	return Command;
}

const FSlateBrush* GetUntintedIconForTweenFunction(EBlendFunction InFunction)
{
	return GetFunctionData(InFunction).GetUntintedIconForTweenFunction();
}

FLinearColor GetTintColorForTweenFunction(EBlendFunction InFunction)
{
	return GetFunctionData(InFunction).GetTintColorForTweenFunction();
}
	
FText GetLabelForBlendFunction(EBlendFunction InFunction)
{
	return GetFunctionData(InFunction).Label;
}

FText GetAbbreviationForBlendFunction(EBlendFunction InFunction)
{
	return GetFunctionData(InFunction).Abbreviation;
}

FText GetDescriptionForBlendFunction(EBlendFunction InFunction)
{
	return GetFunctionData(InFunction).Description;
}
}

#undef LOCTEXT_NAMESPACE