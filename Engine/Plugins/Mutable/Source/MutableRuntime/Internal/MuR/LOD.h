// Copyright Epic Games, Inc. All Rights Reserved.
// Use of this file is governed by the Unreal Engine End User License Agreement in LICENSE.txt (https://www.unrealengine.com/eula), unless a custom license from Epic governs your use.

#pragma once

#include "RefCounted.h"
#include "ManagedPointer.h"


namespace UE::Mutable::Private
{
	class FMesh;

	class FLOD : public FResource
	{
	public:
		// FResource interface
		virtual int32 GetDataSize() const override { return 0; }; 
		
		TManagedPtr<FLOD> Clone() const
		{
			TManagedPtr<FLOD> New = MakeManaged<FLOD>();
			New->Meshes = Meshes;

			return New;
		}

		TArray<TManagedPtr<const FMesh>> Meshes;
	};
}

