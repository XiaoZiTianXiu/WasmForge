// Copyright Epic Games, Inc. All Rights Reserved.
// Use of this file is governed by the Unreal Engine End User License Agreement in LICENSE.txt (https://www.unrealengine.com/eula), unless a custom license from Epic governs your use.

#pragma once

#include "Factories/Factory.h"

#include "MetaHumanInstanceFactory.generated.h"

class UMetaHumanCollection;

/**
 * Creates a MetaHuman Instance asset that assembles from the given Collection.
 *
 * An Instance can't be edited without a Collection, so this factory refuses to create one
 * unless Collection is set.
 */
UCLASS()
class METAHUMANCHARACTERPALETTEEDITOR_API UMetaHumanInstanceFactory : public UFactory
{
	GENERATED_BODY()

public:

	UMetaHumanInstanceFactory();

	/** The Collection that new Instances will assemble from. Required. */
	UPROPERTY(EditAnywhere, Category = "MetaHuman Instance")
	TObjectPtr<UMetaHumanCollection> Collection;

	//~Begin UFactory interface
	virtual UObject* FactoryCreateNew(UClass* InClass, UObject* InParent, FName InName, EObjectFlags InFlags, UObject* Context, FFeedbackContext* Warn) override;
	virtual bool ShouldShowInNewMenu() const override;
	virtual FText GetToolTip() const override;
	//~End UFactory interface
};
