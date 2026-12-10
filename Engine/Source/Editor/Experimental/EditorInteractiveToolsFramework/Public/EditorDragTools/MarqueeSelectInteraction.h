// Copyright Epic Games, Inc. All Rights Reserved.
// Use of this file is governed by the Unreal Engine End User License Agreement in LICENSE.txt (https://www.unrealengine.com/eula), unless a custom license from Epic governs your use.

#pragma once
#include "DragToolInteraction.h"

#include "MarqueeSelectInteraction.generated.h"

#define UE_API EDITORINTERACTIVETOOLSFRAMEWORK_API

class FCanvas;
class FEditorViewportClient;
class FSceneView;
class UModel;

/**
 * Base class for tools that use a marquee selection behavior
 */
UCLASS(MinimalAPI, Transient)
class UMarqueeSelectInteraction : public UDragToolInteraction
{
	GENERATED_BODY()

public:
	UE_API UMarqueeSelectInteraction();

	UE_API virtual void Draw(FCanvas* InCanvas, IToolsContextRenderAPI* InRenderAPI) override;
	
protected:

	/**
	 * @return Whether selection should only include items completely contained by the box.  
	 */
	bool IsWindowSelection() const;

	TWeakObjectPtr<UViewportClickDragBehavior> ClickDragInputBehavior;
};

#undef UE_API
