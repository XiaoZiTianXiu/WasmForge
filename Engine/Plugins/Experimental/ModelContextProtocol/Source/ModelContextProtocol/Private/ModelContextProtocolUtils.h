// Copyright Epic Games, Inc. All Rights Reserved.
// Use of this file is governed by the Unreal Engine End User License Agreement in LICENSE.txt (https://www.unrealengine.com/eula), unless a custom license from Epic governs your use.

#pragma once

#include "ModelContextProtocolVersion.h"
#include "HttpResultCallback.h"
#include "HttpServerResponse.h"

#include "Containers/Array.h"
#include "Containers/Set.h"
#include "Dom/JsonObject.h"
#include "Dom/JsonValue.h"
#include "Containers/StringConv.h"
#include "Containers/StringView.h"
#include "Containers/UnrealString.h"
#include "Math/UnrealMathUtility.h"
#include "Misc/Char.h"
#include "Misc/Paths.h"
#include "Misc/Optional.h"

struct FHttpServerRequest;

namespace UE::ModelContextProtocol
{
	enum class EJsonValidationResult : uint8;
	namespace Private
	{
		// Duplicated method strings can make request selection disagree with dispatch.
		namespace Methods
		{
			static constexpr const TCHAR* ServerDiscover = TEXT("server/discover");
			static constexpr const TCHAR* SubscriptionsListen = TEXT("subscriptions/listen");
			static constexpr const TCHAR* TasksGet = TEXT("tasks/get");
			static constexpr const TCHAR* TasksUpdate = TEXT("tasks/update");
			static constexpr const TCHAR* TasksCancel = TEXT("tasks/cancel");
			static constexpr const TCHAR* Ping = TEXT("ping");
			static constexpr const TCHAR* Initialize = TEXT("initialize");
			static constexpr const TCHAR* NotificationsInitialized = TEXT("notifications/initialized");
			static constexpr const TCHAR* NotificationsCancelled = TEXT("notifications/cancelled");
			static constexpr const TCHAR* ToolsList = TEXT("tools/list");
			static constexpr const TCHAR* ToolsCall = TEXT("tools/call");
			static constexpr const TCHAR* ResourcesList = TEXT("resources/list");
			static constexpr const TCHAR* ResourcesRead = TEXT("resources/read");
		}


		static constexpr const TCHAR* McpSessionIdHeader = TEXT("Mcp-Session-Id");
		static constexpr const TCHAR* McpProtocolVersionHeader = TEXT("Mcp-Protocol-Version");
		static constexpr const TCHAR* McpMethodHeader = TEXT("Mcp-Method");
		static constexpr const TCHAR* McpNameHeader = TEXT("Mcp-Name");
		static constexpr const TCHAR* ProtocolVersionMetadata = TEXT("io.modelcontextprotocol/protocolVersion");
		static constexpr const TCHAR* ClientCapabilitiesMetadata = TEXT("io.modelcontextprotocol/clientCapabilities");
		static constexpr const TCHAR* ClientInfoMetadata = TEXT("io.modelcontextprotocol/clientInfo");
		static constexpr const TCHAR* LogLevelMetadata = TEXT("io.modelcontextprotocol/logLevel");

		static constexpr const TCHAR* OriginHeader = TEXT("Origin");
		static constexpr const TCHAR* VaryHeader = TEXT("Vary");
		static constexpr const TCHAR* AccessControlAllowOriginHeader = TEXT("Access-Control-Allow-Origin");
		static constexpr const TCHAR* AccessControlAllowMethodsHeader = TEXT("Access-Control-Allow-Methods");
		static constexpr const TCHAR* AccessControlAllowHeadersHeader = TEXT("Access-Control-Allow-Headers");
		static constexpr const TCHAR* AccessControlExposeHeadersHeader = TEXT("Access-Control-Expose-Headers");
		static constexpr const TCHAR* AccessControlMaxAgeHeader = TEXT("Access-Control-Max-Age");
		static constexpr const TCHAR* AccessControlRequestMethodHeader = TEXT("Access-Control-Request-Method");
		static constexpr const TCHAR* AccessControlRequestHeadersHeader = TEXT("Access-Control-Request-Headers");
		static constexpr const TCHAR* AllowHeader = TEXT("Allow");

		// Browsers must be able to receive a GET rejection rather than an opaque CORS failure.
		static constexpr const TCHAR* CorsPermittedMethods = TEXT("POST, GET, DELETE, OPTIONS");

		// Allow lists supported methods, not every method permitted by CORS.
		static constexpr const TCHAR* ServedMethods = TEXT("POST, DELETE, OPTIONS");

		/** Kept short because a browser caches the whole allow-decision for this long, so a longer window strands a user who has just corrected an AdditionalAllowedOrigins entry. */
		static constexpr const TCHAR* PreflightMaxAgeSeconds = TEXT("60");

		enum class EJsonRpcErrorCode : int32
		{
			/**
			 * Invalid JSON was received by the server.
			 * An error occurred on the server while parsing the JSON text.
			 */
			ParseError = -32700,

			/** The JSON sent is not a valid Request object. */
			InvalidRequest = -32600,

