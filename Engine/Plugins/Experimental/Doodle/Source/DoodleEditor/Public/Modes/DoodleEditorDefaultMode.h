// Copyright Epic Games, Inc. All Rights Reserved.
// Use of this file is governed by the Unreal Engine End User License Agreement in LICENSE.txt (https://www.unrealengine.com/eula), unless a custom license from Epic governs your use.

#pragma once

#include "Containers/ArrayView.h"
#include "Containers/Set.h"
#include "Delegates/IDelegateInstance.h"
#include "Internationalization/Text.h"
#include "Misc/Guid.h"
#include "Misc/Optional.h"
#include "Modes/DoodleEditorMode.h"
#include "SDoodleSlateCanvas.h"
#include "Templates/Function.h"
#include "Tools/DoodleSlateToolSettings.h"
#include "Types/SlateEnums.h"
#include "UObject/GCObject.h"
#include "UObject/ObjectKey.h"
#include "UObject/ObjectPtr.h"
#include "UObject/WeakInterfacePtr.h"

#define UE_API DOODLEEDITOR_API

class FScopedTransaction;
class FUICommandInfo;

namespace UE::Doodle
{

class FEditorCommands;
class FToolboxCategories;
class IDoodleSceneObjectProvider;
class IEditorContext;
class UDoodleSceneObject;
struct FDoodleEditorColor;
struct FDoodleScene;

/** Default mode: draws 2D doodles on a slate canvas */
class FDefaultMode : public FMode, public FGCObject, public TSharedFromThis<FDefaultMode>
{
public:
	FDefaultMode();

	virtual ~FDefaultMode() override;

	/** Returns the scratch doodle scene */
	UE_API const FDoodleScene* GetScratchScene() const;

	/** Returns the object holding the scratch doodle scene */
	UDoodleSceneObject* GetScratchSceneObject() const;

	/** Modifies every scene the canvas draws into. */
	UE_API void ModifyScenes(FText InDescription, TFunctionRef<bool(FDoodleScene&)> InFunc, bool bInTransact);

	/** Modifies this canvas' own scratch drawing. */
	UE_API void ModifyScratchScene(FText InDescription, TFunctionRef<bool(FDoodleScene&)> InFunc, bool bInTransact);

	/** Sets the draw order to the highest draw order found in the scene. This is so that the next drawn primitive is drawn above the rest */
	void ResetDrawOrder();

	/** Returns whether the canvas draws the given scene */
	bool DrawsScene(const UDoodleSceneObject* InSceneObject) const;

	/** Makes the transform from the scenes' view box space to a canvas of the given size, as the canvas places the scenes */
	FViewTransform MakeCanvasTransform(FVector2f InCanvasSize) const;

protected:
	//~ Begin FGCObject
	virtual FString GetReferencerName() const override;
	virtual void AddReferencedObjects(FReferenceCollector& InCollector) override;
	//~ End FGCObject

	//~ Begin FMode
	virtual void OnInitialize(TSharedRef<IEditorContext> InContext) override;
	virtual void OnEnter() override;
	virtual void OnExit() override;
	virtual TSharedPtr<SWidget> OnGetWidget() const override;
	virtual void OnPopulateToolbox(UToolMenu* InToolMenu) const override;
	virtual TOptional<FReply> OnGetDefaultReply() const override;
	virtual void OnBeginCapture() override;
	virtual void OnEndCapture() override;
	//~ End FMode

private:
	void InitializeToolbox();
	void BindCommands();
	void BindAreaDrawToolCommands(const FEditorCommands& InCommands);
	void BindFreeDrawToolCommands(const FEditorCommands& InCommands);
	void BindBrushCommands(const FEditorCommands& InCommands);

	/** Maps the given command to activating the tool of the given type */
	void MapToolCommand(const TSharedPtr<FUICommandInfo>& InCommand, EDoodleSlateToolType InToolType);

	/** Called to reset the drawings */
	void ResetScene();

	/** Activates the tool of the given type, unless it is already the active tool */
	void ActivateTool(EDoodleSlateToolType InToolType);

	/** Re-activates the current tool, so that it picks up the latest tool options */
	void ReactivateActiveTool();

	/** Determines whether the last activated tool is of the given type */
	bool IsToolActive(EDoodleSlateToolType InToolType) const;

	/** Sets the tool settings brush size */
	void SetBrushSize(EDoodleSlateBrushSize InBrushSize);

	/** Sets the tool settings eraser size */
	void SetEraserSize(EDoodleSlateBrushSize InEraserSize);

	/** Called when the color has changed */
	void OnColorChanged(const FDoodleEditorColor& InColor);

	/** Gets the current stroke opacity to use */
	float GetStrokeOpacity() const;

	/** Interactive change for setting stroke opacity. Does not commit it. */
	void SetStrokeOpacity(float InStrokeOpacity);

	/** Sets a new stroke opacity to use */
	void OnStrokeOpacityCommitted(float InStrokeOpacity, ETextCommit::Type InCommitType);

	/** Gets the current fill opacity to use */
	float GetFillOpacity() const;

