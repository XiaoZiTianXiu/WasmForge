// Copyright Epic Games, Inc. All Rights Reserved.
// Use of this file is governed by the Unreal Engine End User License Agreement in LICENSE.txt (https://www.unrealengine.com/eula), unless a custom license from Epic governs your use.

#include "CurveAtlasToolset.h"

#include "Curves/CurveLinearColor.h"
#include "Curves/CurveLinearColorAtlas.h"
#include "Factories/CurveFactory.h"
#include "Factories/CurveLinearColorAtlasFactory.h"
#include "Kismet/KismetSystemLibrary.h"
#include "ToolsetRegistry/AssetHelpers.h"

namespace CurveAtlasToolsetPrivate
{
	constexpr int32 NumColorChannels = 3;

	/** Channels of a gradient: red, green, blue and alpha, in UCurveLinearColor::FloatCurves order. */
	constexpr int32 NumGradientChannels = 4;

	static_assert(
		sizeof(UCurveLinearColor::FloatCurves) / sizeof(FRichCurve) == NumGradientChannels,
		"EColorCurveChannel must cover exactly the channels of UCurveLinearColor::FloatCurves.");

	const TCHAR* const ChannelKeysHint = TEXT("Read this gradient with GetChannelKeys instead.");

	/** EColorCurveChannel values are the R, G, B, A index order of UCurveLinearColor::FloatCurves. */
	FRichCurve& ChannelCurve(UCurveLinearColor* Gradient, EColorCurveChannel Channel)
	{
		return Gradient->FloatCurves[static_cast<int32>(Channel)];
	}

	/**
	 * Broadcasts that a gradient changed, which rebuilds the texture of every atlas holding it.
	 */
	void NotifyGradientChanged(UCurveLinearColor* Gradient)
	{
		Gradient->OnCurveChanged(Gradient->GetCurves());
	}

	/**
	 * True when a key's shape is fully determined by its time, value and interpolation mode, so a
	 * stop can represent it without discarding authored tangents. Linear and constant keys ignore
	 * their tangents. Cubic keys qualify only for RCTM_Auto, the sole tangent mode that
	 * FRichCurve::AutoSetTangents recomputes, and only while unweighted.
	 */
	bool IsStopRepresentable(const FRichCurveKey& Key)
	{
		if (Key.InterpMode != RCIM_Cubic)
		{
			return true;
		}
		return Key.TangentMode == RCTM_Auto && Key.TangentWeightMode == RCTWM_WeightedNone;
	}

	/** Raises unless each time is strictly greater than the one before it. */
	bool ValidateStrictlyIncreasing(TConstArrayView<float> Times)
	{
		for (int32 Index = 1; Index < Times.Num(); ++Index)
		{
			if (Times[Index] <= Times[Index - 1])
			{
				UKismetSystemLibrary::RaiseScriptError(FString::Printf(
					TEXT("Times must strictly increase, but entry %d is at %f and entry %d is at %f."),
					Index - 1, Times[Index - 1], Index, Times[Index]));
				return false;
			}
		}
		return true;
	}

	/** Clears a channel and rebuilds it from times, values and interpolation modes. */
	void RebuildChannel(
		FRichCurve& Curve, TConstArrayView<float> Times, TConstArrayView<float> Values,
		TConstArrayView<TEnumAsByte<ERichCurveInterpMode>> InterpModes)
	{
		Curve.Reset();
		for (int32 Index = 0; Index < Times.Num(); ++Index)
		{
			const FKeyHandle Handle = Curve.AddKey(Times[Index], Values[Index]);
			Curve.SetKeyInterpMode(Handle, InterpModes[Index], /*bAutoSetTangents=*/false);
		}
		Curve.AutoSetTangents();
	}
}

UCurveLinearColorAtlas* UCurveAtlasToolset::CreateAtlas(
	const FString& FolderPath, const FString& AssetName, int32 TextureSize)
{
	if (TextureSize < 2)
	{
		UKismetSystemLibrary::RaiseScriptError(FString::Printf(
			TEXT("TextureSize must be at least 2, but %d was given."), TextureSize));
		return nullptr;
	}

	UCurveLinearColorAtlasFactory* Factory = NewObject<UCurveLinearColorAtlasFactory>();
	Factory->Width = TextureSize;

	return Cast<UCurveLinearColorAtlas>(
		UE::ToolsetRegistry::CreateAsset(FolderPath, AssetName, UCurveLinearColorAtlas::StaticClass(), Factory));
}

