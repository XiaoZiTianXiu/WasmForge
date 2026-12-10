// Copyright Epic Games, Inc. All Rights Reserved.
// Use of this file is governed by the Unreal Engine End User License Agreement in LICENSE.txt (https://www.unrealengine.com/eula), unless a custom license from Epic governs your use.

#pragma once

#include "UObject/ObjectMacros.h"
#include "Factories/Factory.h"
#include "DaySequenceFactoryNew.generated.h"

class UDaySequence;

/** Implements a factory for UDaySequence objects. */
UCLASS(BlueprintType, hidecategories=Object)
class UDaySequenceFactoryNew : public UFactory
{
	GENERATED_BODY()
public:
	UDaySequenceFactoryNew();
	
	// UFactory Interface
	virtual UObject* FactoryCreateNew(UClass* Class, UObject* InParent, FName Name, EObjectFlags Flags, UObject* Context, FFeedbackContext* Warn) override;
	virtual bool ShouldShowInNewMenu() const override;

private:

	void AddDefaultBindings(UDaySequence* NewDaySequence);
};
