// Copyright Epic Games, Inc. All Rights Reserved.
// Use of this file is governed by the Unreal Engine End User License Agreement in LICENSE.txt (https://www.unrealengine.com/eula), unless a custom license from Epic governs your use.

#pragma once

#include "Components/PrimitiveComponent.h"
#include "Misc/MTTransactionallySafeAccessDetector.h"
#include "Misc/TransactionallySafeCriticalSection.h"
#include "Misc/TransactionallySafeRWLock.h"
#include "AutoRTFMTestPrimitiveComponent.generated.h"

UCLASS()
class UAutoRTFMTestPrimitiveComponent : public UPrimitiveComponent
{
	GENERATED_BODY()

public:
	int Value = 42;

	UBodySetup* BodySetup = nullptr;

	UBodySetup* GetBodySetup() override { return BodySetup; }

	// Various AutoRTFM-complex member fields, so that the tests exercise their
	// ctor / dtors in interesting ways.
	FTransactionallySafeCriticalSection CriticalSection;
	FTransactionallySafeRWLock RWLock;
	UE_MT_DECLARE_TS_RW_ACCESS_DETECTOR(RWAccessDetector)
};