TArray<UCurveLinearColor*> UCurveAtlasToolset::GetGradients(UCurveLinearColorAtlas* Atlas)
{
	if (!Atlas)
	{
		UKismetSystemLibrary::RaiseScriptError(TEXT("Atlas must not be null."));
		return {};
	}

	TArray<UCurveLinearColor*> Gradients;
	Gradients.Reserve(Atlas->GradientCurves.Num());
	for (const TObjectPtr<UCurveLinearColor>& Gradient : Atlas->GradientCurves)
	{
		Gradients.Add(Gradient);
	}
	return Gradients;
}

void UCurveAtlasToolset::SetGradients(
	UCurveLinearColorAtlas* Atlas, const TArray<UCurveLinearColor*>& Gradients)
{
	if (!Atlas)
	{
		UKismetSystemLibrary::RaiseScriptError(TEXT("Atlas must not be null."));
		return;
	}

	for (int32 Index = 0; Index < Gradients.Num(); ++Index)
	{
		if (!Gradients[Index])
		{
			UKismetSystemLibrary::RaiseScriptError(
				FString::Printf(TEXT("Gradient at index %d is null."), Index));
			return;
		}

		// A gradient occupies exactly one row, and the atlas resolves a curve to its row by
		// searching for the first match, so a repeat would leave one of the rows unreachable.
		const int32 FirstIndex = Gradients.Find(Gradients[Index]);
		if (FirstIndex != Index)
		{
			UKismetSystemLibrary::RaiseScriptError(FString::Printf(
				TEXT("Gradient \"%s\" appears at both index %d and index %d; each gradient may "
					 "occupy only one row."),
				*Gradients[Index]->GetName(), FirstIndex, Index));
			return;
		}
	}

	Atlas->Modify();
	Atlas->GradientCurves.Reset(Gradients.Num());
	for (UCurveLinearColor* Gradient : Gradients)
	{
		Atlas->GradientCurves.Add(Gradient);
	}

	// Route the change through PostEditChangeProperty so the atlas re-hooks its curve-update
	// delegates and rebuilds its texture exactly as an edit in the details panel would.
	FProperty* Property = UCurveLinearColorAtlas::StaticClass()->FindPropertyByName(
		GET_MEMBER_NAME_CHECKED(UCurveLinearColorAtlas, GradientCurves));
	FPropertyChangedEvent PropertyChangedEvent(Property, EPropertyChangeType::ValueSet);
	Atlas->PostEditChangeProperty(PropertyChangedEvent);
}

void UCurveAtlasToolset::AddGradient(UCurveLinearColorAtlas* Atlas, UCurveLinearColor* Gradient)
{
	if (!Atlas)
	{
		UKismetSystemLibrary::RaiseScriptError(TEXT("Atlas must not be null."));
		return;
	}
	if (!Gradient)
	{
		UKismetSystemLibrary::RaiseScriptError(TEXT("Gradient must not be null."));
		return;
	}

	TArray<UCurveLinearColor*> Gradients = GetGradients(Atlas);
	if (Gradients.Contains(Gradient))
	{
		UKismetSystemLibrary::RaiseScriptError(FString::Printf(
			TEXT("Gradient \"%s\" is already in the atlas at row %d."),
			*Gradient->GetName(), Gradients.Find(Gradient)));
		return;
	}

	Gradients.Add(Gradient);
	SetGradients(Atlas, Gradients);
}

void UCurveAtlasToolset::RemoveGradient(UCurveLinearColorAtlas* Atlas, UCurveLinearColor* Gradient)
{
	if (!Atlas)
	{
		UKismetSystemLibrary::RaiseScriptError(TEXT("Atlas must not be null."));
		return;
	}
	if (!Gradient)
	{
		UKismetSystemLibrary::RaiseScriptError(TEXT("Gradient must not be null."));
		return;
	}

	TArray<UCurveLinearColor*> Gradients = GetGradients(Atlas);
	if (Gradients.Remove(Gradient) == 0)
	{
		UKismetSystemLibrary::RaiseScriptError(FString::Printf(
			TEXT("Gradient \"%s\" is not in the atlas."), *Gradient->GetName()));
		return;
	}

	SetGradients(Atlas, Gradients);
}

