// Copyright Epic Games, Inc. All Rights Reserved.
// Use of this file is governed by the Unreal Engine End User License Agreement in LICENSE.txt (https://www.unrealengine.com/eula), unless a custom license from Epic governs your use.

#include "Common.h"
#include "Command.h"

#include "Misc/KeyChainUtilities.h"

namespace UE::IoStore::Tool::Common
{

////////////////////////////////////////////////////////////////////////////////
FKeyChain LoadCryptoKeys(const FContext& Context)
{
	FKeyChain Ret;

	const FString Path = FString(Context.Get<FStringView>(TEXT("-CryptoKeys")));
	if (Path.IsEmpty())
	{
		return Ret;
	}

	KeyChainUtilities::LoadKeyChainFromFile(*Path, Ret);

	return Ret;
}

} // namespace UE::IoStore::Tool::Common
