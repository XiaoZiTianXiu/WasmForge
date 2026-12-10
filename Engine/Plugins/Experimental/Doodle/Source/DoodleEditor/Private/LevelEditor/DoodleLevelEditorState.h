// Copyright Epic Games, Inc. All Rights Reserved.
// Use of this file is governed by the Unreal Engine End User License Agreement in LICENSE.txt (https://www.unrealengine.com/eula), unless a custom license from Epic governs your use.

#pragma once

#include "Delegates/IDelegateInstance.h"
#include "DoodleScene.h"
#include "EditorState/WorldEditorState.h"
#include "Misc/Optional.h"
#include "Templates/SharedPointer.h"
#include "Templates/UnrealTemplate.h"
#include "DoodleLevelEditorState.generated.h"

class ILevelEditor;
class SEditorViewport;

namespace UE::Doodle
{

/** Temporarily enables capture for UDoodleLevelEditorState, of the drawing in the given viewport */
struct FDoodleLevelEditorStateCaptureScope
{
	UE_NONCOPYABLE(FDoodleLevelEditorStateCaptureScope);

	explicit FDoodleLevelEditorStateCaptureScope(TSharedPtr<const SEditorViewport> InEditorViewport);
	~FDoodleLevelEditorStateCaptureScope();

	/** Returns the viewport whose drawing is captured */
	TSharedPtr<const SEditorViewport> GetEditorViewport() const;

private:
	/** Viewport whose drawing is captured */
	TWeakPtr<const SEditorViewport> EditorViewportWeak;

	/** Capture scope this one is nested in, if any */
	const FDoodleLevelEditorStateCaptureScope* PreviousScope;
};

UCLASS()
class UDoodleLevelEditorState : public UWorldDependantEditorState
{
	GENERATED_BODY()

protected:
	//~ Begin UEditorState
	virtual FText GetCategoryText() const override;
	virtual FOperationResult CaptureState() override;
	virtual FOperationResult RestoreState() const override;
	//~ End UEditorState

private:
	/** Restores the canvas state of the level editor viewport with the scene data stored in this state */
	void RestoreCanvasState(TSharedPtr<ILevelEditor> InLevelEditor) const;

	/** If set, the scene data that was stored. Unset means that there was no scene available when CaptureState() was called. */
	UPROPERTY()
	TOptional<FDoodleScene> Scene;

	/** Handle to when the level editor is created in case it's not available when restoring state */
	mutable FDelegateHandle OnLevelEditorCreatedDelegateHandle;
};

} // UE::Doodle
