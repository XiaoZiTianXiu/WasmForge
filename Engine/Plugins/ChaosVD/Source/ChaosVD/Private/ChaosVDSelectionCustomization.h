// Copyright Epic Games, Inc. All Rights Reserved.
// Use of this file is governed by the Unreal Engine End User License Agreement in LICENSE.txt (https://www.unrealengine.com/eula), unless a custom license from Epic governs your use.

#pragma once
#include "Elements/Framework/TypedElementSelectionSet.h"
#include "Templates/SharedPointer.h"

class FChaosVDScene;

/** Customization class used to intercept selection actions and route Selection Events into CVD's Scene*/
class FChaosVDSelectionCustomization : public FTypedElementSelectionCustomization
{
public:
	FChaosVDSelectionCustomization(const TWeakPtr<FChaosVDScene>& InScene) : SceneWeakPtr(InScene)
	{
	}
	
	virtual bool DeselectElement(const TTypedElement<ITypedElementSelectionInterface>& InElementSelectionHandle, FTypedElementListRef InSelectionSet, const FTypedElementSelectionOptions& InSelectionOptions) override;
	virtual bool SelectElement(const TTypedElement<ITypedElementSelectionInterface>& InElementSelectionHandle, FTypedElementListRef InSelectionSet, const FTypedElementSelectionOptions& InSelectionOptions) override;

protected:
	TWeakPtr<FChaosVDScene> SceneWeakPtr;
};
