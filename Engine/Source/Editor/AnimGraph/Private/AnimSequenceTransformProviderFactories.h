// Copyright Epic Games, Inc. All Rights Reserved.
// Use of this file is governed by the Unreal Engine End User License Agreement in LICENSE.txt (https://www.unrealengine.com/eula), unless a custom license from Epic governs your use.

#pragma once

#include "Factories/Factory.h"
#include "AnimSequenceTransformProviderFactories.generated.h"

UCLASS()
class UAnimSequenceTransformProviderLayerStackFactory : public UFactory
{
	GENERATED_BODY()

public:
	UAnimSequenceTransformProviderLayerStackFactory();
	virtual FText GetDisplayName() const override;
	virtual UObject* FactoryCreateNew(UClass* Class, UObject* InParent, FName Name, EObjectFlags Flags, UObject* Context, FFeedbackContext* Warn) override;
};

UCLASS()
class UAnimSequenceTransformProviderSequenceListFactory : public UFactory
{
	GENERATED_BODY()

public:
	UAnimSequenceTransformProviderSequenceListFactory();
	virtual FText GetDisplayName() const override;
	virtual UObject* FactoryCreateNew(UClass* Class, UObject* InParent, FName Name, EObjectFlags Flags, UObject* Context, FFeedbackContext* Warn) override;
};

UCLASS()
class UAnimSequenceTransformProviderBlendSpaceListFactory : public UFactory
{
	GENERATED_BODY()

public:
	UAnimSequenceTransformProviderBlendSpaceListFactory();
	virtual FText GetDisplayName() const override;
	virtual UObject* FactoryCreateNew(UClass* Class, UObject* InParent, FName Name, EObjectFlags Flags, UObject* Context, FFeedbackContext* Warn) override;
};
