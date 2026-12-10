// Copyright Epic Games, Inc. All Rights Reserved.
// Use of this file is governed by the Unreal Engine End User License Agreement in LICENSE.txt (https://www.unrealengine.com/eula), unless a custom license from Epic governs your use.

#pragma once

#include "ComponentVisualizer.h" // FCachedComponentVisualizer
#include "Elements/Framework/TypedElementHandle.h"
#include "UObject/Interface.h"

#include "TypedElementEditorVisualizerInterface.generated.h"

class UTypedElementSelectionSet;

UINTERFACE(MinimalAPI, meta = (CannotImplementInterfaceInBlueprint))
class UTypedElementEditorVisualizerInterface : public UInterface
{
	GENERATED_BODY()
};

class UE_EXPERIMENTAL(5.8, "ITypedElementEditorVisualizerInterface is currently used to bridge non-actor "
	"elements to actor component visualizers, but it may be removed as another visualizer system comes online.")
	ITypedElementEditorVisualizerInterface
{
	GENERATED_BODY()

public:

	//~ Mirrors UUnrealEdEngine::FComponentVisualizerForSelection to avoid exposing that struct, as this interface might
	//~  be temporary.
	struct FComponentVisualizerForSelection
	{
		FCachedComponentVisualizer ComponentVisualizer;
		TOptional<TFunction<bool(void)>> IsEnabledDelegate;
	};

	/**
	 * For given element, appends any additional visualizers to use
	 */
	virtual bool GetComponentVisualizersToUse(const FTypedElementHandle& InElementHandle, const UTypedElementSelectionSet* SelectionSet, 
		TArray<FComponentVisualizerForSelection>& VisualizersOut) const
	{ 
		return false; 
	}
};

template <>
struct TTypedElement<ITypedElementEditorVisualizerInterface> : public TTypedElementBase<ITypedElementEditorVisualizerInterface>
{
	bool GetComponentVisualizersToUse(const UTypedElementSelectionSet* SelectionSet,
		TArray<ITypedElementEditorVisualizerInterface::FComponentVisualizerForSelection>& VisualizersOut) const
	{ 
		return InterfacePtr->GetComponentVisualizersToUse(*this, SelectionSet, VisualizersOut);
	}
};
