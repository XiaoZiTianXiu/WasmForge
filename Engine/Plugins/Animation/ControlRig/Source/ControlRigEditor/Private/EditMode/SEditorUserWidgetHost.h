// Copyright Epic Games, Inc. All Rights Reserved.
// Use of this file is governed by the Unreal Engine End User License Agreement in LICENSE.txt (https://www.unrealengine.com/eula), unless a custom license from Epic governs your use.

#pragma once

#include "UObject/GCObject.h"
#include "Widgets/SCompoundWidget.h"
#include "Widgets/DeclarativeSyntaxSupport.h"

class SEditorUserWidgetHost : public SCompoundWidget, public FGCObject
{
public:
	SLATE_BEGIN_ARGS(SEditorUserWidgetHost) {}

	SLATE_END_ARGS()

	void Construct(const FArguments& InArgs, UWorld* InWorld);

	/** FGCObject interface */
	virtual void AddReferencedObjects( FReferenceCollector& Collector ) override;
	virtual FString GetReferencerName() const override
	{
		return TEXT("SEditorUserWidgetHost");
	}

private:
	/** The world we create widgets with */
	TWeakObjectPtr<UWorld> World;
};