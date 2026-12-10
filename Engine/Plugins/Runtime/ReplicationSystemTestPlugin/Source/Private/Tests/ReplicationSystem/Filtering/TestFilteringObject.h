// Copyright Epic Games, Inc. All Rights Reserved.
// Use of this file is governed by the Unreal Engine End User License Agreement in LICENSE.txt (https://www.unrealengine.com/eula), unless a custom license from Epic governs your use.

#pragma once

#include "Tests/ReplicationSystem/ReplicatedTestObject.h"
#include "TestFilteringObject.generated.h"

UCLASS()
class UTestFilteringObject : public UReplicatedTestObject
{
	GENERATED_BODY()

public:
	void SetFilterOut(bool bFilterOut);
	bool GetFilterOut() const { return NetTest_FilterOut; }

	UPROPERTY(Replicated)
	uint32 ReplicatedCounter = 0;

protected:
	virtual void RegisterReplicationFragments(UE::Net::FFragmentRegistrationContext& Fragments, UE::Net::EFragmentRegistrationFlags RegistrationFlags) override;

private:
	// The property name below violates the UE coding standard due to hardcoded prefix in the descriptor builder for testing purposes.
	UPROPERTY(Replicated)
	bool NetTest_FilterOut = false;
};
