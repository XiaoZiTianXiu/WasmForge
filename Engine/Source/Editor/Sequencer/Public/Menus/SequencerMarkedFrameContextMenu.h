// Copyright Epic Games, Inc. All Rights Reserved.
// Use of this file is governed by the Unreal Engine End User License Agreement in LICENSE.txt (https://www.unrealengine.com/eula), unless a custom license from Epic governs your use.

#pragma once

#include "Framework/Commands/UICommandList.h"
#include "Input/Events.h"
#include "Internationalization/Text.h"
#include "Layout/Geometry.h"
#include "MarkedFrameDisplayMode.h"
#include "Math/Range.h"
#include "Misc/FrameNumber.h"
#include "Misc/Optional.h"
#include "SequencerCommands.h"
#include "Templates/Function.h"
#include "Templates/SharedPointer.h"
#include "UObject/NameTypes.h"

#define UE_API SEQUENCER_API

class FSequencer;
class FSequencerTimeSliderController;
class ISequencer;
class SWidget;
class USequencerTimeSliderControllerMenuContext;
class USequencerToolMenuContext;
class UToolMenu;
struct FMovieSceneMarkedFrame;
struct FToolMenuSection;
struct FUIAction;

namespace UE::Sequencer::MarkedFrameContextMenu
{

class FSequencerMarkedFrameContextMenu
{
public:
	static UE_API const FName MenuName;

	struct FArgs
	{
		FArgs() = default;

		/** Rebuilds the args that survived the menu-context round trip. Mirror of FillMenuContext below. */
		FArgs(const USequencerTimeSliderControllerMenuContext& InTimeSliderContext, const USequencerToolMenuContext& InSequencerContext);

		/** Copies the args into the menu context for the deferred menu build. Mirror of the constructor above. */
		void FillMenuContext(USequencerTimeSliderControllerMenuContext& OutContext) const;

		TWeakPtr<FSequencer> WeakSequencer;
		TWeakPtr<FSequencerTimeSliderController> WeakTimeSliderController;
		FGeometry Geometry;
		FPointerEvent PointerEvent;
		FFrameNumber FrameNumber;

		/** Optionally returns the active tool's frame range for the add-from-tool-range menu entry.
		 * May be left unbound. Every caller must check it before invoking. */
		TFunction<TOptional<TRange<FFrameNumber>>()> GetToolRange;

		/** True when the mouse position is in the time slider band rather than the track area */
		bool bFromTimeSlider = true;
	};

	/** Pass false when the caller already selected a single mark for this click, so the mark range under
	 * the mouse fills the Edit entry without replacing that selection */
	static void AddMarkedFrameRangesSection(UToolMenu* const InMenu, const FArgs& InArgs
		, const bool bInSelectMarkRangeUnderMouse);
	static void AddMarkedFrameDisplayModeSection(UToolMenu* const InMenu);

	static void AddLockAllMarkedFramesEntry(FToolMenuSection& InSection
		, const TWeakPtr<FSequencer>& InWeakSequencer, const TWeakPtr<FSequencerTimeSliderController>& InWeakTimeSliderController);
	static void AddLockAllMarkedFramesEntry(FToolMenuSection& InSection, const FUIAction& InAction);
	static void AddAddMarkAtPlayheadEntry(FToolMenuSection& InSection, const TWeakPtr<FSequencer>& InWeakSequencer);
	static void AddDeleteMarkEntries(FToolMenuSection& InSection, const TWeakPtr<FSequencer>& InWeakSequencer);
	static void AddTimelineMarkedFramesSections(UToolMenu* const InMenu, const FArgs& InArgs);
	static void AddMarkedFrameContextSection(UToolMenu* const InMenu, const FArgs& InArgs);
	static UE_API void AddMarkedFrameContextSection(UToolMenu* const InMenu
		, const TWeakPtr<ISequencer>& InWeakSequencer, const int32 InMarkedFrameIndex
		, const bool bInIncludeDisplayModeSection = true);

	static TSharedPtr<SWidget> GenerateMarkedFrameContextMenu(const FArgs& InArgs);

