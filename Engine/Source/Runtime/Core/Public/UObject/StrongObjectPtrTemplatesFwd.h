// Copyright Epic Games, Inc. All Rights Reserved.
// Use of this file is governed by the Unreal Engine End User License Agreement in LICENSE.txt (https://www.unrealengine.com/eula), unless a custom license from Epic governs your use.

#pragma once

class UObject;

namespace UEStrongObjectPtr_Private
{
	struct FInternalReferenceCollectorReferencerNameProvider;
}

/**
 * TStrongObjectPtr is a strong pointer to a UObject.
 * It can return nullptr if it has not been initialized or has been constructed from a weak ptr that is already garbage collected.
 * It prevents an object from being garbage collected.
 * It can't be directly used across a network.
 *
 * Most often it is used when you explicitly want to prevent something from being garbage collected.
 */
template <typename ObjectType, typename ReferencerNameProvider = UEStrongObjectPtr_Private::FInternalReferenceCollectorReferencerNameProvider>
class TStrongObjectPtr;