			/** The method does not exist / is not available. */
			MethodNotFound = -32601,

			/** Invalid method parameter(s). */
			InvalidParams = -32602,

			/** Internal JSON-RPC error. */
			InternalError = -32603,

			/** Resource not found (MCP-specific). */
			ResourceNotFound = -32002,
			HeaderMismatch = -32020,
			UnsupportedProtocolVersion = -32022
		};

		struct FPaginationResult
		{
			TArray<TSharedPtr<FJsonValue>> Items;
			TOptional<FString> NextCursor;
		};

		struct FJsonStringBudget
		{
			uint64 MaximumAllocationBytes;
			uint64 RemainingCharacters;
			bool bExceeded = false;

			bool CheckAllocation(uint64 AllocationBytes)
			{
				if (AllocationBytes > MaximumAllocationBytes) { bExceeded = true; }
				return !bExceeded;
			}

			bool Charge(int32 Characters)
			{
				if (static_cast<uint64>(Characters) > RemainingCharacters)
				{
					bExceeded = true;
					return false;
				}
				RemainingCharacters -= Characters;
				return true;
			}
		};

		bool GetProtocolVersionFromRequestHeaders(const FHttpServerRequest& Request, FString& OutProtocolVersion);
		void AddVaryOriginHeader(FHttpServerResponse& Response);
		void AddCorsHeaders(FHttpServerResponse& Response, const FString& AllowedOrigin);
		TUniquePtr<FHttpServerResponse> CreatePreflightResponse(const FHttpServerRequest& Request);
		TUniquePtr<FHttpServerResponse> CreateOptionsProbeResponse();
		EJsonValidationResult ParseJsonRequestBody(const TArray<uint8>& InRequestBody, TSharedPtr<FJsonObject>& OutBodyObject);
		TUniquePtr<FHttpServerResponse> CreateJsonRpcErrorResponse(const TSharedPtr<FJsonValue>& RequestId, int32 ErrorCode, const FString& ErrorMessage, EHttpServerResponseCodes ResponseCode = EHttpServerResponseCodes::BadRequest, const TSharedPtr<FJsonObject>& ErrorData = nullptr);
		TSharedPtr<FJsonValue> AddProtocolFieldsToResult(const TSharedPtr<FJsonValue>& Result, EProtocolVersion Version, const FString& Method, FJsonStringBudget* TaskStringBudget = nullptr);
		bool HasClientTaskCapability(const TSharedPtr<FJsonObject>& Params);
		TUniquePtr<FHttpServerResponse> CreateMissingTaskCapabilityResponse(const TSharedPtr<FJsonValue>& RequestId);
		TUniquePtr<FHttpServerResponse> CreateJsonRpcTaskResultResponse(const TSharedPtr<FJsonValue>& RequestId, const TSharedRef<FJsonObject>& Task);
		TUniquePtr<FHttpServerResponse> CreateJsonRpcResultResponse(const TSharedPtr<FJsonValue>& RequestId, const TSharedPtr<FJsonValue>& Result, EProtocolVersion Version, const FString& Method, const FString* SessionId);
		bool UsesRequestMetadata(const FHttpServerRequest& Request, const FString& Method, const TSharedPtr<FJsonObject>& Metadata);
		TSharedPtr<FJsonValue> GetUnknownRequestIdForError(const FHttpServerRequest& Request, const TSharedPtr<FJsonObject>& RequestBodyObject);
		bool DoesHeaderMatch(const FHttpServerRequest& Request, const TCHAR* HeaderName, const FString& BodyValue);
		bool DoParameterHeadersMatch(const FHttpServerRequest& Request, const TSharedPtr<FJsonObject>& InputSchema, const TSharedPtr<FJsonObject>& Arguments);
		bool GetSessionIdFromRequestHeaders(const FHttpServerRequest& Request, FString& OutSessionId);
		FUtf8String FormatSSEMessage(const FUtf8String& Message);
		bool AcceptsEventStream(const FHttpServerRequest& Request);
		FHttpResultCallback CreateEventStreamWriter(const TSharedRef<TQueue<TArray<uint8>, EQueueMode::Spsc>>& StreamingBodyQueue, const TSharedRef<TAtomic<bool>>& StreamingBodyComplete);
		TUniquePtr<FHttpServerResponse> CreateJsonRpcNoContentResponse();
		TUniquePtr<FHttpServerResponse> CreateEmptySSETerminator();
		TUniquePtr<FHttpServerResponse> CreateJsonRpcErrorSSEFrame(const TSharedPtr<FJsonValue>& RequestId, int32 ErrorCode, const FString& ErrorMessage);
		TUniquePtr<FHttpServerResponse> CreateJsonRpcProgressResponse(const TSharedRef<FJsonValue>& ProgressToken, int32 Progress);
		TUniquePtr<FHttpServerResponse> CreateJsonRpcNotificationResponse(const FString& Method);
		bool ApplyPagination(const TArray<TSharedPtr<FJsonValue>>& AllItems, const TSharedPtr<FJsonObject>& Params, FPaginationResult& OutResult, FString& OutError);

