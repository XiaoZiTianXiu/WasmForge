// Copyright Epic Games, Inc. All Rights Reserved.
// Use of this file is governed by the Unreal Engine End User License Agreement in LICENSE.txt (https://www.unrealengine.com/eula), unless a custom license from Epic governs your use.

#include "GraphDsl/GraphDslSession.h"

#include "Misc/SecureHash.h"

namespace UE::GraphDsl
{
	namespace
	{
		/** Number of leading hex characters of the SHA1 kept as the revision token. Ten characters
		 * (40 bits) is plenty to distinguish successive reads of one asset while staying short in the
		 * model's context. */
		constexpr int32 RevisionTokenLength = 10;
	}

	FString FGraphDslSessionManager::ComputeRevisionToken(const FString& Text)
	{
		FTCHARToUTF8 Utf8(*Text);

		FSHA1 Sha;
		Sha.Update(reinterpret_cast<const uint8*>(Utf8.Get()), Utf8.Length());
		const FSHAHash Hash = Sha.Finalize();

		const FString Full = Hash.ToString();
		return Full.Left(RevisionTokenLength).ToLower();
	}

	// A control character cannot appear in an asset path or a domain name, so a key is unambiguous.
	// It is not NUL, because FString ignores a NUL character when it appends.
	static constexpr TCHAR KeySeparator = TEXT('\x1F');

	FString FGraphDslSessionManager::MakeKey(const FString& AssetPath, const FString& Scope, FName DomainName)
	{
		// The asset path leads so that InvalidateAsset finds every domain and scope.
		return AssetPath + KeySeparator + DomainName.ToString() + KeySeparator + Scope;
	}

	void FGraphDslSessionManager::Record(FGraphDslSession Session)
	{
		FString Key = MakeKey(Session.AssetPath, Session.Scope, Session.DomainName);
		Sessions.Add(MoveTemp(Key), MoveTemp(Session));
	}

	void FGraphDslSessionManager::Remove(const FString& AssetPath, const FString& Scope, FName DomainName)
	{
		Sessions.Remove(MakeKey(AssetPath, Scope, DomainName));
	}

	const FGraphDslSession* FGraphDslSessionManager::Find(const FString& AssetPath, const FString& Scope, FName DomainName) const
	{
		return Sessions.Find(MakeKey(AssetPath, Scope, DomainName));
	}

	void FGraphDslSessionManager::InvalidateAsset(const FString& AssetPath)
	{
		const FString Prefix = AssetPath + KeySeparator;
		for (auto It = Sessions.CreateIterator(); It; ++It)
		{
			if (It.Key().StartsWith(Prefix, ESearchCase::CaseSensitive))
			{
				It.RemoveCurrent();
			}
		}
	}

	void FGraphDslSessionManager::Reset()
	{
		Sessions.Reset();
	}
}
