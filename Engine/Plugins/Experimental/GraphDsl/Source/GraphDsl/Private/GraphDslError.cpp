// Copyright Epic Games, Inc. All Rights Reserved.
// Use of this file is governed by the Unreal Engine End User License Agreement in LICENSE.txt (https://www.unrealengine.com/eula), unless a custom license from Epic governs your use.

#include "GraphDsl/GraphDslError.h"

namespace UE::GraphDsl
{
	namespace
	{
		const TCHAR* KindLabel(EGraphDslErrorKind Kind)
		{
			switch (Kind)
			{
			case EGraphDslErrorKind::Parse:            return TEXT("Parse error");
			case EGraphDslErrorKind::UnknownHead:      return TEXT("Unknown form");
			case EGraphDslErrorKind::Schema:           return TEXT("Schema error");
			case EGraphDslErrorKind::UnresolvedTypes:  return TEXT("Unresolved node types");
			case EGraphDslErrorKind::StaleRevision:    return TEXT("Stale revision");
			case EGraphDslErrorKind::ApplyFailed:      return TEXT("Apply failed");
			case EGraphDslErrorKind::NoDomain:         return TEXT("No domain");
			case EGraphDslErrorKind::BadArgs:          return TEXT("Bad arguments");
			case EGraphDslErrorKind::Internal:         return TEXT("Internal error");
			}
			return TEXT("Error");
		}
	}

	FString FGraphDslError::FormatForModel() const
	{
		FString Out = KindLabel(Kind);
		Out += TEXT(":");

		for (const FGraphDslErrorItem& Item : Items)
		{
			Out += TEXT("\n  ");
			if (!Item.ErrorCode.IsNone())
			{
				Out += FString::Printf(TEXT("[%s] "), *Item.ErrorCode.ToString());
			}
			if (!Item.Context.IsEmpty())
			{
				Out += FString::Printf(TEXT("[%s"), *Item.Context);
				if (Item.Line > 0)
				{
					Out += FString::Printf(TEXT(" line %d"), Item.Line);
				}
				Out += TEXT("] ");
			}
			else if (Item.Line > 0)
			{
				Out += FString::Printf(TEXT("[line %d] "), Item.Line);
			}
			Out += Item.Message;
		}

		if (!SchemaText.IsEmpty())
		{
			Out += TEXT("\n\nSchema:\n");
			Out += SchemaText;
		}

		return Out;
	}

	FGraphDslError FGraphDslError::Make(FName ErrorCode, EGraphDslErrorKind Kind, const FString& Message, const FString& Context, int32 Line)
	{
		FGraphDslError Error;
		Error.Kind = Kind;
		Error.Items.Add(FGraphDslErrorItem{ ErrorCode, Message, Context, Line });
		return Error;
	}
}
