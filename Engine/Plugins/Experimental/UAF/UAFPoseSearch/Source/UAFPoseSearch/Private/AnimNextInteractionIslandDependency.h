// Copyright Epic Games, Inc. All Rights Reserved.
// Use of this file is governed by the Unreal Engine End User License Agreement in LICENSE.txt (https://www.unrealengine.com/eula), unless a custom license from Epic governs your use.

#pragma once

#include "PoseSearch/PoseSearchInteractionIsland.h"

namespace UE::UAF::PoseSearch
{
	class FModule;
}

namespace UE::PoseSearch
{

struct FAnimNextInteractionIslandDependency : public IInteractionIslandDependency
{
private:
	friend UE::UAF::PoseSearch::FModule;
	
	virtual bool CanMakeDependency(const UObject* InIslandObject, const UObject* InObject) const override;
	virtual const FTickFunction* FindTickFunction(UObject* InObject) const override;

	virtual void AddPrerequisite(UObject* InIslandObject, FTickFunction& InIslandTickFunction, UObject* InObject) const override;
	virtual void AddSubsequent(UObject* InIslandObject, FTickFunction& InIslandTickFunction, UObject* InObject) const override;
	virtual void RemovePrerequisite(UObject* InIslandObject, FTickFunction& InIslandTickFunction, UObject* InObject) const override;
	virtual void RemoveSubsequent(UObject* InIslandObject, FTickFunction& InIslandTickFunction, UObject* InObject) const override;

	// Single impl for modular feature
	static FAnimNextInteractionIslandDependency ModularFeature;
};

}

