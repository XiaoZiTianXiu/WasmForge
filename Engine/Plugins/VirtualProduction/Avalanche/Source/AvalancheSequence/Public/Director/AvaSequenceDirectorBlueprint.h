// Copyright Epic Games, Inc. All Rights Reserved.
// Use of this file is governed by the Unreal Engine End User License Agreement in LICENSE.txt (https://www.unrealengine.com/eula), unless a custom license from Epic governs your use.

#pragma once

#include "AvaSequenceDirectorShared.h"
#include "Containers/Array.h"
#include "Containers/ContainersFwd.h"
#include "Engine/Blueprint.h"
#include "AvaSequenceDirectorBlueprint.generated.h"

UCLASS(MinimalAPI)
class UAvaSequenceDirectorBlueprint : public UBlueprint
{
	GENERATED_BODY()

public:
	AVALANCHESEQUENCE_API TConstArrayView<FAvaSequenceInfo> GetSequenceInfos();

protected:
	//~ Begin UBlueprint
#if WITH_EDITOR
	virtual UClass* GetBlueprintClass() const override;
	virtual void GetReparentingRules(TSet<const UClass*>& OutAllowedChildrenOfClasses, TSet<const UClass*>& OutDisallowedChildrenOfClasses) const override;
#endif
	//~ End UBlueprint

private:
	void UpdateSequenceInfos();

	UPROPERTY()
	TArray<FAvaSequenceInfo> SequenceInfos;
};