	/** Interactive change for setting fill opacity. Does not commit it. */
	void SetFillOpacity(float InFillOpacity);

	/** Sets a new fill opacity to use */
	void OnFillOpacityCommitted(float InFillOpacity, ETextCommit::Type InCommitType);

	/** Gets the current eraser opacity to use */
	float GetEraserOpacity() const;

	/** Interactive change for setting eraser opacity. Does not commit it. */
	void SetEraserOpacity(float InEraserOpacity);

	/** Sets a new eraser opacity to use */
	void OnEraserOpacityCommitted(float InEraserOpacity, ETextCommit::Type InCommitType);

	/** Gets the current eraser hardness to use */
	float GetEraserHardness() const;

	/** Interactive change for setting eraser hardness. Does not commit it. */
	void SetEraserHardness(float InEraserHardness);

	/** Sets a new eraser hardness to use */
	void OnEraserHardnessCommitted(float InEraserHardness, ETextCommit::Type InCommitType);

	/** Updates the latest tools that should be in the toolbar based on current active tool */
	void UpdateToolboxLatestTools();

	struct FSceneEntry
	{
		/** Provider of the doodle. Unset for the scratch drawing, which has none. */
		TWeakInterfacePtr<const IDoodleSceneObjectProvider> ProviderWeak;
		/** Whether this is the canvas' own scratch drawing. */
		bool bScratch = false;
	};

	/** Applies the change to each of the given doodles that pass the filter, as a single transaction */
	void ModifyScenes(TConstArrayView<FSceneEntry> InEntries, FText InDesc, TFunctionRef<bool(FDoodleScene&)> InModify, bool bInTransact, TFunctionRef<bool(const FSceneEntry&)> InFilter);

	/** Adds and removes the entries for the doodle objects available in this canvas' scope. */
	void RefreshSceneEntries();

	/** Visits every doodle in scope for the draw canvas to show */
	void VisitCanvasScenes(TFunctionRef<void(const FSlateCanvasScene&)> InFunc) const;

	/** Returns the scene object for the given entry, or null. */
	UDoodleSceneObject* GetSceneObject(const FSceneEntry& InEntry) const;

	/** Whether the given entry is active (writeable). */
	bool IsSceneActive(const FSceneEntry& InEntry) const;

	/** Sets the brush style the canvas hands to its tools to the latest data */
	void UpdateCanvasBrushStyle();

	/** Requests the tool settings to be saved on the next tick */
	void RequestSaveToolSettings();

	/** Saves the tool settings in editor settings, if it was requested. */
	void ConditionallySaveToolSettings();

	/** The object the canvas' drawings are scoped by, if any */
	UObject* GetProviderScope() const;

	/** Host of the overlay this mode is in */
	TSharedPtr<IEditorContext> OverlayContext;

	/** Tool categories shown in the toolbox */
	TSharedRef<FToolboxCategories> ToolboxCategories;

	/** Widget for the color bar */
	TSharedPtr<SWidget> ColorBar;

	/** Scratch scene object constructed for this canvas */
	TObjectPtr<UDoodleSceneObject> ScratchSceneObject;

	/** Transaction when moving selection */
	TSharedPtr<FScopedTransaction> MoveSelectionTransaction;

	/** Transaction that the scene objects below last stored their undo in */
	FGuid UndoTransactionId;

	/** Scene objects whose undo is stored in the transaction above, holding their scene from before it */
	TSet<FObjectKey> UndoStoredSceneObjects;

	/** Canvas widget showing every doodle in scope */
	TSharedPtr<SSlateCanvas> DrawCanvas;

	/** Every doodle in this canvas' scope (including scratch) */
	TArray<FSceneEntry> SceneEntries;

	/** Latest active providers from the registry. */
	TArray<TWeakInterfacePtr<const IDoodleSceneObjectProvider>> ActiveProviders;

	/** Registry subscriptions held while the mode is active */
	FDelegateHandle OnProvidersChangedHandle;
	FDelegateHandle OnSelectionChangedHandle;

	/** Editor settings subscription held while the mode is active */
	FDelegateHandle OnPressureCurvesChangedHandle;

	/** Type of the currently active tool, or unset before the first tool is activated */
	TOptional<EDoodleSlateToolType> ActiveToolType;

	/** Tool, brush and tool options the canvas draws with. Restored from and saved to the editor settings. */
	FDoodleSlateToolSettings ToolSettings;

	/** Whether the tool settings changed since they were last saved, with a timer pending to save them */
	bool bToolSettingsSaveRequested = false;

	/** Whether the draw canvas was in cinematic mode before a capture switched it on */
	bool bWasCinematicModeBeforeCapture = false;

	/** True during a capture. A capture places the drawings over the whole captured image. */
	bool bCapturing = false;
};

template<>
struct TModeTraits<FDefaultMode> : TModeTraitsBase<FDefaultMode>
{
	UE_API static FName GetModeName();
	UE_API static FModeMetadata GetMetadata();
};

} // UE::Doodle

#undef UE_API
