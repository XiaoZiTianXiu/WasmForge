// Copyright Epic Games, Inc. All Rights Reserved.
// Use of this file is governed by the Unreal Engine End User License Agreement in LICENSE.txt (https://www.unrealengine.com/eula), unless a custom license from Epic governs your use.

#include "Containers/StringView.h"

namespace UE::IoStore::Tool { class FContext; }
struct FKeyChain;

namespace UE::IoStore::Tool::Common
{

////////////////////////////////////////////////////////////////////////////////
FKeyChain LoadCryptoKeys(const FContext& Context);

} // namespace UE::IoStore::Tool::Common
