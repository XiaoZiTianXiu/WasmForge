// Copyright Epic Games, Inc. All Rights Reserved.
// Use of this file is governed by the Unreal Engine End User License Agreement in LICENSE.txt (https://www.unrealengine.com/eula), unless a custom license from Epic governs your use.

#include "EditMode/SEditorUserWidgetHost.h"
#include "Engine/World.h"

void SEditorUserWidgetHost::Construct(const FArguments& InArgs, UWorld* InWorld)
{
	check(InWorld);
	World = InWorld;
	
	ChildSlot
	[
		SNullWidget::NullWidget
	];
}

void SEditorUserWidgetHost::AddReferencedObjects(FReferenceCollector& Collector)
{
}
