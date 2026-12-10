// Copyright Epic Games, Inc. All Rights Reserved.
// Use of this file is governed by the Unreal Engine End User License Agreement in LICENSE.txt (https://www.unrealengine.com/eula), unless a custom license from Epic governs your use.

#pragma once

#include "CoreTypes.h"

namespace UE::Core::Private
{

class FPlayInEditorLoadingScope
{
public:
	CORE_API FPlayInEditorLoadingScope(int32 PlayInEditorID);
	CORE_API ~FPlayInEditorLoadingScope();
private:
	int32 OldValue;
};

}