// Copyright Epic Games, Inc. All Rights Reserved.
// Use of this file is governed by the Unreal Engine End User License Agreement in LICENSE.txt (https://www.unrealengine.com/eula), unless a custom license from Epic governs your use.

#include "LevelSequenceEditorSubsystem.h"

#if WITH_DEV_AUTOMATION_TESTS

#include "Containers/Array.h"
#include "Containers/UnrealString.h"
#include "Editor.h"
#include "FilmOverlayToolkit.h"
#include "IFilmOverlay.h"
#include "LevelSequenceEditorTestScriptCall.h"
#include "Math/Color.h"
#include "Math/Vector2D.h"
#include "Misc/AutomationTest.h"
#include "Templates/SharedPointer.h"
#include "UObject/NameTypes.h"

namespace UE::LevelSequenceEditor::Tests
{

/** An overlay a plugin might register under a default frame's name, which draws nothing */
struct FStandInFilmOverlay : IFilmOverlay
{
	virtual FText GetDisplayName() const override
	{
		return FText::GetEmpty();
	}

	virtual const FSlateBrush* GetThumbnail() const override
	{
		return nullptr;
	}

	virtual void Paint(const FGeometry& InGeometry, const FSlateRect& InCullingRect, FSlateWindowElementList& OutDrawElements, const int32 InLayerId) const override
	{
	}
};

} // namespace UE::LevelSequenceEditor::Tests

IMPLEMENT_SIMPLE_AUTOMATION_TEST(FLevelSequenceEditorFilmOverlayFrameTests,
	TEXT("Sequencer.LevelSequenceEditor.FilmOverlays.Frames"),
	EAutomationTestFlags::EditorContext | EAutomationTestFlags::EngineFilter)

