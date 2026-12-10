// Copyright Epic Games, Inc. All Rights Reserved.
// Use of this file is governed by the Unreal Engine End User License Agreement in LICENSE.txt (https://www.unrealengine.com/eula), unless a custom license from Epic governs your use.

#pragma once

#include "Elements/Framework/TypedElementListFwd.h"
#include "Elements/Interfaces/TypedElementSelectionInterface.h"

#include "ActorDescElementSelectionInterface.generated.h"

/**
 * Selection interface for FActorDescElementData. Mirrors selection state into the TEDS row via FTypedElementSelectionColumn
 */
UCLASS(MinimalAPI)
class UActorDescElementSelectionInterface : public UObject, public ITypedElementSelectionInterface
{
	GENERATED_BODY()

public:
	TEDSEDITORCOMPATIBILITY_API virtual bool SelectElement(const FTypedElementHandle& InElementHandle, const FTypedElementListPtr& InSelectionSet, 
		const FTypedElementSelectionOptions& InSelectionOptions) override;
	TEDSEDITORCOMPATIBILITY_API virtual bool DeselectElement(const FTypedElementHandle& InElementHandle, const FTypedElementListPtr& InSelectionSet, 
		const FTypedElementSelectionOptions& InSelectionOptions) override;
};