		bool IsHttpFieldNameToken(const FString& Value);
		FStringView TrimHttpOptionalWhitespace(FStringView Value);
		bool IsObjectMetadataValid(const FJsonObject& Object, EProtocolVersion Version);
		bool AreToolSchemaFieldsValid(const FJsonObject& Schema, EProtocolVersion Version);
		bool AreToolAnnotationsValid(const FJsonObject& Tool, EProtocolVersion Version);
		bool IsUriValid(FStringView Uri);
		bool IsResourceDescriptorValid(const FJsonObject& Resource, EProtocolVersion Version);
		bool AreResultFieldsValid(const FJsonObject& Result, EProtocolVersion Version, const FString& Method);
		bool IsParameterHeaderSchemaValid(const TSharedPtr<FJsonObject>& InputSchema);
		bool AreClientCapabilitiesValid(const FJsonObject& Capabilities, EProtocolVersion Version);
		bool IsClientInfoValid(const FJsonObject& ClientInfo, EProtocolVersion Version);

		template<typename CharacterType>
		inline bool IsValidJsonCodeUnitSequence(TStringView<CharacterType> Input)
		{
			if constexpr (sizeof(CharacterType) == 4)
			{
				for (const CharacterType CodeUnit : Input)
				{
					const uint32 Character = static_cast<uint32>(CodeUnit);
					if (Character > 0x10FFFF || StringConv::IsHighSurrogate(Character) || StringConv::IsLowSurrogate(Character))
					{
						return false;
					}
				}
				return true;
			}
			else
			{
				static_assert(sizeof(CharacterType) == 2);
				for (int32 Index = 0; Index < Input.Len(); ++Index)
				{
					const uint32 Character = static_cast<uint32>(Input[Index]);
					if (StringConv::IsHighSurrogate(Character))
					{
						if (++Index >= Input.Len() || !StringConv::IsLowSurrogate(static_cast<uint32>(Input[Index])))
						{
							return false;
						}
					}
					else if (StringConv::IsLowSurrogate(Character))
					{
						return false;
					}
				}
				return true;
			}
		}
	}

	inline bool IsValidJsonEncoding(FStringView Input)
	{
		return Private::IsValidJsonCodeUnitSequence(Input);
	}

	inline bool IsValidJsonEncoding(FUtf8StringView Input)
	{
		int32 RemainingContinuationBytes = 0;
		uint8 MinimumContinuationByte = 0x80;
		uint8 MaximumContinuationByte = 0xBF;
		for (const UTF8CHAR CodeUnit : Input)
		{
			const uint8 Byte = static_cast<uint8>(CodeUnit);
			if (RemainingContinuationBytes > 0)
			{
				if (Byte < MinimumContinuationByte || Byte > MaximumContinuationByte)
				{
					return false;
				}
				--RemainingContinuationBytes;
				MinimumContinuationByte = 0x80;
				MaximumContinuationByte = 0xBF;
				continue;
			}
			if (Byte <= 0x7F)
			{
				continue;
			}
			if (Byte >= 0xC2 && Byte <= 0xDF)
			{
				RemainingContinuationBytes = 1;
			}
			else if (Byte >= 0xE0 && Byte <= 0xEF)
			{
				RemainingContinuationBytes = 2;
				MinimumContinuationByte = Byte == 0xE0 ? 0xA0 : 0x80;
				MaximumContinuationByte = Byte == 0xED ? 0x9F : 0xBF;
			}
			else if (Byte >= 0xF0 && Byte <= 0xF4)
			{
				RemainingContinuationBytes = 3;
				MinimumContinuationByte = Byte == 0xF0 ? 0x90 : 0x80;
				MaximumContinuationByte = Byte == 0xF4 ? 0x8F : 0xBF;
			}
			else
			{
				return false;
			}
		}
		return RemainingContinuationBytes == 0;
	}

	// Recursive child destruction needs stack reserve for the two response envelopes above structured results.
	inline constexpr int32 MaximumJsonContainerDepth = 128;
	inline constexpr int32 MaximumJsonValueCount = 1048576;

	enum class EJsonValidationResult : uint8
	{
		Valid,
		InvalidSyntax,
		DepthLimitExceeded
	};