UCurveLinearColor* UCurveAtlasToolset::CreateGradient(const FString& FolderPath, const FString& AssetName)
{
	return Cast<UCurveLinearColor>(UE::ToolsetRegistry::CreateAsset(
		FolderPath, AssetName, UCurveLinearColor::StaticClass(), NewObject<UCurveLinearColorFactory>()));
}

TArray<FColorGradientStop> UCurveAtlasToolset::GetColorStops(UCurveLinearColor* Gradient)
{
	using namespace CurveAtlasToolsetPrivate;

	if (!Gradient)
	{
		UKismetSystemLibrary::RaiseScriptError(TEXT("Gradient must not be null."));
		return {};
	}

	const TArray<FRichCurveKey>& RedKeys =
		ChannelCurve(Gradient, EColorCurveChannel::Red).GetConstRefOfKeys();
	const TArray<FRichCurveKey>& GreenKeys =
		ChannelCurve(Gradient, EColorCurveChannel::Green).GetConstRefOfKeys();
	const TArray<FRichCurveKey>& BlueKeys =
		ChannelCurve(Gradient, EColorCurveChannel::Blue).GetConstRefOfKeys();

	if (GreenKeys.Num() != RedKeys.Num() || BlueKeys.Num() != RedKeys.Num())
	{
		UKismetSystemLibrary::RaiseScriptError(FString::Printf(
			TEXT("Red, green and blue have %d, %d and %d keys, so they do not form color stops. %s"),
			RedKeys.Num(), GreenKeys.Num(), BlueKeys.Num(), ChannelKeysHint));
		return {};
	}

	TArray<FColorGradientStop> Stops;
	Stops.Reserve(RedKeys.Num());
	for (int32 Index = 0; Index < RedKeys.Num(); ++Index)
	{
		const FRichCurveKey& Red = RedKeys[Index];
		const FRichCurveKey& Green = GreenKeys[Index];
		const FRichCurveKey& Blue = BlueKeys[Index];

		if (Green.Time != Red.Time || Blue.Time != Red.Time)
		{
			UKismetSystemLibrary::RaiseScriptError(FString::Printf(
				TEXT("Key %d is at time %f on red, %f on green and %f on blue, so it does not form "
					 "a color stop. %s"),
				Index, Red.Time, Green.Time, Blue.Time, ChannelKeysHint));
			return {};
		}

		if (Green.InterpMode != Red.InterpMode || Blue.InterpMode != Red.InterpMode)
		{
			UKismetSystemLibrary::RaiseScriptError(FString::Printf(
				TEXT("The key at time %f interpolates differently on each channel, which a color "
					 "stop cannot represent. %s"),
				Red.Time, ChannelKeysHint));
			return {};
		}

		if (!IsStopRepresentable(Red) || !IsStopRepresentable(Green) || !IsStopRepresentable(Blue))
		{
			UKismetSystemLibrary::RaiseScriptError(FString::Printf(
				TEXT("The key at time %f has authored tangents, which a color stop cannot "
					 "represent. %s"),
				Red.Time, ChannelKeysHint));
			return {};
		}

		FColorGradientStop& Stop = Stops.AddDefaulted_GetRef();
		Stop.Time = Red.Time;
		Stop.Color = FLinearColor(Red.Value, Green.Value, Blue.Value, 1.0f);
		Stop.InterpMode = Red.InterpMode;
	}
	return Stops;
}

void UCurveAtlasToolset::SetColorStops(
	UCurveLinearColor* Gradient, const TArray<FColorGradientStop>& Stops)
{
	using namespace CurveAtlasToolsetPrivate;

	if (!Gradient)
	{
		UKismetSystemLibrary::RaiseScriptError(TEXT("Gradient must not be null."));
		return;
	}

	TArray<float> Times;
	TArray<TEnumAsByte<ERichCurveInterpMode>> InterpModes;
	TArray<float> ChannelValues[NumColorChannels];
	Times.Reserve(Stops.Num());
	InterpModes.Reserve(Stops.Num());
	for (const FColorGradientStop& Stop : Stops)
	{
		Times.Add(Stop.Time);
		InterpModes.Add(Stop.InterpMode);
		ChannelValues[0].Add(Stop.Color.R);
		ChannelValues[1].Add(Stop.Color.G);
		ChannelValues[2].Add(Stop.Color.B);
	}

	if (!ValidateStrictlyIncreasing(Times))
	{
		return;
	}

	Gradient->Modify();
	for (int32 Channel = 0; Channel < NumColorChannels; ++Channel)
	{
		RebuildChannel(ChannelCurve(Gradient, static_cast<EColorCurveChannel>(Channel)),
			Times, ChannelValues[Channel], InterpModes);
	}
	NotifyGradientChanged(Gradient);
}

