// Copyright Epic Games, Inc. All Rights Reserved.
// Use of this file is governed by the Unreal Engine End User License Agreement in LICENSE.txt (https://www.unrealengine.com/eula), unless a custom license from Epic governs your use.

#pragma once

#include "CoreMinimal.h"
#include "Factories/Factory.h"
#include "StructUtils/InstancedStruct.h"
#include "Widgets/SWindow.h"

#include "BlendProfileStandaloneFactory.generated.h"

enum class EBlendProfileStandaloneType;
class UHierarchyTable_TableTypeHandler;

UCLASS()
class UBlendProfileStandaloneFactory : public UFactory
{
	GENERATED_BODY()

public:
	UBlendProfileStandaloneFactory();

	// UFactory interface
	UObject* FactoryCreateNew(UClass* Class, UObject* InParent, FName Name, EObjectFlags Flags, UObject* Context, FFeedbackContext* Warn) override;
	virtual bool ConfigureProperties() override;

private:
	bool ConfigureBlendProfileType();

	bool ConfigureBlendProfileHierarchy();

	EBlendProfileStandaloneType BlendProfileType;

	TSharedPtr<SWindow> PickerWindow;

	FInstancedStruct TableMetadata;

	UPROPERTY()
	TObjectPtr<UHierarchyTable_TableTypeHandler> TableHandler;
};
