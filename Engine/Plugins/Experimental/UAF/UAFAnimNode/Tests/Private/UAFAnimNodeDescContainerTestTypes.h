// Copyright Epic Games, Inc. All Rights Reserved.
// Use of this file is governed by the Unreal Engine End User License Agreement in LICENSE.txt (https://www.unrealengine.com/eula), unless a custom license from Epic governs your use.

#pragma once

#include "CoreMinimal.h"
#include "UAF/AnimNodeCore/UAFModifierAnimNodeDesc.h"

#include "UAFAnimNodeDescContainerTestTypes.generated.h"

// A modifier desc for the desc container tests. Each instance records itself while it lives, so that a test can check
// that the container keeps the desc alive. A reflected type, because the container keeps the desc in a
// FInstancedStruct. UHT reads only header files, so the type cannot be in the .cpp file.
USTRUCT(meta = (Hidden))
struct FUAFDescContainerTestDesc : public UE::UAF::FUAFModifierAnimNodeDesc
{
	GENERATED_BODY()

	FUAFDescContainerTestDesc()
	{
		GetLiveDescs().Add(this);
	}

	FUAFDescContainerTestDesc(const FUAFDescContainerTestDesc& Other)
		: FUAFModifierAnimNodeDesc(Other)
		, Tag(Other.Tag)
	{
		GetLiveDescs().Add(this);
	}

	FUAFDescContainerTestDesc& operator=(const FUAFDescContainerTestDesc& Other) = default;

	virtual ~FUAFDescContainerTestDesc() override
	{
		GetLiveDescs().Remove(this);
	}

	// FUAFAnimNodeDesc impl
	virtual UE::UAF::FUAFAnimNodePtr CreateInstance(UE::UAF::FUAFAnimGraphUpdateContext& Context) const override;

	// Never destroyed, because a desc can be destroyed after the static objects at shutdown
	static TSet<const FUAFDescContainerTestDesc*>& GetLiveDescs()
	{
		static TSet<const FUAFDescContainerTestDesc*>* LiveDescs = new TSet<const FUAFDescContainerTestDesc*>();
		return *LiveDescs;
	}

	// Identifies the desc that the node reads
	UPROPERTY()
	int32 Tag = 0;
};
