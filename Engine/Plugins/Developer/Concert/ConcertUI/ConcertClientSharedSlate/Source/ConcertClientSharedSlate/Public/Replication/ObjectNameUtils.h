// Copyright Epic Games, Inc. All Rights Reserved.
// Use of this file is governed by the Unreal Engine End User License Agreement in LICENSE.txt (https://www.unrealengine.com/eula), unless a custom license from Epic governs your use.

#pragma once

#include "UObject/SoftObjectPtr.h"

class FText;

namespace UE::ConcertClientSharedSlate
{
	/** @return The display name of ObjectPath to use for Concert replication UI. */
	CONCERTCLIENTSHAREDSLATE_API FText GetObjectDisplayName(const TSoftObjectPtr<>& ObjectPath);
}

