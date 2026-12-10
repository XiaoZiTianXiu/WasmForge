// Copyright Epic Games, Inc. All Rights Reserved.
// Use of this file is governed by the Unreal Engine End User License Agreement in LICENSE.txt (https://www.unrealengine.com/eula), unless a custom license from Epic governs your use.

#pragma once

#include "Misc/DataValidation/Fixer.h"
#include "Templates/SharedPointer.h"
#include "UObject/NameTypes.h"
#include "UObject/SoftObjectPath.h"

class FTokenizedMessage;
struct FAnimNextVariableReference;

namespace UE::UAF::UncookedOnly
{

// Rescopes a provider variable to Input from a fix link on a Blueprint compiler error.
// The message row polls applicability every paint, so GetApplicability must never load the asset.
struct FVariableScopeInputFixer : DataValidation::IFixer
{
	// No-op when the reference carries no provider asset.
	static void AddFixToken(const TSharedRef<FTokenizedMessage>& InMessage, const FAnimNextVariableReference& InReference);

	virtual EFixApplicability GetApplicability(int32 InFixIndex) const override;
	virtual FFixResult ApplyFix(int32 InFixIndex) override;

	FSoftObjectPath ProviderAssetPath;
	FName VariableName;
};

}
