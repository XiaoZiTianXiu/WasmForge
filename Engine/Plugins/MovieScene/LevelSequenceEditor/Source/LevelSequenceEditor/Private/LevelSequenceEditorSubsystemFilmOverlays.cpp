// Copyright Epic Games, Inc. All Rights Reserved.
// Use of this file is governed by the Unreal Engine End User License Agreement in LICENSE.txt (https://www.unrealengine.com/eula), unless a custom license from Epic governs your use.

#include "LevelSequenceEditorSubsystem.h"
#include "CinematicViewport/FilmOverlays.h"
#include "CinematicViewport/SCinematicLevelViewport.h"
#include "FilmOverlayToolkit.h"
#include "Framework/Commands/UICommandList.h"
#include "IFilmOverlay.h"
#include "LevelSequenceEditorCommands.h"
#include "LevelSequenceEditorScriptingAccess.h"
#include "LevelViewportActions.h"
#include "Math/UnrealMathUtility.h"
#include "SLevelViewport.h"

namespace UE::LevelSequenceEditor::FilmOverlayTools::Private
{

using UE::LevelSequenceEditor::Private::RaiseScriptingError;

/**
 * The Cinematic Viewport scripts address: the level editor's active viewport when it is one, otherwise the first
 * one in the level editor's viewport order, by tab then slot. Raises and returns null when none is open.
 */
static TSharedPtr<SCinematicLevelViewport> FindActiveCinematicViewport()
{
	if (const TSharedPtr<SCinematicLevelViewport> ActiveViewport = SCinematicLevelViewport::GetActiveViewport())
	{
		return ActiveViewport;
	}

	const TArray<TSharedRef<SCinematicLevelViewport>> OpenViewports = SCinematicLevelViewport::GetOpenViewports();
	if (OpenViewports.IsEmpty())
	{
		RaiseScriptingError(TEXT("No Cinematic Viewport is open in the level editor."));
		return nullptr;
	}

	return OpenViewports[0];
}

/** The open Cinematic Viewport InViewport names, or null after raising */
static TSharedPtr<SCinematicLevelViewport> ResolveOrRaise(const FLevelSequenceCinematicViewport& InViewport)
{
	const TSharedPtr<SCinematicLevelViewport> Viewport = InViewport.Resolve();
	if (!Viewport.IsValid())
	{
		RaiseScriptingError(FString::Printf(TEXT("No Cinematic Viewport is open in viewport slot '%s'."), *InViewport.SlotName.ToString()));
	}
	return Viewport;
}

/** The toolkit's composition overlays, registering the defaults when no Cinematic Viewport has yet */
static const TMap<FName, TSharedPtr<IFilmOverlay>>& GetCompositionOverlays()
{
	SFilmOverlayOptions::RegisterDefaultOverlays();
	return UFilmOverlayToolkit::GetPrimaryFilmOverlays();
}

/** The toolkit's frame overlays, registering the defaults when no Cinematic Viewport has yet */
static const TMap<FName, TSharedPtr<IFilmOverlay>>& GetFrameOverlays()
{
	SFilmOverlayOptions::RegisterDefaultOverlays();
	return UFilmOverlayToolkit::GetToggleableFilmOverlays();
}

/** Names of the registered overlays in InOverlays other than the Disabled entry under None, in registration order */
static TArray<FName> GetOverlayNames(const TMap<FName, TSharedPtr<IFilmOverlay>>& InOverlays)
{
	TArray<FName> Names;
	for (const TPair<FName, TSharedPtr<IFilmOverlay>>& Pair : InOverlays)
	{
		if (!Pair.Key.IsNone() && Pair.Value.IsValid())
		{
			Names.Add(Pair.Key);
		}
	}
	return Names;
}

/** The frame overlay named InName, or null after raising */
static TSharedPtr<IFilmOverlay> FindFrame(const FName InName)
{
	const TSharedPtr<IFilmOverlay> Frame = GetFrameOverlays().FindRef(InName);
	if (!Frame.IsValid())
	{
		RaiseScriptingError(FString::Printf(TEXT("No film overlay frame is named '%s'."), *InName.ToString()));
	}
	return Frame;
}

/** Raises for a registered frame overlay that is not one of the default safe frames */
static void RaiseNotASafeFrame(const FName InName)
{
	RaiseScriptingError(FString::Printf(TEXT("The '%s' film overlay frame is not a default safe frame."), *InName.ToString()));
}

/** Raises when another overlay is registered under the default letterbox's name */
static void RaiseNotDefaultLetterbox()
{
	RaiseScriptingError(TEXT("The LetterBox film overlay frame is not the default letterbox."));
}

} // namespace UE::LevelSequenceEditor::FilmOverlayTools::Private