TArray<FAlphaGradientStop> UCurveAtlasToolset::GetAlphaStops(UCurveLinearColor* Gradient)
{
	using namespace CurveAtlasToolsetPrivate;

	if (!Gradient)
	{
		UKismetSystemLibrary::RaiseScriptError(TEXT("Gradient must not be null."));
		return {};
	}

	const TArray<FRichCurveKey>& AlphaKeys =
		ChannelCurve(Gradient, EColorCurveChannel::Alpha).GetConstRefOfKeys();

	TArray<FAlphaGradientStop> Stops;
	Stops.Reserve(AlphaKeys.Num());
	for (const FRichCurveKey& Key : AlphaKeys)
	{
		if (!IsStopRepresentable(Key))
		{
			UKismetSystemLibrary::RaiseScriptError(FString::Printf(
				TEXT("The alpha key at time %f has authored tangents, which an alpha stop cannot "
					 "represent. %s"),
				Key.Time, ChannelKeysHint));
			return {};
		}

		FAlphaGradientStop& Stop = Stops.AddDefaulted_GetRef();
		Stop.Time = Key.Time;
		Stop.Alpha = Key.Value;
		Stop.InterpMode = Key.InterpMode;
	}
	return Stops;
}

void UCurveAtlasToolset::SetAlphaStops(
	UCurveLinearColor* Gradient, const TArray<FAlphaGradientStop>& Stops)
{
	using namespace CurveAtlasToolsetPrivate;

	if (!Gradient)
	{
		UKismetSystemLibrary::RaiseScriptError(TEXT("Gradient must not be null."));
		return;
	}

	TArray<float> Times;
	TArray<float> Values;
	TArray<TEnumAsByte<ERichCurveInterpMode>> InterpModes;
	Times.Reserve(Stops.Num());
	Values.Reserve(Stops.Num());
	InterpModes.Reserve(Stops.Num());
	for (const FAlphaGradientStop& Stop : Stops)
	{
		Times.Add(Stop.Time);
		Values.Add(Stop.Alpha);
		InterpModes.Add(Stop.InterpMode);
	}

	if (!ValidateStrictlyIncreasing(Times))
	{
		return;
	}

	Gradient->Modify();
	RebuildChannel(ChannelCurve(Gradient, EColorCurveChannel::Alpha), Times, Values, InterpModes);
	NotifyGradientChanged(Gradient);
}

TArray<FRichCurveKey> UCurveAtlasToolset::GetChannelKeys(
	UCurveLinearColor* Gradient, EColorCurveChannel Channel)
{
	using namespace CurveAtlasToolsetPrivate;

	if (!Gradient)
	{
		UKismetSystemLibrary::RaiseScriptError(TEXT("Gradient must not be null."));
		return {};
	}

	return ChannelCurve(Gradient, Channel).GetCopyOfKeys();
}

void UCurveAtlasToolset::SetChannelKeys(
	UCurveLinearColor* Gradient, EColorCurveChannel Channel, const TArray<FRichCurveKey>& Keys)
{
	using namespace CurveAtlasToolsetPrivate;

	if (!Gradient)
	{
		UKismetSystemLibrary::RaiseScriptError(TEXT("Gradient must not be null."));
		return;
	}

	TArray<float> Times;
	Times.Reserve(Keys.Num());
	for (const FRichCurveKey& Key : Keys)
	{
		Times.Add(Key.Time);
	}

	// FRichCurve::SetKeys assumes its input is sorted and does not check.
	if (!ValidateStrictlyIncreasing(Times))
	{
		return;
	}

	Gradient->Modify();
	// SetKeys ends with AutoSetTangents, which recomputes RCTM_Auto keys and leaves authored
	// tangents alone.
	ChannelCurve(Gradient, Channel).SetKeys(Keys);
	NotifyGradientChanged(Gradient);
}

FLinearColor UCurveAtlasToolset::SampleGradient(UCurveLinearColor* Gradient, float Time)
{
	if (!Gradient)
	{
		UKismetSystemLibrary::RaiseScriptError(TEXT("Gradient must not be null."));
		return FLinearColor::Black;
	}

	return Gradient->GetLinearColorValue(Time);
}
