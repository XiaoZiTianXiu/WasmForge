// Copyright Epic Games, Inc. All Rights Reserved.
// Use of this file is governed by the Unreal Engine End User License Agreement in LICENSE.txt (https://www.unrealengine.com/eula), unless a custom license from Epic governs your use.

#include "E2E/MTFObjectHandle.h"

#include "E2E/MTFHandleResolveCache.h"
#include "E2E/MTFNetIDDerive.h"
#include "Engine/World.h"
#include "GameFramework/Actor.h"
#include "UObject/UObjectHash.h"

namespace
{
	void DeriveSubComponentIdentity(UObject* Object, UE::Net::FNetIDVariant& OutParentNetID, FSoftClassPath& OutLeafClass)
	{
		// An actor is never a sub-component: its outer-chain identity is (level, class), so the class-match traversal would resolve any live actor of that class.
		if (Object == nullptr || Object->IsA<AActor>())
		{
			return;
		}

		OutLeafClass = FSoftClassPath(Object->GetClass());

		UObject* Walker = Object->GetOuter();
		while (Walker != nullptr)
		{
			const UE::Net::FNetIDVariant CandidateID = UE::MTF::Private::MakeNetIDFromUObject(Walker);
			if (CandidateID.IsValid())
			{
				OutParentNetID = CandidateID;
				return;
			}
			Walker = Walker->GetOuter();
		}
	}
}

bool FMTFObjectHandle::IsValid() const
{
	return bHasServerObject || ServerObject.IsValid() || NetID.IsValid() || !ServerObjectPath.IsNull();
}

FMTFObjectHandle FMTFObjectHandle::FromObject(UObject* Object, EMTFRoleMask InRoleMask)
{
	FMTFObjectHandle Out;
	Out.ServerObject = Object;
	Out.RoleMask = InRoleMask;
	Out.bHasServerObject = Object != nullptr;
	Out.NetID = UE::MTF::Private::EnsureNetIDFromUObject(Object);

	if (Object != nullptr)
	{
		Out.ServerObjectPath = FSoftObjectPath(Object);
	}

	if (Object != nullptr && !Out.NetID.IsValid())
	{
		DeriveSubComponentIdentity(Object, Out.ParentNetID, Out.SubComponentClassPath);
	}

	return Out;
}

FMTFObjectHandle FMTFObjectHandle::FromNetID(const UE::Net::FNetIDVariant& InNetID, EMTFRoleMask InResidence)
{
	FMTFObjectHandle Handle;
	Handle.NetID = InNetID;
	Handle.RoleMask = InResidence;
	return Handle;
}

void FMTFObjectHandle::Refresh(UWorld* TargetWorld)
{
	// Null world means no resolver context; leave NetID intact rather than silently zeroing it.
	if (TargetWorld == nullptr)
	{
		return;
	}

	UObject* Resolved = ResolveBase(TargetWorld);

	// A refused resolve (dead or mid-destroy object) is not evidence the identity is wrong, so keep the last known one instead of clearing it.
	if (Resolved == nullptr)
	{
		return;
	}

	NetID = UE::MTF::Private::MakeNetIDFromUObject(Resolved);

	ParentNetID = UE::Net::FNetIDVariant();
	SubComponentClassPath.Reset();

	if (!NetID.IsValid())
	{
		DeriveSubComponentIdentity(Resolved, ParentNetID, SubComponentClassPath);
	}
}

bool FMTFObjectHandle::Serialize(FArchive& Ar)
{
	// Late-bind: NetID may have been empty at FromObject() time if Iris hadn't registered yet.
	if (Ar.IsSaving() && !NetID.IsValid())
	{
		if (UObject* Server = ServerObject.Get())
		{
			NetID = UE::MTF::Private::MakeNetIDFromUObject(Server);
		}
	}

	// Same late-bind for sub-component identity: parent's Iris registration may have happened after FromObject().
	if (Ar.IsSaving() && !NetID.IsValid() && !ParentNetID.IsValid())
	{
		if (UObject* Server = ServerObject.Get())
		{
			DeriveSubComponentIdentity(Server, ParentNetID, SubComponentClassPath);
		}
	}

	if (Ar.IsLoading() || Ar.IsSaving())
	{
		UScriptStruct* Struct = FMTFObjectHandle::StaticStruct();
		Struct->SerializeTaggedProperties(Ar, reinterpret_cast<uint8*>(this), Struct, nullptr);
	}
	Ar << NetID;
	Ar << ParentNetID;
	return !Ar.IsError();
}

bool FMTFObjectHandle::operator==(const FMTFObjectHandle& Other) const
{
	if (NetID.IsValid() && Other.NetID.IsValid())
	{
		return NetID == Other.NetID;
	}

	if (ParentNetID.IsValid() && Other.ParentNetID.IsValid() && SubComponentClassPath.IsValid() && Other.SubComponentClassPath.IsValid())
	{
		return ParentNetID == Other.ParentNetID && SubComponentClassPath == Other.SubComponentClassPath;
	}

	if (!ServerObjectPath.IsNull() && !Other.ServerObjectPath.IsNull())
	{
		return ServerObjectPath == Other.ServerObjectPath;
	}

	return false;
}

bool FMTFObjectHandle::operator!=(const FMTFObjectHandle& Other) const
{
	return !(*this == Other);
}

