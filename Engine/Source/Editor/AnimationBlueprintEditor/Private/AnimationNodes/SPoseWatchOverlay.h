// Copyright Epic Games, Inc. All Rights Reserved.
// Use of this file is governed by the Unreal Engine End User License Agreement in LICENSE.txt (https://www.unrealengine.com/eula), unless a custom license from Epic governs your use.

#pragma once

#include "Input/Reply.h"
#include "Math/Vector2D.h"
#include "Styling/SlateColor.h"
#include "UObject/WeakObjectPtr.h"
#include "UObject/WeakObjectPtrTemplates.h"
#include "Widgets/DeclarativeSyntaxSupport.h"
#include "Widgets/SCompoundWidget.h"

class UAnimBlueprint;
class UEdGraphNode;
struct FSlateBrush;

class SPoseWatchOverlay : public SCompoundWidget
{
public:
	SLATE_BEGIN_ARGS(SPoseWatchOverlay) {}
	SLATE_END_ARGS()

	void Construct(const FArguments& InArgs, UEdGraphNode* InNode);
	FVector2D GetOverlayOffset() const;
	bool IsPoseWatchValid() const;

private:
	void HandlePoseWatchesChanged(UAnimBlueprint* InAnimBlueprint, UEdGraphNode* InNode);

	FSlateColor GetPoseViewColor() const;
	const FSlateBrush* GetPoseViewIcon() const;
	FReply TogglePoseWatchVisibility();

	TWeakObjectPtr<UEdGraphNode> GraphNode;
	TWeakObjectPtr<class UPoseWatch> PoseWatch;

	static const FSlateBrush* IconVisible;
	static const FSlateBrush* IconNotVisible;
};