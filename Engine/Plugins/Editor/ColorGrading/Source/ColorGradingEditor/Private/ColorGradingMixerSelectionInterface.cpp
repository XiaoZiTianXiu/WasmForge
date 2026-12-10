// Copyright Epic Games, Inc. All Rights Reserved.
// Use of this file is governed by the Unreal Engine End User License Agreement in LICENSE.txt (https://www.unrealengine.com/eula), unless a custom license from Epic governs your use.

#include "ColorGradingMixerSelectionInterface.h"

#include "ColorGradingMixerObjectFilterRegistry.h"

FColorGradingMixerSelectionInterface::FColorGradingMixerSelectionInterface()
{
	SelectionHandlers = FColorGradingMixerObjectFilterRegistry::CreateSelectionHandlers();
	for (const TSharedPtr<IColorGradingMixerSelectionHandler>& Handler : SelectionHandlers)
	{
		Handler->OnSelectionChanged.BindRaw(this, &FColorGradingMixerSelectionInterface::OnEditorSelectionChanged);
	}
}

void FColorGradingMixerSelectionInterface::SelectSubObjects(const TArray<UObject*>& InSelectedSubObjects, bool bShouldSelect, bool bSelectEvenIfHidden)
{
	for (const TSharedPtr<IColorGradingMixerSelectionHandler>& Handler : SelectionHandlers)
	{
		TArray<UObject*> Subselection;
		for (UObject* Object : InSelectedSubObjects)
		{
			if (Handler->CanSelectSubObject(Object))
			{
				Subselection.Add(Object);
			}
		}

		Handler->SelectSubObjects(Subselection, bShouldSelect, bSelectEvenIfHidden);
	}
}

TArray<UObject*> FColorGradingMixerSelectionInterface::GetSelectedSubObjects() const
{
	TArray<UObject*> SelectedSubObjects;
	
	for (const TSharedPtr<IColorGradingMixerSelectionHandler>& Handler : SelectionHandlers)
	{
		SelectedSubObjects.Append(Handler->GetSelectedSubObjectsInEditor());
	}
	
	return SelectedSubObjects;
}

void FColorGradingMixerSelectionInterface::OnEditorSelectionChanged()
{
	OnSelectionChanged().Broadcast();
}
