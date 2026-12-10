// Copyright Epic Games, Inc. All Rights Reserved.
// Use of this file is governed by the Unreal Engine End User License Agreement in LICENSE.txt (https://www.unrealengine.com/eula), unless a custom license from Epic governs your use.
#pragma once

#include "OnlineSubsystem.h"
#include "InAppPurchaseFinalizeProxy.generated.h"

struct FInAppPurchaseReceiptInfo2;

UCLASS(MinimalAPI)
class UInAppPurchaseFinalizeProxy : public UObject
{
	GENERATED_UCLASS_BODY()

	// Finalizes a transaction for the provided transaction identifier
	UFUNCTION(BlueprintCallable, meta = (DisplayName="Finalize In-App Purchase Transaction"), Category="Online|InAppPurchase")
	static UInAppPurchaseFinalizeProxy* CreateProxyObjectForInAppPurchaseFinalize(const FInAppPurchaseReceiptInfo2& InAppPurchaseReceipt, class APlayerController* PlayerController);

private:

	/** Triggers the In-App Purchase Finalize Transaction for the specifed user */
	void Trigger(const FInAppPurchaseReceiptInfo2& InAppPurchaseReceipt, class APlayerController* PlayerController);
};