FLevelSequenceCinematicViewport::FLevelSequenceCinematicViewport(const TSharedRef<SCinematicLevelViewport>& InViewport)
	: SlotName(InViewport->GetLevelViewport()->GetConfigKey())
{
}

TSharedPtr<SCinematicLevelViewport> FLevelSequenceCinematicViewport::Resolve() const
{
	for (const TSharedRef<SCinematicLevelViewport>& Viewport : SCinematicLevelViewport::GetOpenViewports())
	{
		if (Viewport->GetLevelViewport()->GetConfigKey() == SlotName)
		{
			return Viewport;
		}
	}
	return nullptr;
}

bool ULevelSequenceEditorSubsystem::IsCinematicViewportOpen() const
{
	return !SCinematicLevelViewport::GetOpenViewports().IsEmpty();
}

void ULevelSequenceEditorSubsystem::OpenCinematicViewport()
{
	using namespace UE::LevelSequenceEditor::FilmOverlayTools::Private;

	if (IsCinematicViewportOpen())
	{
		return;
	}

	// Each viewport's command list carries the viewport type commands its layout bound, which rebuild the layout with the new type
	const TSharedPtr<SLevelViewport> ActiveViewport = SCinematicLevelViewport::GetActiveLevelViewport();
	if (!ActiveViewport.IsValid())
	{
		RaiseScriptingError(TEXT("The level editor has no active viewport to make a Cinematic Viewport."));
		return;
	}

	const FName PreviousType = SCinematicLevelViewport::GetLevelViewportType(ActiveViewport);
	if (!ActiveViewport->GetCommandList()->TryExecuteAction(FLevelSequenceEditorCommands::Get().ToggleCinematicViewportCommand.ToSharedRef()))
	{
		RaiseScriptingError(FString::Printf(TEXT("Viewport '%s' has no Cinematic Viewport command because it is not in a viewport layout, so its type cannot change.")
			, *ActiveViewport->GetConfigKey().ToString()));
		return;
	}
	if (!IsCinematicViewportOpen())
	{
		RaiseScriptingError(FString::Printf(TEXT("Viewport '%s' ran the Cinematic Viewport command but did not become one."), *ActiveViewport->GetConfigKey().ToString()));
		return;
	}
	PreviousViewportTypes.Add(ActiveViewport->GetConfigKey(), PreviousType);
}

void ULevelSequenceEditorSubsystem::CloseCinematicViewport()
{
	using namespace UE::LevelSequenceEditor::FilmOverlayTools::Private;

	// Each switch rebuilds the viewport's tab, so the remaining viewports are queried again after every one.
	// The starting count bounds the loop in case a switch runs without changing the slot's type.
	const int32 NumToClose = SCinematicLevelViewport::GetOpenViewports().Num();
	for (int32 Index = 0; Index < NumToClose; ++Index)
	{
		const TArray<TSharedRef<SCinematicLevelViewport>> OpenViewports = SCinematicLevelViewport::GetOpenViewports();
		if (OpenViewports.IsEmpty())
		{
			break;
		}

		// A slot OpenCinematicViewport switched goes back to the type it had, and any other slot to the default type
		const TSharedPtr<SLevelViewport> LevelViewport = OpenViewports[0]->GetLevelViewport();
		const FName SlotKey = LevelViewport->GetConfigKey();
		const FName* const PreviousType = PreviousViewportTypes.Find(SlotKey);
		const bool bRestored = PreviousType && SCinematicLevelViewport::SetLevelViewportType(LevelViewport, *PreviousType);
		if (!bRestored && !LevelViewport->GetCommandList()->TryExecuteAction(FLevelViewportCommands::Get().SetDefaultViewportType.ToSharedRef()))
		{
			break;
		}
		PreviousViewportTypes.Remove(SlotKey);
	}

	if (!SCinematicLevelViewport::GetOpenViewports().IsEmpty())
	{
		RaiseScriptingError(TEXT("A Cinematic Viewport could not return to its previous viewport type."));
		return;
	}

	// Slots the menu switched away from Cinematic Viewport leave entries behind, which are stale once none is open
	PreviousViewportTypes.Reset();
}

