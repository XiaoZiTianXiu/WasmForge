// Copyright Epic Games, Inc. All Rights Reserved.
// Use of this file is governed by the Unreal Engine End User License Agreement in LICENSE.txt (https://www.unrealengine.com/eula), unless a custom license from Epic governs your use.

#pragma once

#include "UObject/SoftObjectPath.h"
#include "UObject/SoftObjectPtr.h"

namespace UE::ConcertSharedSlate
{
	/** Instanced for each object row in stream viewer / editor UI.*/
	class FReplicatedObjectData
	{
	public:

		FReplicatedObjectData(FSoftObjectPath ObjectPath)
			: ObjectPtr(MoveTemp(ObjectPath))
		{}
		FReplicatedObjectData(TSoftObjectPtr<> Object)
			: ObjectPtr(MoveTemp(Object))
		{}
		
		const FSoftObjectPath& GetObjectPath() const { return ObjectPtr.GetUniqueID(); }
		const TSoftObjectPtr<>& GetObjectPtr() const { return ObjectPtr; }

	private:

		/**
		 * The replicated object.
		 *
		 * On the servers, this will usually not resolve to anything.
		 * This was promoted to be TSoftObjectPtr so that any UI that resolves this object path automatically caches it.
		 * In certain operations this can improve performance: e.g. when fully rebuilding the property tree, this saved 35% performance.
		 */
		TSoftObjectPtr<> ObjectPtr;
	};
}