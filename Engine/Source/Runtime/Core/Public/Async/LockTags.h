// Copyright Epic Games, Inc. All Rights Reserved.
// Use of this file is governed by the Unreal Engine End User License Agreement in LICENSE.txt (https://www.unrealengine.com/eula), unless a custom license from Epic governs your use.

#pragma once

namespace UE
{

/** Use to acquire a lock on construction. */
inline constexpr struct FAcquireLock final { explicit FAcquireLock() = default; } AcquireLock;

/** Use with dynamic locks to defer locking on construction. */
inline constexpr struct FDeferLock final { explicit FDeferLock() = default; } DeferLock;

} // UE
