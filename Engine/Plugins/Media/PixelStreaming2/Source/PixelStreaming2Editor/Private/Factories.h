// Copyright Epic Games, Inc. All Rights Reserved.
// Use of this file is governed by the Unreal Engine End User License Agreement in LICENSE.txt (https://www.unrealengine.com/eula), unless a custom license from Epic governs your use.

#pragma once

#include "Factories/Factory.h"

#include "Factories.generated.h"

/**
 * ---------- UPixelStreaming2MediaTextureFactory -------------------
 */
UCLASS()
class UPixelStreaming2MediaTextureFactory : public UFactory
{
	GENERATED_UCLASS_BODY()

public:
	virtual FText	 GetDisplayName() const override;
	virtual UObject* FactoryCreateNew(UClass* InClass, UObject* InParent, FName InName, EObjectFlags Flags, UObject* Context, FFeedbackContext* Warn) override;
};

/**
 * ---------- UPixelStreaming2VideoProducerBackBufferFactory -------------------
 */
UCLASS()
class UPixelStreaming2VideoProducerBackBufferFactory : public UFactory
{
	GENERATED_UCLASS_BODY()

public:
	virtual FText	 GetDisplayName() const override;
	virtual uint32	 GetMenuCategories() const override;
	virtual UObject* FactoryCreateNew(UClass* InClass, UObject* InParent, FName InName, EObjectFlags Flags, UObject* Context, FFeedbackContext* Warn) override;
};

/**
 * ---------- UPixelStreaming2VideoProducerMediaCaptureFactory -------------------
 */
UCLASS()
class UPixelStreaming2VideoProducerMediaCaptureFactory : public UFactory
{
	GENERATED_UCLASS_BODY()

public:
	virtual FText	 GetDisplayName() const override;
	virtual uint32	 GetMenuCategories() const override;
	virtual UObject* FactoryCreateNew(UClass* InClass, UObject* InParent, FName InName, EObjectFlags Flags, UObject* Context, FFeedbackContext* Warn) override;
};

/**
 * ---------- UPixelStreaming2VideoProducerRenderTargetFactory -------------------
 */
UCLASS()
class UPixelStreaming2VideoProducerRenderTargetFactory : public UFactory
{
	GENERATED_UCLASS_BODY()

public:
	virtual FText	 GetDisplayName() const override;
	virtual uint32	 GetMenuCategories() const override;
	virtual UObject* FactoryCreateNew(UClass* InClass, UObject* InParent, FName InName, EObjectFlags Flags, UObject* Context, FFeedbackContext* Warn) override;
};