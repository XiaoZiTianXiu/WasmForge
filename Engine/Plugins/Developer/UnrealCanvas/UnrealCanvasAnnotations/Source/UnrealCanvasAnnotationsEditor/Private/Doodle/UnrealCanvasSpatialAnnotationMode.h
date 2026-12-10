// Copyright Epic Games, Inc. All Rights Reserved.
// Use of this file is governed by the Unreal Engine End User License Agreement in LICENSE.txt (https://www.unrealengine.com/eula), unless a custom license from Epic governs your use.

#pragma once

#include "Containers/Ticker.h"
#include "Containers/UnrealString.h"
#include "Delegates/IDelegateInstance.h"
#include "Framework/Commands/UIAction.h"
#include "Input/Reply.h"
#include "Internationalization/Text.h"
#include "Math/IntPoint.h"
#include "Math/NumericLimits.h"
#include "Math/Rotator.h"
#include "Math/Vector.h"
#include "Misc/Attribute.h"
#include "Misc/Optional.h"
#include "Modes/DoodleEditorMode.h"
#include "Templates/SharedPointer.h"
#include "UnrealCanvasSpatialAnnotationTypes.h"
#include "UObject/StrongObjectPtr.h"

class FLevelEditorViewportClient;
class FUICommandInfo;
class FUICommandList;
class IInputProcessor;
class SMultiLineEditableTextBox;
class SWidget;
class UStaticMeshComponent;
class UToolMenu;
class UWorld;
struct FGeometry;
struct FPointerEvent;

/**
 * Doodle overlay mode for placing 3D annotations. Clicks select in the viewport as usual. Place Cube and the other
 * shapes make a region follow the mouse until a click places it. Tag Actor tags the selected actors.
 * While the mode is active, its commands' hotkeys work in the viewport too.
 */
class FUnrealCanvasSpatialAnnotationMode : public UE::Doodle::FMode, public TSharedFromThis<FUnrealCanvasSpatialAnnotationMode>
{
public:
	virtual ~FUnrealCanvasSpatialAnnotationMode() override;

protected:
	//~ Begin FMode
	virtual void OnInitialize(TSharedRef<UE::Doodle::IEditorContext> InContext) override;
	virtual void OnEnter() override;
	virtual void OnExit() override;
	virtual TSharedPtr<SWidget> OnGetWidget() const override;
	virtual void OnPopulateToolbox(UToolMenu* InToolMenu) const override;
	virtual TSharedPtr<SWidget> OnGetToolboxHeader() const override;
	virtual void OnBeginCapture() override;
	virtual void OnEndCapture() override;
	//~ End FMode

private:
	/** Prompt of the editor selection, as the prompt box shows it */
	struct FSelectedPrompt
	{
		/** Prompt the selected annotations share, or empty if they differ */
		FText Text;

		/** True when the selected annotations have different prompts */
		bool bMixed = false;
	};

	/** Maps the mode's commands to their actions in its command list */
	void BindCommands();

	/** Maps the mode's commands into the viewport's command list. Undone by UnmapViewportHotkeys. */
	void MapViewportHotkeys();

	/** Removes the hotkeys MapViewportHotkeys mapped */
	void UnmapViewportHotkeys();

	/** Returns the level viewport the overlay is in, or null once it is gone */
	TSharedPtr<FLevelEditorViewportClient> GetLevelViewportClient() const;

	/** Shows a region of the shape at the cursor until a click places it. Does nothing during a Play or Simulate session. */
	void BeginPlaceShape(EUnrealCanvasAnnotationShape InShape);

	/** Ends placing with no change. Ends any editing in the prompt box, and drops the text typed for the region. */
	void CancelPlacing();

	/** Returns true while a region follows the cursor */
	bool IsPlacing() const;

	/** Cancels placing if the user's keyboard focus is in this viewport, or nowhere. Returns true if it canceled. */
	bool HandleEscape(uint32 InUserIndex);

	/** Makes the prompt box show the prompt of the current state, even while it has focus. Drops any text typed in it. */
	void ResetPromptText();

	/** Returns the prompt of the editor selection. Collects it at most once a frame. */
	const FSelectedPrompt& GetSelectedPrompt();

	/** Returns the wrap width of the prompt box. Also sets the label wrap width when this is the active level viewport. */
	float UpdatePromptWrapWidth();

