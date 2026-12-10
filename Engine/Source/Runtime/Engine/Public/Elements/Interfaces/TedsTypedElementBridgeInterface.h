// Copyright Epic Games, Inc. All Rights Reserved.
// Use of this file is governed by the Unreal Engine End User License Agreement in LICENSE.txt (https://www.unrealengine.com/eula), unless a custom license from Epic governs your use.

#pragma once

#include "DataStorage/Handles.h"
#include "Elements/Framework/TypedElementHandle.h"
#include "UObject/Interface.h"

#include "TedsTypedElementBridgeInterface.generated.h"

UINTERFACE(MinimalAPI, meta = (CannotImplementInterfaceInBlueprint))
class UTedsTypedElementBridgeInterface : public UInterface
{
	GENERATED_BODY()
};

class ITedsTypedElementBridgeInterface
{
	GENERATED_BODY()

public:
	virtual FTedsRowHandle GetRowHandle(const FTypedElementHandle& InElementHandle) const { return FTedsRowHandle(); }
};

template <>
struct TTypedElement<ITedsTypedElementBridgeInterface> : public TTypedElementBase<ITedsTypedElementBridgeInterface>
{
	FTedsRowHandle GetRowHandle() const { return InterfacePtr->GetRowHandle(*this); }
};
