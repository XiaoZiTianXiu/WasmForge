// Copyright Epic Games, Inc. All Rights Reserved.
// Use of this file is governed by the Unreal Engine End User License Agreement in LICENSE.txt (https://www.unrealengine.com/eula), unless a custom license from Epic governs your use.

#include "Sensitivity/Interface/ISensitiveDataWriter.h"

#include "Sensitivity/PassThroughStoreTransaction.h"

namespace UE::AssetProvenance::Sensitivity
{
TUniquePtr<ISensitiveDataStoreTransaction> ISensitiveDataWriter::CreateStoreTransaction()
{
	return MakeUnique<FPassThroughStoreTransaction>(*this);
}
}
