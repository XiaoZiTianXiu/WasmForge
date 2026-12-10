// Copyright Epic Games, Inc. All Rights Reserved.
// Use of this file is governed by the Unreal Engine End User License Agreement in LICENSE.txt (https://www.unrealengine.com/eula), unless a custom license from Epic governs your use.

#pragma once

#include "Elements/Framework/TypedElementRowHandleArray.h"

namespace UE::Editor::DataStorage::Operations
{
	
struct FResult
{
	FRowHandleArray Created;
	FRowHandleArray Changed;
	FRowHandleArray Removed;
};

}