	// A depth rejection stops before the remaining syntax is checked.
	template<typename CharacterType>
	inline EJsonValidationResult ValidateJsonSyntax(TStringView<CharacterType> Input, TOptional<int32> MaximumContainerDepth = {})
	{
		if (!IsValidJsonEncoding(Input))
		{
			return EJsonValidationResult::InvalidSyntax;
		}

		enum class EJsonSyntaxTask : uint8
		{
			End,
			Value,
			ArrayFirstValueOrEnd,
			ArrayCommaOrEnd,
			ObjectFirstKeyOrEnd,
			ObjectKey,
			ObjectColon,
			ObjectCommaOrEnd
		};

		int32 Position = 0;
		int32 ContainerDepth = 0;
		TArray<EJsonSyntaxTask, TInlineAllocator<32>> Tasks = {EJsonSyntaxTask::End, EJsonSyntaxTask::Value};
		auto IsCharacter = [](CharacterType Character, ANSICHAR Expected) { return Character == static_cast<CharacterType>(Expected); };
		auto IsDigit = [](CharacterType Character) { return Character >= static_cast<CharacterType>('0') && Character <= static_cast<CharacterType>('9'); };
		auto IsHexDigit = [&IsDigit](CharacterType Character) { return IsDigit(Character) || (Character >= static_cast<CharacterType>('a') && Character <= static_cast<CharacterType>('f')) || (Character >= static_cast<CharacterType>('A') && Character <= static_cast<CharacterType>('F')); };
		auto SkipWhitespace = [&Input, &Position, &IsCharacter]()
		{
			while (Position < Input.Len() && (IsCharacter(Input[Position], ' ') || IsCharacter(Input[Position], '\t') || IsCharacter(Input[Position], '\n') || IsCharacter(Input[Position], '\r')))
			{
				++Position;
			}
		};
		auto HexDigitValue = [&IsDigit](CharacterType Character)
		{
			return IsDigit(Character) ? uint32(Character - static_cast<CharacterType>('0')) : uint32(Character >= static_cast<CharacterType>('a') ? Character - static_cast<CharacterType>('a') : Character - static_cast<CharacterType>('A')) + 10;
		};
		auto ParseString = [&Input, &Position, &IsCharacter, &IsHexDigit, &HexDigitValue]()
		{
			if (Position >= Input.Len() || !IsCharacter(Input[Position], '"'))
			{
				return false;
			}
			++Position;
			while (Position < Input.Len())
			{
				const CharacterType Character = Input[Position++];
				if (IsCharacter(Character, '"'))
				{
					return true;
				}
				if (static_cast<uint32>(Character) < 0x20)
				{
					return false;
				}
				if (!IsCharacter(Character, '\\'))
				{
					continue;
				}
				if (Position >= Input.Len())
				{
					return false;
				}
				const CharacterType Escape = Input[Position++];
				if (IsCharacter(Escape, 'u'))
				{
					uint32 CodeUnit = 0;
					for (int32 Index = 0; Index < 4; ++Index)
					{
						if (Position >= Input.Len() || !IsHexDigit(Input[Position]))
						{
							return false;
						}
						CodeUnit = (CodeUnit << 4) | HexDigitValue(Input[Position++]);
					}
					if (CodeUnit >= 0xD800 && CodeUnit <= 0xDBFF)
					{
						if (Position + 6 > Input.Len() || !IsCharacter(Input[Position++], '\\') || !IsCharacter(Input[Position++], 'u'))
						{
							return false;
						}
						uint32 LowSurrogate = 0;
						for (int32 Index = 0; Index < 4; ++Index)
						{
							if (!IsHexDigit(Input[Position]))
							{
								return false;
							}
							LowSurrogate = (LowSurrogate << 4) | HexDigitValue(Input[Position++]);
						}
						if (LowSurrogate < 0xDC00 || LowSurrogate > 0xDFFF)
						{
							return false;
						}
					}
					else if (CodeUnit >= 0xDC00 && CodeUnit <= 0xDFFF)
					{
						return false;
					}
				}
				else if (!IsCharacter(Escape, '"') && !IsCharacter(Escape, '\\') && !IsCharacter(Escape, '/') && !IsCharacter(Escape, 'b') && !IsCharacter(Escape, 'f') && !IsCharacter(Escape, 'n') && !IsCharacter(Escape, 'r') && !IsCharacter(Escape, 't'))
				{
					return false;
				}
			}
			return false;
		};
		auto ParseLiteral = [&Input, &Position, &IsCharacter](const ANSICHAR* Literal)
		{
			for (int32 Index = 0; Literal[Index] != '\0'; ++Index)
			{
				if (Position >= Input.Len() || !IsCharacter(Input[Position++], Literal[Index]))
				{
					return false;
				}
			}
			return true;
		};
		auto ParseNumber = [&Input, &Position, &IsCharacter, &IsDigit]()
		{
			if (Position < Input.Len() && IsCharacter(Input[Position], '-'))
			{
				++Position;
			}
			if (Position >= Input.Len())
			{
				return false;
			}
			if (IsCharacter(Input[Position], '0'))
			{
				++Position;
				if (Position < Input.Len() && IsDigit(Input[Position]))
				{
					return false;
				}
			}
			else
			{
				if (!IsDigit(Input[Position]) || IsCharacter(Input[Position], '0'))
				{
					return false;
				}
				while (Position < Input.Len() && IsDigit(Input[Position]))
				{
					++Position;
				}
			}
			if (Position < Input.Len() && IsCharacter(Input[Position], '.'))
			{
				++Position;
				if (Position >= Input.Len() || !IsDigit(Input[Position]))
				{
					return false;
				}
				while (Position < Input.Len() && IsDigit(Input[Position]))
				{
					++Position;
				}
			}
			if (Position < Input.Len() && (IsCharacter(Input[Position], 'e') || IsCharacter(Input[Position], 'E')))
			{
				++Position;
				if (Position < Input.Len() && (IsCharacter(Input[Position], '+') || IsCharacter(Input[Position], '-')))
				{
					++Position;
				}
				if (Position >= Input.Len() || !IsDigit(Input[Position]))
				{
					return false;
				}
				while (Position < Input.Len() && IsDigit(Input[Position]))
				{
					++Position;
				}
			}
			return true;
		};
		auto ParseObjectKey = [&Tasks, &SkipWhitespace, &ParseString]()
		{
			SkipWhitespace();
			if (!ParseString())
			{
				return false;
			}
			Tasks.Add(EJsonSyntaxTask::ObjectCommaOrEnd);
			Tasks.Add(EJsonSyntaxTask::Value);
			Tasks.Add(EJsonSyntaxTask::ObjectColon);
			return true;
		};

		while (!Tasks.IsEmpty())
		{
			const EJsonSyntaxTask Task = Tasks.Pop(EAllowShrinking::No);
			SkipWhitespace();
			switch (Task)
			{
				case EJsonSyntaxTask::End:
					if (Position != Input.Len())
					{
						return EJsonValidationResult::InvalidSyntax;
					}
					break;
				case EJsonSyntaxTask::Value:
					if (Position >= Input.Len())
					{
						return EJsonValidationResult::InvalidSyntax;
					}
					if (IsCharacter(Input[Position], '{'))
					{
						if (MaximumContainerDepth.IsSet() && ContainerDepth >= MaximumContainerDepth.GetValue())
						{
							return EJsonValidationResult::DepthLimitExceeded;
						}
						++ContainerDepth;
						++Position;
						Tasks.Add(EJsonSyntaxTask::ObjectFirstKeyOrEnd);
					}
					else if (IsCharacter(Input[Position], '['))
					{
						if (MaximumContainerDepth.IsSet() && ContainerDepth >= MaximumContainerDepth.GetValue())
						{
							return EJsonValidationResult::DepthLimitExceeded;
						}
						++ContainerDepth;
						++Position;
						Tasks.Add(EJsonSyntaxTask::ArrayFirstValueOrEnd);
					}
					else if (IsCharacter(Input[Position], '"'))
					{
						if (!ParseString())
						{
							return EJsonValidationResult::InvalidSyntax;
						}
					}
					else if (IsCharacter(Input[Position], 't'))
					{
						if (!ParseLiteral("true"))
						{
							return EJsonValidationResult::InvalidSyntax;
						}
					}
					else if (IsCharacter(Input[Position], 'f'))
					{
						if (!ParseLiteral("false"))
						{
							return EJsonValidationResult::InvalidSyntax;
						}
					}
					else if (IsCharacter(Input[Position], 'n'))
					{
						if (!ParseLiteral("null"))
						{
							return EJsonValidationResult::InvalidSyntax;
						}
					}
					else if (!ParseNumber())
					{
						return EJsonValidationResult::InvalidSyntax;
					}
					break;
				case EJsonSyntaxTask::ArrayFirstValueOrEnd:
					if (Position < Input.Len() && IsCharacter(Input[Position], ']'))
					{
						++Position;
						--ContainerDepth;
					}
					else
					{
						Tasks.Add(EJsonSyntaxTask::ArrayCommaOrEnd);
						Tasks.Add(EJsonSyntaxTask::Value);
					}
					break;
				case EJsonSyntaxTask::ArrayCommaOrEnd:
					if (Position < Input.Len() && IsCharacter(Input[Position], ']'))
					{
						++Position;
						--ContainerDepth;
					}
					else if (Position < Input.Len() && IsCharacter(Input[Position], ','))
					{
						++Position;
						Tasks.Add(EJsonSyntaxTask::ArrayCommaOrEnd);
						Tasks.Add(EJsonSyntaxTask::Value);
					}
					else
					{
						return EJsonValidationResult::InvalidSyntax;
					}
					break;
				case EJsonSyntaxTask::ObjectFirstKeyOrEnd:
					if (Position < Input.Len() && IsCharacter(Input[Position], '}'))
					{
						++Position;
						--ContainerDepth;
					}
					else if (!ParseObjectKey())
					{
						return EJsonValidationResult::InvalidSyntax;
					}
					break;
				case EJsonSyntaxTask::ObjectKey:
					if (!ParseObjectKey())
					{
						return EJsonValidationResult::InvalidSyntax;
					}
					break;
				case EJsonSyntaxTask::ObjectColon:
					if (Position >= Input.Len() || !IsCharacter(Input[Position++], ':'))
					{
						return EJsonValidationResult::InvalidSyntax;
					}
					break;
				case EJsonSyntaxTask::ObjectCommaOrEnd:
					if (Position < Input.Len() && IsCharacter(Input[Position], '}'))
					{
						++Position;
						--ContainerDepth;
					}
					else if (Position < Input.Len() && IsCharacter(Input[Position], ','))
					{
						++Position;
						Tasks.Add(EJsonSyntaxTask::ObjectKey);
					}
					else
					{
						return EJsonValidationResult::InvalidSyntax;
					}
					break;
			}
		}
		return EJsonValidationResult::Valid;
	}