bool FLevelSequenceEditorFilmOverlayFrameTests::RunTest(const FString& Parameters)
{
	using namespace UE::LevelSequenceEditor::Tests;

	ULevelSequenceEditorSubsystem* const Subsystem = GEditor->GetEditorSubsystem<ULevelSequenceEditorSubsystem>();
	if (!TestNotNull(TEXT("Subsystem"), Subsystem))
	{
		return false;
	}

	const TArray<FName> Overlays = Subsystem->GetFilmOverlayNames();
	TestTrue(TEXT("Composition overlays are listed"), Overlays.Contains(TEXT("Grid3x3")) && Overlays.Contains(TEXT("Crosshair")));
	TestFalse(TEXT("The Disabled entry is not a composition overlay"), Overlays.Contains(NAME_None));
	const TArray<FName> Frames = Subsystem->GetFilmOverlayFrameNames();
	TestTrue(TEXT("Frame overlays are listed"), Frames.Contains(TEXT("TitleSafe")) && Frames.Contains(TEXT("LetterBox")));

	// Enabling a frame lists it as enabled, and disabling it again clears that
	const FName TitleSafe(TEXT("TitleSafe"));
	const bool bWasEnabled = Subsystem->IsFilmOverlayFrameEnabled(TitleSafe);
	Subsystem->SetFilmOverlayFrameEnabled(TitleSafe, !bWasEnabled);
	TestEqual(TEXT("Frame follows the set state"), Subsystem->IsFilmOverlayFrameEnabled(TitleSafe), !bWasEnabled);
	TestEqual(TEXT("Enabled frame list follows the set state"), Subsystem->GetEnabledFilmOverlayFrames().Contains(TitleSafe), !bWasEnabled);
	Subsystem->SetFilmOverlayFrameEnabled(TitleSafe, bWasEnabled);
	TestEqual(TEXT("Frame state restored"), Subsystem->IsFilmOverlayFrameEnabled(TitleSafe), bWasEnabled);

	// Frame tints belong to one frame each, like the color controls in their menu settings
	const FLinearColor OriginalTint = Subsystem->GetFilmOverlayFrameTint(TitleSafe);
	const FLinearColor NewTint(0.25f, 0.5f, 0.75f, 1.f);
	Subsystem->SetFilmOverlayFrameTint(TitleSafe, NewTint);
	TestEqual(TEXT("Frame tint round trips"), Subsystem->GetFilmOverlayFrameTint(TitleSafe), NewTint);
	TestFalse(TEXT("Other frames keep their tint"), Subsystem->GetFilmOverlayFrameTint(TEXT("LetterBox")) == NewTint);
	Subsystem->SetFilmOverlayFrameTint(TitleSafe, OriginalTint);
	TestEqual(TEXT("Frame tint restored"), Subsystem->GetFilmOverlayFrameTint(TitleSafe), OriginalTint);

	// Safe frame sizes belong to one frame each and stay between 1 and 99 percent
	const int32 OriginalSize = Subsystem->GetSafeFrameSize(TitleSafe);
	Subsystem->SetSafeFrameSize(TitleSafe, 50);
	TestEqual(TEXT("Safe frame size round trips"), Subsystem->GetSafeFrameSize(TitleSafe), 50);
	{
		FScriptCall SetSize(Subsystem, TEXT("SetSafeFrameSize"));
		SetSize.Param<FName>(TEXT("FrameName")) = TitleSafe;
		SetSize.Param<int32>(TEXT("SizePercentage")) = 100;
		TestTrue(TEXT("A size outside 1 to 99 raises"), SetSize.CallAndCaptureErrors().Contains(TEXT("between 1 and 99")));
		TestEqual(TEXT("A rejected size leaves the frame unchanged"), Subsystem->GetSafeFrameSize(TitleSafe), 50);
	}
	Subsystem->SetSafeFrameSize(TitleSafe, OriginalSize);
	TestEqual(TEXT("Safe frame size restored"), Subsystem->GetSafeFrameSize(TitleSafe), OriginalSize);
	{
		FScriptCall GetSize(Subsystem, TEXT("GetSafeFrameSize"));
		GetSize.Param<FName>(TEXT("FrameName")) = TEXT("LetterBox");
		TestTrue(TEXT("The letterbox is not a safe frame"), GetSize.CallAndCaptureErrors().Contains(TEXT("not a default safe frame")));
		FScriptCall SetLetterboxSize(Subsystem, TEXT("SetSafeFrameSize"));
		SetLetterboxSize.Param<FName>(TEXT("FrameName")) = TEXT("LetterBox");
		SetLetterboxSize.Param<int32>(TEXT("SizePercentage")) = 50;
		TestTrue(TEXT("The letterbox takes no safe frame size"), SetLetterboxSize.CallAndCaptureErrors().Contains(TEXT("not a default safe frame")));
	}

	// A plugin's overlay registered under the letterbox's name is not the default letterbox
	{
		const FName LetterBox(TEXT("LetterBox"));
		const TSharedPtr<IFilmOverlay> OriginalLetterBox = UFilmOverlayToolkit::GetToggleableFilmOverlays().FindRef(LetterBox);
		if (!TestTrue(TEXT("The default letterbox is registered"), OriginalLetterBox.IsValid()))
		{
			return false;
		}
		const FVector2D OriginalAspectRatio = Subsystem->GetLetterboxAspectRatio();
		UFilmOverlayToolkit::RegisterToggleableFilmOverlay(LetterBox, MakeShared<FStandInFilmOverlay>());
		FScriptCall GetRatio(Subsystem, TEXT("GetLetterboxAspectRatio"));
		TestTrue(TEXT("A stand-in letterbox raises on get"), GetRatio.CallAndCaptureErrors().Contains(TEXT("not the default letterbox")));
		FScriptCall SetRatio(Subsystem, TEXT("SetLetterboxAspectRatio"));
		SetRatio.Param<float>(TEXT("Width")) = 1.85f;
		SetRatio.Param<float>(TEXT("Height")) = 1.f;
		TestTrue(TEXT("A stand-in letterbox raises on set"), SetRatio.CallAndCaptureErrors().Contains(TEXT("not the default letterbox")));
		UFilmOverlayToolkit::RegisterToggleableFilmOverlay(LetterBox, OriginalLetterBox);
		TestEqual(TEXT("The default letterbox is back with its settings"), Subsystem->GetLetterboxAspectRatio(), OriginalAspectRatio);
	}

	// Each term of the letterbox aspect ratio stays within the range the menu accepts
	const FVector2D OriginalAspectRatio = Subsystem->GetLetterboxAspectRatio();
	Subsystem->SetLetterboxAspectRatio(16.f, 9.f);
	TestEqual(TEXT("Letterbox aspect ratio round trips"), Subsystem->GetLetterboxAspectRatio(), FVector2D(16.f, 9.f));
	{
		FScriptCall SetAspectRatio(Subsystem, TEXT("SetLetterboxAspectRatio"));
		SetAspectRatio.Param<float>(TEXT("Width")) = 0.f;
		SetAspectRatio.Param<float>(TEXT("Height")) = 1.f;
		TestTrue(TEXT("A term outside the menu's range raises"), SetAspectRatio.CallAndCaptureErrors().Contains(TEXT("must be between")));
		TestEqual(TEXT("A rejected aspect ratio leaves the letterbox unchanged"), Subsystem->GetLetterboxAspectRatio(), FVector2D(16.f, 9.f));
	}
	Subsystem->SetLetterboxAspectRatio(static_cast<float>(OriginalAspectRatio.X), static_cast<float>(OriginalAspectRatio.Y));
	TestEqual(TEXT("Letterbox aspect ratio restored"), Subsystem->GetLetterboxAspectRatio(), OriginalAspectRatio);

	// Unknown names raise
	{
		FScriptCall SetEnabled(Subsystem, TEXT("SetFilmOverlayFrameEnabled"));
		SetEnabled.Param<FName>(TEXT("FrameName")) = TEXT("NoSuchFrame");
		SetEnabled.Param<bool>(TEXT("bEnabled")) = true;
		TestTrue(TEXT("An unknown frame raises"), SetEnabled.CallAndCaptureErrors().Contains(TEXT("No film overlay frame is named 'NoSuchFrame'")));
		FScriptCall GetTint(Subsystem, TEXT("GetFilmOverlayFrameTint"));
		TestTrue(TEXT("None names no frame"), GetTint.CallAndCaptureErrors().Contains(TEXT("No film overlay frame is named 'None'")));
		FScriptCall SetTint(Subsystem, TEXT("SetFilmOverlayFrameTint"));
		SetTint.Param<FName>(TEXT("FrameName")) = TEXT("NoSuchFrame");
		TestTrue(TEXT("An unknown frame raises on set"), SetTint.CallAndCaptureErrors().Contains(TEXT("No film overlay frame is named 'NoSuchFrame'")));
	}

	return true;
}

