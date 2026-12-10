// Copyright Epic Games, Inc. All Rights Reserved.
// Use of this file is governed by the Unreal Engine End User License Agreement in LICENSE.txt (https://www.unrealengine.com/eula), unless a custom license from Epic governs your use.
#pragma once

#include "CoreMinimal.h"
#include "Widgets/DeclarativeSyntaxSupport.h"
#include "Input/Reply.h"
#include "Widgets/SWidget.h"
#include "Widgets/SCompoundWidget.h"
#include "PropertyCustomizationHelpers.h"
#include "Widgets/Input/SMenuAnchor.h"

class AActor;

class SPropertySceneOutliner : public SCompoundWidget
{
public:
	SLATE_BEGIN_ARGS( SPropertySceneOutliner ) {}
		SLATE_EVENT( FOnGetActorFilters, OnGetActorFilters )
		SLATE_EVENT( FOnActorSelected, OnActorSelected )
	SLATE_END_ARGS()

	void Construct( const FArguments& InArgs );
private:

	FReply OnClicked();

	TSharedRef<SWidget> OnGenerateSceneOutliner();

	void OnActorSelectedFromOutliner( AActor* InActor );

private:
	/** Menu anchor for opening and closing the scene outliner */
	TSharedPtr< class SMenuAnchor > SceneOutlinerAnchor;

	FOnGetActorFilters OnGetActorFilters;
	FOnActorSelected OnActorSelected;
};
