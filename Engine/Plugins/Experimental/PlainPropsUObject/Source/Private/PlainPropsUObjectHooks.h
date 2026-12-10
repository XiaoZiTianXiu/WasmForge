// Copyright Epic Games, Inc. All Rights Reserved.
// Use of this file is governed by the Unreal Engine End User License Agreement in LICENSE.txt (https://www.unrealengine.com/eula), unless a custom license from Epic governs your use.

#pragma once

#if __has_include("Serialization/SerializationHooksInternal.h")
#	include "Serialization/SerializationHooksInternal.h"
#	if defined(USE_SERIALIZE_HOOKS)
#		define PP_WITH_ENGINE_HOOKS 1
#	else
#		define PP_WITH_ENGINE_HOOKS 0
#	endif
#endif

#if !defined(PP_WITH_ENGINE_HOOKS)
#	define PP_WITH_ENGINE_HOOKS 0
#endif

#if PP_WITH_ENGINE_HOOKS

#include "PlainPropsLinker.h"
#include "PlainPropsUObjectLoadSave.h"
#include "PlainPropsUeCoreBindings.h"

#include <atomic>

class FArchive;
class UObject;

namespace PlainProps::UE
{

class FLoadingHooks
{
public:
	static inline std::atomic<uint32> PackageCount = 0;
	static inline std::atomic<uint32> ObjectCount = 0;

	struct FState;

							~FLoadingHooks() = default;
							FLoadingHooks(FLinkerLoad& Linker, FState&& State, int64 PacketPos=-1);
							FLoadingHooks(FArchive& Loader, FState&& State);
							FLoadingHooks(FUObjectPacket InPacket, FState&& State);
	bool					IsDone() const { return Num == ExpectNum; }
	bool					OnSerializeProperties(FArchive& Archive, UObject* Object);
	bool					OnSerializeObject(FArchive& Archive, UObject* Object);

	const FUObjectPacket&	GetPacket() const { return Packet; }

private:
	void					SerializeImpl(UObject* Object);
	FUObjectPacket			Packet;
	FLinkerPropertyBatch	Properties;
	FLinkerPropertyBindings	Customs;
	FBatchLoader			BatchLoader;
	uint32					ExpectNum = 0;
	uint32					Num = 0;

private:
							FLoadingHooks() = delete;
							FLoadingHooks(const FLoadingHooks&) = delete;
							FLoadingHooks(FLoadingHooks&&) = delete;
	FLoadingHooks&			operator = (const FLoadingHooks&) = delete;
	FLoadingHooks&			operator = (FLoadingHooks&&) = delete;
};

struct FLoadingHooks::FState
{
	FLinkerLoad&							LinkerLoad;
	TPair<FSensitiveName, FSensitiveName>	NameRemap;
	TArray<FText>							Texts;
};

} // namespace PlainProps::UE

#endif // PP_WITH_ENGINE_HOOKS