	/** Returns the command the Place button runs: the last one chosen from its menu */
	const TSharedPtr<FUICommandInfo>& GetChosenPlaceCommand() const;

	/** Finds the location of the previewed region for a viewport pixel, resting on the surface under it. Unset if there is none. */
	TOptional<FVector> FindPlacementLocation(FLevelEditorViewportClient& ViewportClient, const FIntPoint& InPixel) const;

	/** Moves the preview to the cursor while placing. Returns false once placing ends, which removes the ticker. */
	bool TickPlacement(float InDeltaTime);

	/** Places the previewed region at the click */
	FReply HandleViewportClick(const FGeometry& InGeometry, const FPointerEvent& InMouseEvent);

	/** Keeps the release of a handled click from the viewport */
	FReply HandleViewportRelease(const FGeometry& InGeometry, const FPointerEvent& InMouseEvent);

	/** Cancels placing when the world of the preview is cleaned up */
	void HandleWorldCleanup(UWorld* InWorld, bool bSessionEnded, bool bCleanupResources);

	/** Host of the overlay this mode is in */
	TSharedPtr<UE::Doodle::IEditorContext> Context;

	/** Content over the viewport: the click catcher for placing */
	TSharedPtr<SWidget> Content;

	/** Row above the toolbox buttons that holds the prompt box */
	TSharedPtr<SWidget> PromptBox;

	/** Text box of the prompt of the selected annotations, or of the region being placed */
	TSharedPtr<SMultiLineEditableTextBox> PromptTextBox;

	/** Binding of the prompt box text: the pending prompt while placing, else the selected prompt */
	TAttribute<FText> PromptText;

	/** Prompt the region being placed gets, typed while placing */
	FString PendingPrompt;

	/** Prompt of the editor selection, collected in frame SelectedPromptFrame */
	FSelectedPrompt SelectedPrompt;

	/** Number of the frame SelectedPrompt was collected in */
	uint64 SelectedPromptFrame = MAX_uint64;

	/** Viewport command list the hotkeys are mapped in */
	TWeakPtr<FUICommandList> HotkeyCommandList;

	/** Action of the Place button */
	FUIAction PlaceButtonAction;

	/** Input processor that cancels placing on Esc. Registered only while placing. */
	TSharedPtr<IInputProcessor> CancelInput;

	/** Handle of the ticker that runs TickPlacement while placing */
	FTSTicker::FDelegateHandle PlacementTicker;

	/** Region mesh that follows the cursor while placing. It is in the editor world and has no actor, so nothing saves or lists it. */
	TStrongObjectPtr<UStaticMeshComponent> Preview;

	/** Viewport kept realtime while placing */
	TWeakPtr<FLevelEditorViewportClient> RealtimeViewportClient;

	/** Cursor and camera of a placement trace */
	struct FPlacementTraceKey
	{
		FIntPoint Pixel = FIntPoint(INDEX_NONE, INDEX_NONE);
		FIntPoint ViewportSize = FIntPoint::ZeroValue;
		FVector ViewLocation = FVector::ZeroVector;
		FRotator ViewRotation = FRotator::ZeroRotator;
		float ViewFOV = 0.f;
		float OrthoZoom = 0.f;

		bool operator==(const FPlacementTraceKey&) const = default;
	};

	/** Key of the last placement trace. While the cursor and camera stay still, the preview stays where this trace put it. */
	FPlacementTraceKey LastTraceKey;

	/** Handle of the HandleWorldCleanup binding */
	FDelegateHandle WorldCleanupHandle;

	/** Handle of the PreBeginPIE binding that cancels placing */
	FDelegateHandle PreBeginPlayHandle;

	/** True when the Place button runs Tag Actor instead of placing ChosenShape */
	bool bChoseTagActor = false;

	/** Shape the Place button places, unless bChoseTagActor */
	EUnrealCanvasAnnotationShape ChosenShape = EUnrealCanvasAnnotationShape::Cube;

	/** True when Share captures the overlay. The preview and the click catcher are hidden then. */
	bool bCapturing = false;
};

template<>
struct UE::Doodle::TModeTraits<FUnrealCanvasSpatialAnnotationMode> : public UE::Doodle::TModeTraitsBase<FUnrealCanvasSpatialAnnotationMode>
{
	static FName GetModeName();
	static FModeMetadata GetMetadata();

	/** Returns true for level editor viewports only */
	static bool Supports(const UE::Doodle::IEditorContext& InContext);
};
