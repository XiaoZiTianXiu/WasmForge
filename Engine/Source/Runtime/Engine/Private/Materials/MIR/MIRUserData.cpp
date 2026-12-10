// Copyright Epic Games, Inc. All Rights Reserved.
// Use of this file is governed by the Unreal Engine End User License Agreement in LICENSE.txt (https://www.unrealengine.com/eula), unless a custom license from Epic governs your use.

#include "Materials/MIR/MIRUserData.h"

#if WITH_EDITOR

namespace MIR {

struct FUserData::FOwnedNode
{
	FOwnedNode* Next;
	void* Data;
	void (*Destructor)(void*);
};

FUserData::FUserData(FMemStackBase& InAllocator)
: Allocator(InAllocator)
{
}

FUserData::~FUserData()
{
	Empty();
}

void FUserData::Empty()
{
	Data.Empty();

	// Owned instances are destructed in reverse insertion order. The backing memory is owned
	// by the FMemStackBase and freed when it is flushed, separately from this destructor.
	for (FOwnedNode* Node = OwnedHead; Node != nullptr; Node = Node->Next)
	{
		Node->Destructor(Node->Data);
	}
	OwnedHead = nullptr;
}

void FUserData::DeferDestruct(void* InData, void (*InDestructor)(void*))
{
	FOwnedNode* Node = (FOwnedNode*)Allocator.Alloc(sizeof(FOwnedNode), alignof(FOwnedNode));
	Node->Data = InData;
	Node->Destructor = InDestructor;
	Node->Next = OwnedHead;
	OwnedHead = Node;
}

} // namespace MIR

#endif // WITH_EDITOR
