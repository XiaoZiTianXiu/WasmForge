// Copyright Epic Games, Inc. All Rights Reserved.
// Use of this file is governed by the Unreal Engine End User License Agreement in LICENSE.txt (https://www.unrealengine.com/eula), unless a custom license from Epic governs your use.

#pragma once

#include "Containers/ArrayView.h"
#include "CoreMinimal.h"
#include "Math/Vector.h"
#include "UObject/NoExportTypes.h"
#include "UObject/ObjectMacros.h"

#include "DNACalibCommand.h"

class FDNACalibRemoveJointAnimationCommand : public IDNACalibCommand {
public:
	DNACALIBMODULE_API FDNACalibRemoveJointAnimationCommand();
	DNACALIBMODULE_API FDNACalibRemoveJointAnimationCommand(uint16 JointIndex);
	DNACALIBMODULE_API FDNACalibRemoveJointAnimationCommand(TArrayView<uint16> JointIndices);

	DNACALIBMODULE_API ~FDNACalibRemoveJointAnimationCommand();

	FDNACalibRemoveJointAnimationCommand(const FDNACalibRemoveJointAnimationCommand&) = delete;
	FDNACalibRemoveJointAnimationCommand& operator=(const FDNACalibRemoveJointAnimationCommand&) = delete;

	DNACALIBMODULE_API FDNACalibRemoveJointAnimationCommand(FDNACalibRemoveJointAnimationCommand&&);
	DNACALIBMODULE_API FDNACalibRemoveJointAnimationCommand& operator=(FDNACalibRemoveJointAnimationCommand&&);

	DNACALIBMODULE_API void SetJointIndex(uint16 JointIndex);
	DNACALIBMODULE_API void SetJointIndices(TArrayView<uint16> JointIndices);
	DNACALIBMODULE_API void Run(FDNACalibDNAReader* Output) override;

private:
	class Impl;
	TUniquePtr<Impl> ImplPtr;
};