TArray<FLevelSequenceCinematicViewport> ULevelSequenceEditorSubsystem::GetOpenCinematicViewports() const
{
	TArray<FLevelSequenceCinematicViewport> Viewports;
	for (const TSharedRef<SCinematicLevelViewport>& Viewport : SCinematicLevelViewport::GetOpenViewports())
	{
		Viewports.Emplace(Viewport);
	}
	return Viewports;
}

FLevelSequenceCinematicViewport ULevelSequenceEditorSubsystem::GetActiveCinematicViewport() const
{
	using namespace UE::LevelSequenceEditor::FilmOverlayTools::Private;
	const TSharedPtr<SCinematicLevelViewport> Viewport = FindActiveCinematicViewport();
	return Viewport.IsValid() ? FLevelSequenceCinematicViewport(Viewport.ToSharedRef()) : FLevelSequenceCinematicViewport();
}

TArray<FName> ULevelSequenceEditorSubsystem::GetFilmOverlayNames() const
{
	using namespace UE::LevelSequenceEditor::FilmOverlayTools::Private;
	return GetOverlayNames(GetCompositionOverlays());
}

FName ULevelSequenceEditorSubsystem::GetFilmOverlay(const FLevelSequenceCinematicViewport& Viewport) const
{
	using namespace UE::LevelSequenceEditor::FilmOverlayTools::Private;
	const TSharedPtr<SCinematicLevelViewport> Resolved = ResolveOrRaise(Viewport);
	return Resolved.IsValid() ? Resolved->GetOverlayWidget()->GetPrimaryFilmOverlay() : NAME_None;
}

void ULevelSequenceEditorSubsystem::SetFilmOverlay(const FLevelSequenceCinematicViewport& Viewport, const FName OverlayName)
{
	using namespace UE::LevelSequenceEditor::FilmOverlayTools::Private;
	const TSharedPtr<SCinematicLevelViewport> Resolved = ResolveOrRaise(Viewport);
	if (!Resolved.IsValid())
	{
		return;
	}
	if (!OverlayName.IsNone() && !GetCompositionOverlays().FindRef(OverlayName).IsValid())
	{
		RaiseScriptingError(FString::Printf(TEXT("No composition film overlay is named '%s'."), *OverlayName.ToString()));
		return;
	}
	Resolved->GetOverlayWidget()->SetPrimaryFilmOverlay(OverlayName);
}

TArray<FName> ULevelSequenceEditorSubsystem::GetFilmOverlayFrameNames() const
{
	using namespace UE::LevelSequenceEditor::FilmOverlayTools::Private;
	return GetOverlayNames(GetFrameOverlays());
}

bool ULevelSequenceEditorSubsystem::IsFilmOverlayFrameEnabled(const FName FrameName) const
{
	using namespace UE::LevelSequenceEditor::FilmOverlayTools::Private;
	const TSharedPtr<IFilmOverlay> Frame = FindFrame(FrameName);
	return Frame.IsValid() && Frame->IsEnabled();
}

void ULevelSequenceEditorSubsystem::SetFilmOverlayFrameEnabled(const FName FrameName, const bool bEnabled)
{
	using namespace UE::LevelSequenceEditor::FilmOverlayTools::Private;
	if (const TSharedPtr<IFilmOverlay> Frame = FindFrame(FrameName))
	{
		Frame->SetEnabled(bEnabled);
	}
}

TArray<FName> ULevelSequenceEditorSubsystem::GetEnabledFilmOverlayFrames() const
{
	using namespace UE::LevelSequenceEditor::FilmOverlayTools::Private;
	TArray<FName> Names;
	for (const TPair<FName, TSharedPtr<IFilmOverlay>>& Pair : GetFrameOverlays())
	{
		if (Pair.Value.IsValid() && Pair.Value->IsEnabled())
		{
			Names.Add(Pair.Key);
		}
	}
	return Names;
}

FLinearColor ULevelSequenceEditorSubsystem::GetFilmOverlayTint(const FLevelSequenceCinematicViewport& Viewport) const
{
	using namespace UE::LevelSequenceEditor::FilmOverlayTools::Private;
	const TSharedPtr<SCinematicLevelViewport> Resolved = ResolveOrRaise(Viewport);
	return Resolved.IsValid() ? Resolved->GetOverlayWidget()->GetPrimaryTint() : FLinearColor::White;
}

