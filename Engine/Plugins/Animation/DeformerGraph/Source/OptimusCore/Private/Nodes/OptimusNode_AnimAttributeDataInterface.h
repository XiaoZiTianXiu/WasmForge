// Copyright Epic Games, Inc. All Rights Reserved.
// Use of this file is governed by the Unreal Engine End User License Agreement in LICENSE.txt (https://www.unrealengine.com/eula), unless a custom license from Epic governs your use.

#pragma once

#include "OptimusNode_DataInterface.h"

#include "OptimusNode_AnimAttributeDataInterface.generated.h"

// Deprecated
UCLASS(Hidden)
class UOptimusNode_AnimAttributeDataInterface :
	public UOptimusNode_DataInterface

{
public:
	GENERATED_BODY()
	UOptimusNode_AnimAttributeDataInterface();

	// UOptimusNode_DataInterface overrides
	virtual void SetDataInterfaceClass(TSubclassOf<UOptimusComputeDataInterface> InDataInterfaceClass) override;

#if WITH_EDITOR
	void PostEditChangeChainProperty(FPropertyChangedChainEvent& PropertyChangedEvent) override;
#endif


	virtual void OnDataTypeChanged(FName InTypeName) override;

protected:
	// UObject overrides
	virtual void PostDuplicate(EDuplicateMode::Type DuplicateMode) override;
	
private:
	void UpdatePinTypes();
	void UpdatePinNames();

	void ClearOutputPins();

	void RefreshOutputPins();
};
