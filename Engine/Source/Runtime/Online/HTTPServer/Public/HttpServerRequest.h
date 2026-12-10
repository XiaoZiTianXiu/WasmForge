// Copyright Epic Games, Inc. All Rights Reserved.
// Use of this file is governed by the Unreal Engine End User License Agreement in LICENSE.txt (https://www.unrealengine.com/eula), unless a custom license from Epic governs your use.
#pragma once

#include "CoreMinimal.h"
#include "HttpPath.h"
#include "HttpServerHttpVersion.h"
#include "Misc/Optional.h"
#include "Templates/SharedPointer.h"

class FInternetAddr;

enum class EHttpServerRequestVerbs : uint16
{
	VERB_NONE   = 0,
	VERB_GET    = 1 << 0,
	VERB_POST   = 1 << 1,
	VERB_PUT    = 1 << 2,
	VERB_PATCH  = 1 << 3,
	VERB_DELETE = 1 << 4,
	VERB_OPTIONS = 1 << 5,
	VERB_HEAD    = 1 << 6,
	VERB_TRACE   = 1 << 7,
	VERB_CONNECT = 1 << 8,
};

ENUM_CLASS_FLAGS(EHttpServerRequestVerbs);

/** Empty by design: the owning connection releases the only strong reference on teardown, so lifetime is the whole signal. */
struct FHttpConnectionLiveness final
{
};

struct FHttpServerRequest
{
public:

	/** Constructor */
	FHttpServerRequest() { };

	/** The IP address of the peer that initiated the request. */
	TSharedPtr<FInternetAddr> PeerAddress;

	/** The full HTTP path as originally received */
	FHttpPath FullPath;

	/** The handler-route-relative HTTP path */
	FHttpPath RelativePath;

	/** The HTTP-compliant verb  */
	EHttpServerRequestVerbs Verb = EHttpServerRequestVerbs::VERB_NONE;

	/** The request HTTP protocol version */
	HttpVersion::EHttpServerHttpVersion HttpVersion = HttpVersion::EHttpServerHttpVersion::HTTP_VERSION_1_1;

	/** The HTTP headers */
	TMap<FString, TArray<FString>> Headers;

	/** The query parameters */
	TMap<FString, FString> QueryParams;

	/** The path parameters */
	TMap<FString, FString> PathParams;

	/** The raw body contents */
	TArray<uint8> Body;

	/** Optional distinguishes no connection (unset), a live token (set and valid), and teardown (set and expired). Copy at dispatch and use IsValid(); retaining a Pin() delays expiry. */
	TOptional<TWeakPtr<const FHttpConnectionLiveness>> ConnectionLiveness;
};

namespace HttpRequestHeaderUtils
{
	inline TArray<FString> ParseCommaSeparatedMembers(const FString& FieldLineValue)
	{
		TArray<FString> Members;
		FieldLineValue.ParseIntoArray(Members, TEXT(","), true);
		for (FString& Member : Members)
		{
			int32 MemberStart = 0;
			int32 MemberEnd = Member.Len();
			while (MemberStart < MemberEnd && (Member[MemberStart] == TEXT(' ') || Member[MemberStart] == TEXT('\t')))
			{
				++MemberStart;
			}
			while (MemberEnd > MemberStart && (Member[MemberEnd - 1] == TEXT(' ') || Member[MemberEnd - 1] == TEXT('\t')))
			{
				--MemberEnd;
			}
			Member = Member.Mid(MemberStart, MemberEnd - MemberStart);
		}
		return Members;
	}
}