	template<typename CharacterType>
	inline bool IsValidJsonSyntax(TStringView<CharacterType> Input)
	{
		return ValidateJsonSyntax(Input) == EJsonValidationResult::Valid;
	}

	inline FString EscapeControlCharactersForLog(const FString& Value)
	{
		FString Escaped;
		Escaped.Reserve(Value.Len());
		for (int32 Index = 0; Index < Value.Len(); ++Index)
		{
			const TCHAR Character = Value[Index];
			if constexpr (sizeof(TCHAR) == 2)
			{
				if (Character >= TCHAR(0xD800) && Character <= TCHAR(0xDBFF) && Index + 1 < Value.Len() && Value[Index + 1] >= TCHAR(0xDC00) && Value[Index + 1] <= TCHAR(0xDFFF))
				{
					Escaped += Character;
					Escaped += Value[++Index];
					continue;
				}
			}
			if (FChar::IsControl(Character) || (Character >= TCHAR(0x0080) && Character <= TCHAR(0x009F)) || Character == TCHAR(0x061C) || (Character >= TCHAR(0x200E) && Character <= TCHAR(0x200F)) || (Character >= TCHAR(0x2028) && Character <= TCHAR(0x202E)) || (Character >= TCHAR(0x2060) && Character <= TCHAR(0x2069)) || (Character >= TCHAR(0x200B) && Character <= TCHAR(0x200D)) || Character == TCHAR(0xFEFF) || (Character >= TCHAR(0xD800) && Character <= TCHAR(0xDFFF)))
			{
				Escaped += FString::Printf(TEXT("\\u%04X"), static_cast<uint32>(Character));
			}
			else if (Character == TEXT('\\'))
			{
				Escaped += TEXT("\\\\");
			}
			else
			{
				Escaped.AppendChar(Character);
			}
		}
		return Escaped;
	}

