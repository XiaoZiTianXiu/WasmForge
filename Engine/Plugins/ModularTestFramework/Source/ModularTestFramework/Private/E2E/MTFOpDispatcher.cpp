// Copyright Epic Games, Inc. All Rights Reserved.
// Use of this file is governed by the Unreal Engine End User License Agreement in LICENSE.txt (https://www.unrealengine.com/eula), unless a custom license from Epic governs your use.

#include "E2E/MTFOpDispatcher.h"

#include "E2E/MTFE2ELog.h"
#include "Hash/Fnv.h"
#include "Logging/LogMacros.h"

namespace UE::MTF
{
	uint64 HashOpName(FName Name)
	{
		// Lowercase so the value is invariant to FName display-case; UTF-8 so it is invariant to TCHAR width.
		const FString Lowered = Name.ToString().ToLower();
		const FTCHARToUTF8 Utf8(*Lowered);
		return UE::HashStringFNV1a64(FUtf8StringView(reinterpret_cast<const UTF8CHAR*>(Utf8.Get()), Utf8.Length()));
	}

	TMap<uint64, FOpHandler>& GetOpRegistry(EOpSide Side)
	{
		static TMap<uint64, FOpHandler> ServerRegistry;
		static TMap<uint64, FOpHandler> ClientRegistry;
		return Side == EOpSide::Server ? ServerRegistry : ClientRegistry;
	}

	void RegisterOp(EOpSide Side, uint64 Hash, FOpHandler Handler)
	{
		const TCHAR* SideLabel = Side == EOpSide::Server ? TEXT("server") : TEXT("client");
		UE_LOGF(LogMTFE2EProc, Verbose, "[MTFOpReg] %ls hash=%llu name='%ls'", SideLabel, Hash, *Handler.DebugName.ToString());

		checkf(Hash != 0, TEXT("MTF %s op '%s' hashed to the reserved 0 sentinel; rename the op (0 is the 'absent' value)."), SideLabel, *Handler.DebugName.ToString());

		TMap<uint64, FOpHandler>& Registry = GetOpRegistry(Side);
		const FOpHandler* Existing = Registry.Find(Hash);
		checkf(Existing == nullptr,
			TEXT("MTF %s op collision (hash %llu): incoming '%s' collides with existing '%s'. Rename one: two MTF_OP names collide within a module+file, or two token/handler ops share a name."),
			SideLabel, Hash, *Handler.DebugName.ToString(), Existing != nullptr ? *Existing->DebugName.ToString() : TEXT("<unknown>"));
		Registry.Add(Hash, MoveTemp(Handler));
	}
}
