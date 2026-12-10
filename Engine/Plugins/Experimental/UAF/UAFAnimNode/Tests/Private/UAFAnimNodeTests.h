// Copyright Epic Games, Inc. All Rights Reserved.
// Use of this file is governed by the Unreal Engine End User License Agreement in LICENSE.txt (https://www.unrealengine.com/eula), unless a custom license from Epic governs your use.

#pragma once

#include "UAF/AnimOpCore/UAFAnimOp.h"
#include "UAFAssetInstance.h"

namespace UE::UAF::Tests
{
	// Friend of FUAFAssetInstance: wires a headless host chain so a test can place an instance
	// component at a chosen depth. No asset and no variables are involved.
	struct FUAFAnimNodeTestFixture
	{
		static void SetHost(FUAFAssetInstance& InInstance, FUAFAssetInstance* InHost)
		{
			InInstance.HostInstance = InHost;
		}
	};

	struct FUAFDummyPreAnimOp : public FUAFAnimOp
	{
		UAF_DECLARE_ANIMOP(FUAFDummyPreAnimOp)

			FUAFDummyPreAnimOp()
			: FUAFAnimOp(0, 0)
		{
			InitializeAs<FUAFDummyPreAnimOp>();
		}
	};

	struct FUAFDummyPostAnimOp : public FUAFAnimOp
	{
		UAF_DECLARE_ANIMOP(FUAFDummyPostAnimOp)

			FUAFDummyPostAnimOp(uint8 InNumInputs = 0)
			: FUAFAnimOp(InNumInputs, 1)
		{
			InitializeAs<FUAFDummyPostAnimOp>();
		}
	};
}
