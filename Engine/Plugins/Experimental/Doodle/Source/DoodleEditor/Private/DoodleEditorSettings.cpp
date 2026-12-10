// Copyright Epic Games, Inc. All Rights Reserved.
// Use of this file is governed by the Unreal Engine End User License Agreement in LICENSE.txt (https://www.unrealengine.com/eula), unless a custom license from Epic governs your use.

#include "DoodleEditorSettings.h"
#include "DoodleLog.h"
#include "Modes/DoodleEditorContext.h"
#include "Styling/StyleColors.h"

namespace UE::Doodle
{

UDoodleEditorSettings::UDoodleEditorSettings()
{
	CategoryName = TEXT("Plugins");
	SectionName  = TEXT("Doodle");

	Colors =
		{
			FDoodleEditorColor::CreateColor(COLOR("#26BBFFFF")),
			FDoodleEditorColor::CreateColor(COLOR("#A139BFFF")),
			FDoodleEditorColor::CreateColor(COLOR("#FF729CFF")),
			FDoodleEditorColor::CreateColor(COLOR("#FF4040FF")),
			FDoodleEditorColor::CreateColor(COLOR("#FE9B07FF")),
			FDoodleEditorColor::CreateColor(COLOR("#FFDC1AFF")),
			FDoodleEditorColor::CreateColor(COLOR("#8BC24AFF")),
		};

	LastToolSettings.BrushColor = Colors[0].GetColor();

	const FSlatePressureCurves DefaultPressureCurves = MakeDefaultPressureCurves();
	BrushSizePressureCurve.EditorCurveData = DefaultPressureCurves.BrushSize;
	EraserSizePressureCurve.EditorCurveData = DefaultPressureCurves.EraserSize;
}

FCaptureSceneOptions UDoodleEditorSettings::GetCaptureSceneOptions() const
{
	return
		{
			.bIncludeContext = bIncludeContextInCapture
		};
}

void UDoodleEditorSettings::SetLastToolSettings(const FDoodleSlateToolSettings& InToolSettings)
{
	LastToolSettings = InToolSettings;
	SaveConfig();
}

FName UDoodleEditorSettings::GetLastModeName(const IEditorContext& InContext) const
{
	const FName* const ModeName = LastModeNames.Find(InContext.GetDescription());
	return ModeName ? *ModeName : NAME_None;
}

void UDoodleEditorSettings::SetLastModeName(const IEditorContext& InContext, FName InModeName)
{
	FString ContextName = InContext.GetDescription();
	if (ContextName.IsEmpty())
	{
		return;
	}

	FName& LastModeName = LastModeNames.FindOrAdd(MoveTemp(ContextName));
	if (LastModeName == InModeName)
	{
		return;
	}

	LastModeName = InModeName;
	SaveConfig();
}

FSlatePressureCurves UDoodleEditorSettings::GetPressureCurves() const
{
	return FSlatePressureCurves
		{
			.BrushSize = *BrushSizePressureCurve.GetRichCurveConst(),
			.EraserSize = *EraserSizePressureCurve.GetRichCurveConst(),
		};
}

void UDoodleEditorSettings::PostInitProperties()
{
	Super::PostInitProperties();
	ClampColorCount();

	// Edits to a curve asset don't change these settings, so listen to the asset itself
	BindExternalPressureCurves();
}

void UDoodleEditorSettings::PostEditChangeProperty(FPropertyChangedEvent& InPropertyChangedEvent)
{
	ClampColorCount();
	Super::PostEditChangeProperty(InPropertyChangedEvent);

	const FName PropertyName = InPropertyChangedEvent.GetMemberPropertyName();

	const bool bPressureCurveChanged = PropertyName == GET_MEMBER_NAME_CHECKED(UDoodleEditorSettings, BrushSizePressureCurve)
		|| PropertyName == GET_MEMBER_NAME_CHECKED(UDoodleEditorSettings, EraserSizePressureCurve);

	if (bPressureCurveChanged)
	{
		// The curve can now point to another curve asset
		BindExternalPressureCurves();
		PressureCurvesChangedDelegate.Broadcast();
	}
}

void UDoodleEditorSettings::BindExternalPressureCurves()
{
	for (const TWeakObjectPtr<UCurveBase>& CurveWeak : BoundExternalPressureCurves)
	{
		if (UCurveBase* const Curve = CurveWeak.Get())
		{
			Curve->OnUpdateCurve.RemoveAll(this);
		}
	}
	BoundExternalPressureCurves.Reset();

	for (UCurveFloat* const Curve : { BrushSizePressureCurve.ExternalCurve.Get(), EraserSizePressureCurve.ExternalCurve.Get() })
	{
		if (Curve && !BoundExternalPressureCurves.Contains(Curve))
		{
			Curve->OnUpdateCurve.AddUObject(this, &UDoodleEditorSettings::OnExternalPressureCurveUpdated);
			BoundExternalPressureCurves.Add(Curve);
		}
	}
}

void UDoodleEditorSettings::OnExternalPressureCurveUpdated(UCurveBase* InCurve, EPropertyChangeType::Type InChangeType)
{
	PressureCurvesChangedDelegate.Broadcast();
}

void UDoodleEditorSettings::ClampColorCount()
{
	if (Colors.Num() > UDoodleEditorSettings::MaxColorNum)
	{
		UE_LOGF(LogDoodle, Verbose
			, "'Colors' (Num: %d) in UDoodleEditorSettings exceeds the max number of colors. Only the first %d are going to be considered!"
			, Colors.Num()
			, UDoodleEditorSettings::MaxColorNum);

		Colors.SetNum(UDoodleEditorSettings::MaxColorNum);
	}
}

} // UE::Doodle