void ULevelSequenceEditorSubsystem::SetFilmOverlayTint(const FLevelSequenceCinematicViewport& Viewport, const FLinearColor& Tint)
{
	using namespace UE::LevelSequenceEditor::FilmOverlayTools::Private;
	if (const TSharedPtr<SCinematicLevelViewport> Resolved = ResolveOrRaise(Viewport))
	{
		Resolved->GetOverlayWidget()->SetPrimaryTint(Tint);
	}
}

FLinearColor ULevelSequenceEditorSubsystem::GetFilmOverlayFrameTint(const FName FrameName) const
{
	using namespace UE::LevelSequenceEditor::FilmOverlayTools::Private;
	const TSharedPtr<IFilmOverlay> Frame = FindFrame(FrameName);
	return Frame.IsValid() ? Frame->GetTint() : FLinearColor::White;
}

void ULevelSequenceEditorSubsystem::SetFilmOverlayFrameTint(const FName FrameName, const FLinearColor& Tint)
{
	using namespace UE::LevelSequenceEditor::FilmOverlayTools::Private;
	if (const TSharedPtr<IFilmOverlay> Frame = FindFrame(FrameName))
	{
		Frame->SetTint(Tint);
	}
}

int32 ULevelSequenceEditorSubsystem::GetSafeFrameSize(const FName FrameName) const
{
	using namespace UE::LevelSequenceEditor::FilmOverlayTools::Private;
	if (!FindFrame(FrameName).IsValid())
	{
		return 0;
	}
	const TOptional<int32> SizePercentage = UE::LevelSequenceEditor::FilmOverlays::GetSafeFrameSize(FrameName);
	if (!SizePercentage.IsSet())
	{
		RaiseNotASafeFrame(FrameName);
		return 0;
	}
	return SizePercentage.GetValue();
}

void ULevelSequenceEditorSubsystem::SetSafeFrameSize(const FName FrameName, const int32 SizePercentage)
{
	using namespace UE::LevelSequenceEditor::FilmOverlayTools::Private;
	if (!FindFrame(FrameName).IsValid())
	{
		return;
	}
	if (SizePercentage < 1 || SizePercentage > 99)
	{
		RaiseScriptingError(TEXT("A safe frame size must be between 1 and 99 percent of the viewport."));
		return;
	}
	if (!UE::LevelSequenceEditor::FilmOverlays::SetSafeFrameSize(FrameName, SizePercentage))
	{
		RaiseNotASafeFrame(FrameName);
	}
}

FVector2D ULevelSequenceEditorSubsystem::GetLetterboxAspectRatio() const
{
	using namespace UE::LevelSequenceEditor::FilmOverlayTools::Private;
	if (!FindFrame(UE::LevelSequenceEditor::FilmOverlays::LetterBoxName).IsValid())
	{
		return FVector2D::ZeroVector;
	}
	const TOptional<FVector2D> AspectRatio = UE::LevelSequenceEditor::FilmOverlays::GetLetterboxAspectRatio();
	if (!AspectRatio.IsSet())
	{
		RaiseNotDefaultLetterbox();
		return FVector2D::ZeroVector;
	}
	return AspectRatio.GetValue();
}

void ULevelSequenceEditorSubsystem::SetLetterboxAspectRatio(const float Width, const float Height)
{
	using namespace UE::LevelSequenceEditor::FilmOverlayTools::Private;
	if (!FindFrame(UE::LevelSequenceEditor::FilmOverlays::LetterBoxName).IsValid())
	{
		return;
	}
	const float MinTerm = UE::LevelSequenceEditor::FilmOverlays::MinLetterboxRatioTerm;
	const float MaxTerm = UE::LevelSequenceEditor::FilmOverlays::MaxLetterboxRatioTerm;
	if (!FMath::IsFinite(Width) || !FMath::IsFinite(Height) || Width < MinTerm || Width > MaxTerm || Height < MinTerm || Height > MaxTerm)
	{
		RaiseScriptingError(FString::Printf(TEXT("Each term of a letterbox aspect ratio must be between %g and %g."), MinTerm, MaxTerm));
		return;
	}
	if (!UE::LevelSequenceEditor::FilmOverlays::SetLetterboxAspectRatio(Width, Height))
	{
		RaiseNotDefaultLetterbox();
	}
}
