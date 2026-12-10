// Copyright Epic Games, Inc. All Rights Reserved.
// Use of this file is governed by the Unreal Engine End User License Agreement in LICENSE.txt (https://www.unrealengine.com/eula), unless a custom license from Epic governs your use.

#pragma once

#include "Framework/Commands/UIAction.h"
#include "Templates/SharedPointerFwd.h"
#include "Templates/UniquePtr.h"

class FUICommandInfo;

namespace UE::TweeningUtilsEditor
{
class FCommandChordUpListener { public: virtual ~FCommandChordUpListener() = default; };

/**
 * Listens for the command chord going up as there is no built-in system for this.
 * @return Listener object. When it goes out of scope, the subscription is cleaned up.
 */
TUniquePtr<FCommandChordUpListener> ListenForCommandChordUp(const TSharedRef<FUICommandInfo>& InCommand, FExecuteAction InAction);
TUniquePtr<FCommandChordUpListener> ListenForCommandChordUp(const TSharedPtr<FUICommandInfo>& InCommand, FExecuteAction InAction);
}