	static FText GetMarkRangeDisplayText(const FMovieSceneMarkedFrame& InMarkRange
		, const int32 InMarkIndex, const TSharedRef<ISequencer>& InSequencer, const bool bInShowFrameNumbers);

	static bool SelectMarkedFrameAtMousePosition(const FArgs& InArgs, int32* OutMarkedFrameIndex = nullptr, bool* bOutIsRange = nullptr);
	static bool SelectMarkedFrameRangeAtMousePosition(const FArgs& InArgs, int32* OutMarkedFrameIndex = nullptr);

	/** Maps the SetMarkedFrameDisplayMode_* and CycleMarkedFrameDisplayMode commands onto the display
	 * mode InGetDisplayMode and InSetDisplayMode read and write. An unset value from the getter leaves
	 * every mode unchecked and makes the commands no-ops. */
	template<typename InGetDisplayModeType, typename InSetDisplayModeType>
	static void MapMarkedFrameDisplayModeCommands(FUICommandList& InCommandList
		, InGetDisplayModeType InGetDisplayMode, InSetDisplayModeType InSetDisplayMode)
	{
		const FSequencerCommands& Commands = FSequencerCommands::Get();

		auto MapDisplayModeCommand = [&InCommandList, InGetDisplayMode, InSetDisplayMode](const TSharedPtr<FUICommandInfo>& InCommand, const EMarkedFrameDisplayMode InDisplayMode)
			{
				InCommandList.MapAction(
					InCommand,
					FExecuteAction::CreateLambda([InSetDisplayMode, InDisplayMode]
						{
							InSetDisplayMode(InDisplayMode);
						}),
					FCanExecuteAction(),
					FIsActionChecked::CreateLambda([InGetDisplayMode, InDisplayMode]
						{
							const TOptional<EMarkedFrameDisplayMode> DisplayMode = InGetDisplayMode();
							return DisplayMode.IsSet() && DisplayMode.GetValue() == InDisplayMode;
						})
				);
			};

		MapDisplayModeCommand(Commands.SetMarkedFrameDisplayMode_Hidden, EMarkedFrameDisplayMode::Hidden);
		MapDisplayModeCommand(Commands.SetMarkedFrameDisplayMode_Stack, EMarkedFrameDisplayMode::Stack);
		MapDisplayModeCommand(Commands.SetMarkedFrameDisplayMode_Compact, EMarkedFrameDisplayMode::Compact);
		MapDisplayModeCommand(Commands.SetMarkedFrameDisplayMode_Layer, EMarkedFrameDisplayMode::Layer);

		InCommandList.MapAction(
			Commands.CycleMarkedFrameDisplayMode,
			FExecuteAction::CreateLambda([InGetDisplayMode, InSetDisplayMode]
				{
					const TOptional<EMarkedFrameDisplayMode> DisplayMode = InGetDisplayMode();
					if (DisplayMode.IsSet())
					{
						InSetDisplayMode(GetNextMarkedFrameDisplayMode(DisplayMode.GetValue()));
					}
				})
		);
	}

	/** Maps the SetMarkedFrameDisplayMode_* and CycleMarkedFrameDisplayMode commands onto the settings object InGetSettings returns */
	template<typename InSettingsGetterType>
	static void MapMarkedFrameDisplayModeCommands(FUICommandList& InCommandList, InSettingsGetterType InGetSettings)
	{
		MapMarkedFrameDisplayModeCommands(InCommandList
			, [InGetSettings]() -> TOptional<EMarkedFrameDisplayMode>
				{
					if (const auto* const Settings = InGetSettings())
					{
						return Settings->GetMarkedFrameDisplayMode();
					}
					return TOptional<EMarkedFrameDisplayMode>();
				}
			, [InGetSettings](const EMarkedFrameDisplayMode InDisplayMode)
				{
					if (auto* const Settings = InGetSettings())
					{
						Settings->SetMarkedFrameDisplayMode(InDisplayMode);
					}
				});
	}
};

} // namespace UE::Sequencer::MarkedFrameContextMenu

#undef UE_API
