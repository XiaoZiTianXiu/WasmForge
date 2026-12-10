// Copyright Epic Games, Inc. All Rights Reserved.
// Use of this file is governed by the Unreal Engine End User License Agreement in LICENSE.txt (https://www.unrealengine.com/eula), unless a custom license from Epic governs your use.

#include "ActorPalette.h"
#include "ActorPaletteViewport.h"
#include "ActorPaletteViewportClient.h"

//////////////////////////////////////////////////////////////////////
// SActorPalette

void SActorPalette::Construct(const FArguments& InArgs, int32 InTabIndex)
{
	TabIndex = InTabIndex;

	ActorPaletteViewportClient = MakeShareable(new FActorPaletteViewportClient(TabIndex));
	ActorPaletteViewport = SNew(SActorPaletteViewport, ActorPaletteViewportClient, TabIndex);
	ActorPaletteViewportClient->SetOwnerWidget(ActorPaletteViewport);

	ChildSlot
	[
		ActorPaletteViewport.ToSharedRef()
	];
}
