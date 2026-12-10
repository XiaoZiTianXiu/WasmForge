// Copyright Epic Games, Inc. All Rights Reserved.
// Use of this file is governed by the Unreal Engine End User License Agreement in LICENSE.txt (https://www.unrealengine.com/eula), unless a custom license from Epic governs your use.

#include "MuR/AnimClass.h"


namespace UE::Mutable::Private
{
	int32 FAnimClass::GetDataSize() const
	{
		return LinkedAnimClass.GetAllocatedSize();
	}


	TManagedPtr<FAnimClass> FAnimClass::Clone() const
	{
		TManagedPtr<FAnimClass> New = MakeManaged<FAnimClass>();

		New->PassthroughObject = PassthroughObject;
		New->LinkedAnimClass = LinkedAnimClass;

		return New;
	}
}