	inline bool TryGetIntegerKey(const FString& Number, FString& OutKey)
	{
		int32 Position = 0;
		const bool bNegative = Number.StartsWith(TEXT("-"), ESearchCase::CaseSensitive);
		Position += bNegative ? 1 : 0;
		auto ReadDigits = [&Number, &Position]()
		{
			const int32 Start = Position;
			while (Position < Number.Len() && Number[Position] >= TEXT('0') && Number[Position] <= TEXT('9'))
			{
				++Position;
			}
			return Number.Mid(Start, Position - Start);
		};
		FString Digits = ReadDigits();
		if (Digits.IsEmpty() || (Digits.Len() > 1 && Digits[0] == TEXT('0')))
		{
			return false;
		}
		int32 FractionLength = 0;
		if (Position < Number.Len() && Number[Position] == TEXT('.'))
		{
			++Position;
			FString Fraction = ReadDigits();
			FractionLength = Fraction.Len();
			if (FractionLength == 0)
			{
				return false;
			}
			Digits += Fraction;
		}
		FString Exponent = TEXT("0");
		bool bNegativeExponent = false;
		if (Position < Number.Len() && (Number[Position] == TEXT('e') || Number[Position] == TEXT('E')))
		{
			++Position;
			if (Position < Number.Len() && (Number[Position] == TEXT('-') || Number[Position] == TEXT('+')))
			{
				bNegativeExponent = Number[Position] == TEXT('-');
				++Position;
			}
			Exponent = ReadDigits();
			if (Exponent.IsEmpty())
			{
				return false;
			}
		}
		if (Position != Number.Len())
		{
			return false;
		}
		int32 FirstDigit = 0;
		while (FirstDigit < Digits.Len() && Digits[FirstDigit] == TEXT('0'))
		{
			++FirstDigit;
		}
		if (FirstDigit == Digits.Len())
		{
			OutKey = TEXT("0");
			return true;
		}
		int32 LastDigit = Digits.Len() - 1;
		while (Digits[LastDigit] == TEXT('0'))
		{
			--LastDigit;
		}
		const int64 ExponentAdjustment = int64(Digits.Len()) - 1 - LastDigit - FractionLength;
		Digits = Digits.Mid(FirstDigit, LastDigit - FirstDigit + 1);
		int32 FirstExponentDigit = 0;
		while (FirstExponentDigit < Exponent.Len() - 1 && Exponent[FirstExponentDigit] == TEXT('0'))
		{
			++FirstExponentDigit;
		}
		Exponent.RightChopInline(FirstExponentDigit);
		if (Exponent.Len() <= 10)
		{
			const int64 Magnitude = FCString::Atoi64(*Exponent);
			const int64 Scale = (bNegativeExponent ? -Magnitude : Magnitude) + ExponentAdjustment;
			if (Scale < 0)
			{
				return false;
			}
			Exponent = LexToString(Scale);
		}
		else
		{
			// An exponent longer than ten digits exceeds any adjustment from an FString-sized coefficient.
			if (bNegativeExponent)
			{
				return false;
			}
			// Keeping the exponent as decimal digits prevents allocation proportional to the represented integer.
			int64 Carry = ExponentAdjustment;
			for (int32 Index = Exponent.Len() - 1; Index >= 0 && Carry != 0; --Index)
			{
				const int64 Value = Exponent[Index] - TEXT('0') + Carry;
				const int64 Digit = ((Value % 10) + 10) % 10;
				Exponent[Index] = TCHAR(TEXT('0') + Digit);
				Carry = (Value - Digit) / 10;
			}
			if (Carry > 0)
			{
				Exponent = LexToString(Carry) + Exponent;
			}
			if (Exponent[0] == TEXT('0'))
			{
				Exponent.RightChopInline(1);
			}
		}
		OutKey = (bNegative ? TEXT("-") : TEXT("")) + Digits + TEXT("e") + Exponent;
		return true;
	}