UObject* FMTFObjectHandle::ResolveBase(UWorld* TargetWorld) const
{
	if (TargetWorld == nullptr)
	{
		return nullptr;
	}

	if (UObject* Server = ServerObject.Get())
	{
		if (Server->GetWorld() == TargetWorld && UE::MTF::Private::IsLiveForHandleResolve(Server))
		{
			UE::MTF::Private::FMTFHandleResolveCache::Get().Cache(ServerObjectPath, Server);
			return Server;
		}
	}

	UE::Net::FNetIDVariant EffectiveNetID = NetID;
	if (!EffectiveNetID.IsValid())
	{
		if (UObject* ServerPtr = ServerObject.Get())
		{
			EffectiveNetID = UE::MTF::Private::MakeNetIDFromUObject(ServerPtr);
		}
	}

	if (EffectiveNetID.IsValid())
	{
		if (UObject* Resolved = UE::MTF::Private::ResolveUObjectFromNetIDInWorld(EffectiveNetID, TargetWorld))
		{
			UE::MTF::Private::FMTFHandleResolveCache::Get().Cache(ServerObjectPath, Resolved);
			return Resolved;
		}
	}

	// Fallback for when net identity does not resolve: returns a live object by original path even when the path itself no longer resolves (reparent).
	// Must stay below the net-identity attempt - a detached client mirror stays live until GC, so a cached entry outlives its replication.
	if (UObject* Cached = UE::MTF::Private::FMTFHandleResolveCache::Get().Lookup(ServerObjectPath, TargetWorld))
	{
		if (UE::MTF::Private::IsLiveForHandleResolve(Cached))
		{
			return Cached;
		}
	}

	if (!ServerObjectPath.IsNull())
	{
		if (UObject* Obj = ServerObjectPath.ResolveObject(); UE::MTF::Private::IsLiveForHandleResolve(Obj))
		{
			// Subobjects/components/subsystems legitimately return null from GetWorld().
			UWorld* ObjWorld = Obj->GetWorld();
			if (ObjWorld == TargetWorld || ObjWorld == nullptr)
			{
				UE::MTF::Private::FMTFHandleResolveCache::Get().Cache(ServerObjectPath, Obj);
				return Obj;
			}
		}
	}

	// Sub-component traversal: replicated subobjects without their own net handle don't carry their own NetRefHandle. Resolve the parent by NetID, then find the one direct child matching the recorded leaf class. Callers enforce at most one sub-component of a given class per parent, so (parent, class) is unique.
	UE::Net::FNetIDVariant EffectiveParentID = ParentNetID;
	if (!EffectiveParentID.IsValid())
	{
		if (UObject* ServerPtr = ServerObject.Get())
		{
			if (UObject* OuterPtr = ServerPtr->GetOuter())
			{
				EffectiveParentID = UE::MTF::Private::MakeNetIDFromUObject(OuterPtr);
			}
		}
	}

	if (EffectiveParentID.IsValid() && SubComponentClassPath.IsValid())
	{
		if (UObject* ParentObj = UE::MTF::Private::ResolveUObjectFromNetIDInWorld(EffectiveParentID, TargetWorld))
		{
			UClass* LeafClass = SubComponentClassPath.ResolveClass();
			if (LeafClass == nullptr)
			{
				LeafClass = SubComponentClassPath.TryLoadClass<UObject>();
			}

			if (LeafClass != nullptr)
			{
				UObject* Found = nullptr;
				ForEachObjectWithOuter(ParentObj, [&Found, LeafClass](UObject* Candidate)
				{
					if (Found == nullptr && UE::MTF::Private::IsLiveForHandleResolve(Candidate) && Candidate->IsA(LeafClass))
					{
						Found = Candidate;
					}
				}, EGetObjectsFlags::None);

				if (Found != nullptr)
				{
					UE::MTF::Private::FMTFHandleResolveCache::Get().Cache(ServerObjectPath, Found);
					return Found;
				}
			}
		}
	}

	return nullptr;
}

UObject* FMTFObjectHandle::ResolveByNetIdentity(UWorld* TargetWorld) const
{
	if (TargetWorld == nullptr)
	{
		return nullptr;
	}

	if (NetID.IsValid())
	{
		return UE::MTF::Private::ResolveUObjectFromNetIDInWorld(NetID, TargetWorld);
	}

	if (!ParentNetID.IsValid() || !SubComponentClassPath.IsValid())
	{
		return nullptr;
	}

	UObject* ParentObj = UE::MTF::Private::ResolveUObjectFromNetIDInWorld(ParentNetID, TargetWorld);
	if (ParentObj == nullptr)
	{
		return nullptr;
	}

	UClass* LeafClass = SubComponentClassPath.ResolveClass();
	if (LeafClass == nullptr)
	{
		LeafClass = SubComponentClassPath.TryLoadClass<UObject>();
	}

	if (LeafClass == nullptr)
	{
		return nullptr;
	}

	UObject* Found = nullptr;
	ForEachObjectWithOuter(ParentObj, [&Found, LeafClass](UObject* Candidate)
	{
		if (Found == nullptr && UE::MTF::Private::IsLiveForHandleResolve(Candidate) && Candidate->IsA(LeafClass))
		{
			Found = Candidate;
		}
	}, EGetObjectsFlags::None);

	return Found;
}
