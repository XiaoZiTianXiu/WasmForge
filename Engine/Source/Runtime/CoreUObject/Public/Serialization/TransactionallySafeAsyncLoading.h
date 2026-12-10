// Copyright Epic Games, Inc. All Rights Reserved.
// Use of this file is governed by the Unreal Engine End User License Agreement in LICENSE.txt (https://www.unrealengine.com/eula), unless a custom license from Epic governs your use.

#pragma once

class IAsyncPackageLoader;

/**
 * Creates a new instance of the Transactionally Safe Async Package Loader.
 *
 * @param WrappedPackageLoader The underlying package loader to use when not in a transaction.
 *
 * @return The async package loader.
 */
IAsyncPackageLoader* MakeTransactionallySafeAsyncPackageLoader(IAsyncPackageLoader* WrappedPackageLoader = nullptr);