	/**
	 * Joins BasePath & Filename, ensuring the resulting path is indeed under BasePath.
	 * Useful to ensure models can't create files outside the intended BasePath using relative directory traversal e.g YourBasePath/../SomeOtherBase/MyFile.ext
	 */
	inline bool SafeConvertRelativePathToFull(const FString& BasePath, const FString& FileName, FString& OutFilePath)
	{
		OutFilePath = FPaths::ConvertRelativePathToFull(BasePath, FileName);
		if (!FPaths::IsUnderDirectory(OutFilePath, BasePath))
		{
			OutFilePath.Reset();
			return false;
		}
		return true;
	}

	/** A browser address can include whitespace and trailing slashes that its Origin header omits. */
	inline FString TrimOriginForConfiguration(const FString& InOrigin)
	{
		FString TrimmedOrigin = InOrigin.TrimStartAndEnd();
		while (TrimmedOrigin.EndsWith(TEXT("/")))
		{
			TrimmedOrigin.LeftChopInline(1);
		}
		return TrimmedOrigin;
	}

	/** The shared parser prevents the settings validator and server matcher from accepting different Origin forms. */
	inline bool TryParseBareOrigin(const FString& InOrigin, FString& OutHost, FString& OutNormalizedOrigin)
	{
		OutHost.Reset();
		OutNormalizedOrigin.Reset();

		// An Origin is always printable ASCII, so refusing everything else keeps CR, LF, TAB and NUL out of a string this server echoes back verbatim in a response header.
		for (const TCHAR Character : InOrigin)
		{
			if (Character < TEXT('!') || Character > TEXT('~'))
			{
				return false;
			}
		}

		if (InOrigin.Contains(TEXT("@")))
		{
			return false;
		}

		FString Scheme;
		FString Authority;
		if (!InOrigin.Split(TEXT("://"), &Scheme, &Authority) || Scheme.IsEmpty() || Authority.IsEmpty())
		{
			return false;
		}

		// ALPHA *( ALPHA / DIGIT / "+" / "-" / "." ) per RFC 3986. Splitting on the first "://" otherwise lets anything at all sit in the scheme position and still yield a loopback host.
		if (!FChar::IsAlpha(Scheme[0]))
		{
			return false;
		}

		for (int32 Index = 1; Index < Scheme.Len(); ++Index)
		{
			const TCHAR Character = Scheme[Index];
			if (!FChar::IsAlnum(Character) && Character != TEXT('+') && Character != TEXT('-') && Character != TEXT('.'))
			{
				return false;
			}
		}

		if (Authority.Contains(TEXT("/")) || Authority.Contains(TEXT("\\")) || Authority.Contains(TEXT("?")) || Authority.Contains(TEXT("#")))
		{
			return false;
		}

		FString PortSuffix;
		if (Authority.StartsWith(TEXT("[")))
		{
			int32 CloseBracket;
			if (!Authority.FindChar(TEXT(']'), CloseBracket))
			{
				return false;
			}

			OutHost = Authority.Left(CloseBracket + 1);
			PortSuffix = Authority.RightChop(CloseBracket + 1);
		}
		else
		{
			int32 Colon;
			if (Authority.FindChar(TEXT(':'), Colon))
			{
				OutHost = Authority.Left(Colon);
				PortSuffix = Authority.RightChop(Colon);
			}
			else
			{
				OutHost = Authority;
			}
		}

		if (OutHost.IsEmpty())
		{
			return false;
		}

		uint32 Port = 0;
		const bool bHasPort = !PortSuffix.IsEmpty();
		if (bHasPort)
		{
			if (PortSuffix[0] != TEXT(':') || PortSuffix.Len() == 1)
			{
				return false;
			}

			for (int32 Index = 1; Index < PortSuffix.Len(); ++Index)
			{
				if (!FChar::IsDigit(PortSuffix[Index]))
				{
					return false;
				}

				const uint32 Digit = static_cast<uint32>(PortSuffix[Index] - TEXT('0'));
				if (Port > (65535u - Digit) / 10u)
				{
					return false;
				}
				Port = Port * 10u + Digit;
			}
		}

		const FString NormalizedScheme = Scheme.ToLower();
		OutHost.ToLowerInline();
		OutNormalizedOrigin = FString::Printf(TEXT("%s://%s"), *NormalizedScheme, *OutHost);
		const bool bHasDefaultPort = bHasPort && ((NormalizedScheme == TEXT("http") && Port == 80u) || (NormalizedScheme == TEXT("https") && Port == 443u));
		if (bHasPort && !bHasDefaultPort)
		{
			OutNormalizedOrigin += FString::Printf(TEXT(":%u"), Port);
		}

		return true;
	}

