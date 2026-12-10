// Copyright Epic Games, Inc. All Rights Reserved.
// Use of this file is governed by the Unreal Engine End User License Agreement in LICENSE.txt (https://www.unrealengine.com/eula), unless a custom license from Epic governs your use.

#pragma once

#include "CoreMinimal.h"
#include "UObject/ObjectMacros.h"
#include "UObject/ScriptMacros.h"
#include "Binding/PropertyBinding.h"
#include "TextBinding.generated.h"

UCLASS(MinimalAPI)
class UTextBinding : public UPropertyBinding
{
	GENERATED_BODY()

public:

	UMG_API virtual bool IsSupportedSource(FProperty* Property) const override;
	UMG_API virtual bool IsSupportedDestination(FProperty* Property) const override;

	UMG_API virtual void Bind(FProperty* Property, FScriptDelegate* Delegate) override;

	UFUNCTION()
	UMG_API FText GetTextValue() const;

	UFUNCTION()
	UMG_API FString GetStringValue() const;

private:

	enum class EConversion : uint8
	{
		None,
		String,
		Words,
		Integer,
		Float
	};

	mutable TOptional<EConversion> NeedsConversion;
};
