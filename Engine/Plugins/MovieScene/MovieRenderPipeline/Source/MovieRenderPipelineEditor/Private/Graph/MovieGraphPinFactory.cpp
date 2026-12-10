// Copyright Epic Games, Inc. All Rights Reserved.
// Use of this file is governed by the Unreal Engine End User License Agreement in LICENSE.txt (https://www.unrealengine.com/eula), unless a custom license from Epic governs your use.

#include "Graph/MovieGraphPinFactory.h"

#include "KismetPins/SGraphPinExec.h"
#include "MovieGraphSchema.h"

TSharedPtr<SGraphPin> FMovieGraphPanelPinFactory::CreatePin(UEdGraphPin* InPin) const
{
	if (InPin->GetSchema()->IsA<UMovieGraphSchema>() && InPin->PinType.PinCategory == UMovieGraphSchema::PC_Branch)
	{
		return SNew(SGraphPinExec, InPin);
	}

	return nullptr;
}