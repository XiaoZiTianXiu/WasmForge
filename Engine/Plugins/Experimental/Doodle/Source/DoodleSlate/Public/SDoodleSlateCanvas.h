// Copyright Epic Games, Inc. All Rights Reserved.
// Use of this file is governed by the Unreal Engine End User License Agreement in LICENSE.txt (https://www.unrealengine.com/eula), unless a custom license from Epic governs your use.

#pragma once

#include "DoodleView.h"
#include "Misc/Optional.h"
#include "Templates/FunctionFwd.h"
#include "UObject/ObjectKey.h"
#include "Widgets/SUserWidget.h"

#define UE_API DOODLESLATE_API

namespace UE::Doodle
{

class UDoodleSceneObject;
struct FBrushStyle;
struct FDoodleScene;
struct FSlateTool;

struct FSlateCanvasScene
{
	TObjectKey<const UDoodleSceneObject> SceneObject;
	bool bActive = false; // Whether the scene is active for write
};

/** Slate widget to view or draw doodle scenes */
class SSlateCanvas : public SUserWidget
{
public:
	using Super = SUserWidget;

	SLATE_BEGIN_ARGS(SSlateCanvas)
		: _CacheScene(true)
	{
	}
		SLATE_EVENT(TDelegate<void(TFunctionRef<void(const FSlateCanvasScene&)>)>, VisitScenes)
		SLATE_EVENT(TDelegate<void(FText, TFunctionRef<bool(FDoodleScene&)>)>, OnModifyScenes)
		SLATE_EVENT(FSimpleDelegate, OnBeginMoveSelection)
		SLATE_EVENT(FSimpleDelegate, OnEndMoveSelection)
		SLATE_ATTRIBUTE(FViewBox, ViewBox)
		SLATE_ATTRIBUTE(TOptional<FViewRect>, ViewRect)
		SLATE_ATTRIBUTE(FVector2f, DesiredSize);
		SLATE_ATTRIBUTE(ESizeMode, SizeMode);
		SLATE_ATTRIBUTE(FLinearColor, SelectionColor)
		SLATE_ARGUMENT(bool, CacheScene);
	SLATE_END_ARGS()

	[[nodiscard]] static UE_API TSharedRef<SSlateCanvas> New();

	/** View box the canvas maps drawings from when its ViewBox argument is not set */
	[[nodiscard]] static UE_API FViewBox GetDefaultViewBox();

	virtual void Construct(const FArguments& InArgs) = 0;

	/** Returns whether this canvas is currently in 'cinematic' mode. */
	virtual bool IsCinematicMode() const = 0;

	/** Sets this canvas to be in 'cinematic' mode or not. Cinematic mode disables drawing cursor and selection outlines. */
	virtual void SetCinematicMode(bool bInCinematicMode) = 0;

	/** Sets a new tool as current */
	virtual void SetCurrentTool(FSlateTool&& InTool) = 0;

	/** Sets the brush style the tool should use. Only updates on tool start. */
	virtual void SetToolBrushStyle(FBrushStyle InBrushStyle) = 0;

	/** Delete selected primitives */
	virtual void RemoveSelectedPrimitives() = 0;

	/** Refreshes the scene entries with the latest entries given by the VisitScenes delegate */
	virtual void RefreshScenes() = 0;

	/** Sets the draw order to the highest draw order found across the scenes. This is so that the next drawn primitive is drawn above the rest */
	virtual void ResetDrawOrder() = 0;
};

} // UE::Doodle

#undef UE_API