IMPLEMENT_SIMPLE_AUTOMATION_TEST(FLevelSequenceEditorFilmOverlayViewportTests,
	TEXT("Sequencer.LevelSequenceEditor.FilmOverlays.Viewport"),
	EAutomationTestFlags::EditorContext | EAutomationTestFlags::EngineFilter)

bool FLevelSequenceEditorFilmOverlayViewportTests::RunTest(const FString& Parameters)
{
	using namespace UE::LevelSequenceEditor::Tests;

	ULevelSequenceEditorSubsystem* const Subsystem = GEditor->GetEditorSubsystem<ULevelSequenceEditorSubsystem>();
	if (!TestNotNull(TEXT("Subsystem"), Subsystem))
	{
		return false;
	}

	const FString NoViewport(TEXT("No Cinematic Viewport is open"));
	const bool bWasOpen = Subsystem->IsCinematicViewportOpen();
	if (!bWasOpen)
	{
		FScriptCall GetActive(Subsystem, TEXT("GetActiveCinematicViewport"));
		TestTrue(TEXT("Reading the active Cinematic Viewport raises without one"), GetActive.CallAndCaptureErrors().Contains(NoViewport));
		FScriptCall GetOverlay(Subsystem, TEXT("GetFilmOverlay"));
		TestTrue(TEXT("Reading the composition overlay raises without a Cinematic Viewport"), GetOverlay.CallAndCaptureErrors().Contains(NoViewport));
		FScriptCall SetOverlay(Subsystem, TEXT("SetFilmOverlay"));
		SetOverlay.Param<FName>(TEXT("OverlayName")) = TEXT("Grid3x3");
		TestTrue(TEXT("Setting the composition overlay raises without a Cinematic Viewport"), SetOverlay.CallAndCaptureErrors().Contains(NoViewport));

		FScriptCall Open(Subsystem, TEXT("OpenCinematicViewport"));
		if (!TestTrue(TEXT("A Cinematic Viewport opens"), Open.CallAndCaptureErrors().IsEmpty()))
		{
			return false;
		}
	}
	TestTrue(TEXT("A Cinematic Viewport is open"), Subsystem->IsCinematicViewportOpen());
	const FLevelSequenceCinematicViewport Active = Subsystem->GetActiveCinematicViewport();
	TestTrue(TEXT("The active Cinematic Viewport is listed"), Subsystem->GetOpenCinematicViewports().ContainsByPredicate([&Active](const FLevelSequenceCinematicViewport& InViewport)
	{
		return InViewport.SlotName == Active.SlotName;
	}));

	const FName Original = Subsystem->GetFilmOverlay(Active);
	const FName Grid3x3(TEXT("Grid3x3"));
	Subsystem->SetFilmOverlay(Active, Grid3x3);
	TestEqual(TEXT("Composition overlay round trips"), Subsystem->GetFilmOverlay(Active), Grid3x3);

	// Each viewport keeps its own composition tint and applies it to the overlay it picks, like the menu's tint control
	const FLinearColor OriginalTint = Subsystem->GetFilmOverlayTint(Active);
	const FLinearColor NewTint(0.25f, 0.5f, 0.75f, 1.f);
	Subsystem->SetFilmOverlayTint(Active, NewTint);
	TestEqual(TEXT("Composition tint round trips"), Subsystem->GetFilmOverlayTint(Active), NewTint);
	const TSharedPtr<IFilmOverlay> Grid3x3Overlay = UFilmOverlayToolkit::GetPrimaryFilmOverlays().FindRef(Grid3x3);
	TestTrue(TEXT("The shown overlay takes the viewport's tint"), Grid3x3Overlay.IsValid() && Grid3x3Overlay->GetTint() == NewTint);
	Subsystem->SetFilmOverlayTint(Active, OriginalTint);
	TestEqual(TEXT("Composition tint restored"), Subsystem->GetFilmOverlayTint(Active), OriginalTint);

	Subsystem->SetFilmOverlay(Active, NAME_None);
	TestEqual(TEXT("None shows no composition overlay"), Subsystem->GetFilmOverlay(Active), FName(NAME_None));
	{
		FScriptCall SetOverlay(Subsystem, TEXT("SetFilmOverlay"));
		SetOverlay.Param<FLevelSequenceCinematicViewport>(TEXT("Viewport")) = Active;
		SetOverlay.Param<FName>(TEXT("OverlayName")) = TEXT("NoSuchOverlay");
		TestTrue(TEXT("An unknown composition overlay raises"), SetOverlay.CallAndCaptureErrors().Contains(TEXT("No composition film overlay is named 'NoSuchOverlay'")));
		TestEqual(TEXT("A rejected overlay leaves the viewport unchanged"), Subsystem->GetFilmOverlay(Active), FName(NAME_None));
	}
	Subsystem->SetFilmOverlay(Active, Original);

	if (!bWasOpen)
	{
		Subsystem->CloseCinematicViewport();
		TestFalse(TEXT("The Cinematic Viewport closes again"), Subsystem->IsCinematicViewportOpen());
	}

	return true;
}

#endif