	namespace Private
	{
		inline bool IsCanonicalBase64(const FString& Value)
		{
			if (Value.Len() % 4 != 0)
			{
				return false;
			}
			int32 PaddingLength = 0;
			while (PaddingLength < Value.Len() && Value[Value.Len() - PaddingLength - 1] == TEXT('='))
			{
				++PaddingLength;
			}
			if (PaddingLength > 2)
			{
				return false;
			}
			auto GetSextet = [](TCHAR Character) -> int32
			{
				if (Character >= TEXT('A') && Character <= TEXT('Z'))
				{
					return int32(Character - TEXT('A'));
				}
				if (Character >= TEXT('a') && Character <= TEXT('z'))
				{
					return int32(Character - TEXT('a')) + 26;
				}
				if (Character >= TEXT('0') && Character <= TEXT('9'))
				{
					return int32(Character - TEXT('0')) + 52;
				}
				if (Character == TEXT('+'))
				{
					return 62;
				}
				if (Character == TEXT('/'))
				{
					return 63;
				}
				return INDEX_NONE;
			};
			const int32 DataLength = Value.Len() - PaddingLength;
			if (DataLength == 0)
			{
				return PaddingLength == 0;
			}
			for (int32 Index = 0; Index < DataLength; ++Index)
			{
				if (GetSextet(Value[Index]) == INDEX_NONE)
				{
					return false;
				}
			}
			if (PaddingLength == 1 && (GetSextet(Value[DataLength - 1]) & 0x03) != 0)
			{
				return false;
			}
			if (PaddingLength == 2 && (GetSextet(Value[DataLength - 1]) & 0x0F) != 0)
			{
				return false;
			}
			return true;
		}

		inline bool IsJsonObjectSerializable(const TSharedPtr<FJsonObject>& Object, int32 MaximumContainerDepth = MaximumJsonContainerDepth, FJsonStringBudget* StringBudget = nullptr, int32 MaximumValues = MaximumJsonValueCount)
		{
			TArray<TPair<TSharedPtr<FJsonValue>, bool>> Pending;
			Pending.Emplace(MakeShared<FJsonValueObject>(Object), false);
			TSet<const FJsonValue*> ActiveValues;
			// Charge scheduled values before expansion so wide containers cannot allocate an unbounded traversal queue.
			int32 RemainingValues = MaximumValues - 1;
			int32 ContainerDepth = 0;
			while (!Pending.IsEmpty())
			{
				const auto Entry = Pending.Pop();
				const TSharedPtr<FJsonValue>& Value = Entry.Key;
				if (!Value.IsValid()) { return false; }
				const bool bIsContainer = Value->Type == EJson::Object || Value->Type == EJson::Array;
				if (Entry.Value)
				{
					if (bIsContainer) { --ContainerDepth; }
					ActiveValues.Remove(Value.Get());
					continue;
				}
				if (ActiveValues.Contains(Value.Get())) { return false; }
				if (bIsContainer && ++ContainerDepth > MaximumContainerDepth)
				{
					return false;
				}
				if (Value->Type == EJson::String || (Value->Type == EJson::Number && Value->PreferStringRepresentation()))
				{
					if (StringBudget && !StringBudget->CheckAllocation(Value->GetMemoryFootprint())) { return false; }
					FString Text = Value->AsString();
					if (StringBudget && !StringBudget->Charge(Text.Len())) { return false; }
					if (Value->Type == EJson::String)
					{
						if (!IsValidJsonEncoding(FStringView(Text))) { return false; }
					}
					else
					{
						if (!IsValidJsonSyntax(FStringView(Text))) { return false; }
						Text.TrimStartAndEndInline();
						if (Text.IsEmpty() || (Text[0] != TEXT('-') && (Text[0] < TEXT('0') || Text[0] > TEXT('9')))) { return false; }
					}
				}
				else if (Value->Type == EJson::Number && !FMath::IsFinite(Value->AsNumber()))
				{
					return false;
				}
				ActiveValues.Add(Value.Get());
				Pending.Emplace(Value, true);
				if (Value->Type == EJson::Object)
				{
					const TSharedPtr<FJsonObject> NestedObject = Value->AsObject();
					if (!NestedObject.IsValid()) { return false; }
					if (NestedObject->Values.Num() > RemainingValues) { return false; }
					RemainingValues -= NestedObject->Values.Num();
					for (const auto& Field : NestedObject->Values)
					{
						if (StringBudget && (!StringBudget->CheckAllocation(Field.Key.GetAllocatedSize()) || !StringBudget->Charge(Field.Key.Len()))) { return false; }
						if (!IsValidJsonEncoding(FStringView(Field.Key))) { return false; }
						Pending.Emplace(Field.Value, false);
					}
				}
				else if (Value->Type == EJson::Array)
				{
					const TArray<TSharedPtr<FJsonValue>>& Elements = Value->AsArray();
					if (Elements.Num() > RemainingValues) { return false; }
					RemainingValues -= Elements.Num();
					for (const TSharedPtr<FJsonValue>& Element : Elements) { Pending.Emplace(Element, false); }
				}
			}
			return true;
		}

	}

}
