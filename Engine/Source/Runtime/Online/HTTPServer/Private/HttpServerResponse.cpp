// Copyright Epic Games, Inc. All Rights Reserved.
// Use of this file is governed by the Unreal Engine End User License Agreement in LICENSE.txt (https://www.unrealengine.com/eula), unless a custom license from Epic governs your use.

#include "HttpServerResponse.h"

#include "Containers/Utf8String.h"
#include "HttpConnectionResponseWriteContext.h"
#include "HttpServerConstants.h"
#include "HttpServerConstantsPrivate.h"
#include "Serialization/Archive.h"

TUniquePtr<FHttpServerResponse> FHttpServerResponse::Create(const FString& Text, const FString& ContentType)
{
	TUniquePtr<FHttpServerResponse> Response = MakeUnique<FHttpServerResponse>();
	Response->Code = EHttpServerResponseCodes::Ok;

	FTCHARToUTF8 ConvertToUtf8(*Text);
	const uint8* ConvertToUtf8Bytes = (reinterpret_cast<const uint8*>(ConvertToUtf8.Get()));
	Response->Body.Append(ConvertToUtf8Bytes, ConvertToUtf8.Length());

	FString Utf8CharsetContentType = FString::Printf(TEXT("%s;charset=utf-8"), *ContentType);
	TArray<FString> ContentTypeValue = { MoveTemp(Utf8CharsetContentType) };
	Response->Headers.Add(UE_HTTP_SERVER_HEADER_KEYS_CONTENT_TYPE, MoveTemp(ContentTypeValue));

	return Response;
}

TUniquePtr<FHttpServerResponse> FHttpServerResponse::Create(const FUtf8String& Text, const FString& ContentType)
{
	TUniquePtr<FHttpServerResponse> Response = MakeUnique<FHttpServerResponse>();
	Response->Code = EHttpServerResponseCodes::Ok;

	const uint8* Utf8Bytes = (reinterpret_cast<const uint8*>(*Text));
	Response->Body.Append(Utf8Bytes, Text.Len()); // exclude null terminator

	FString Utf8CharsetContentType = FString::Printf(TEXT("%s;charset=utf-8"), *ContentType);
	TArray<FString> ContentTypeValue = { MoveTemp(Utf8CharsetContentType) };
	Response->Headers.Add(UE_HTTP_SERVER_HEADER_KEYS_CONTENT_TYPE, MoveTemp(ContentTypeValue));

	return Response;
}

TUniquePtr<FHttpServerResponse> FHttpServerResponse::Create(FUtf8String&& Text, const FString& ContentType)
{
	TUniquePtr<FHttpServerResponse> Response = MakeUnique<FHttpServerResponse>();
	Response->Code = EHttpServerResponseCodes::Ok;

	// UE59 compat: 5.8 Core has no UE::Core::Private::StealBufferFromStringAsArray (UE6 55994013, FUtf8String SSO);
	// 5.8's FUtf8String always owns a heap TArray, so moving it out is the same operation.
	Response->Body = TArray<uint8>(MoveTemp(Text.GetCharArray()));
	Text.Empty();

	// exclude null terminator
	if (!Response->Body.IsEmpty() && Response->Body.Last() == 0)
	{
		Response->Body.Pop(EAllowShrinking::No);
	}

	FString Utf8CharsetContentType = FString::Printf(TEXT("%s;charset=utf-8"), *ContentType);
	TArray<FString> ContentTypeValue = { MoveTemp(Utf8CharsetContentType) };
	Response->Headers.Add(UE_HTTP_SERVER_HEADER_KEYS_CONTENT_TYPE, MoveTemp(ContentTypeValue));

	return Response;
}

TUniquePtr<FHttpServerResponse> FHttpServerResponse::Create(TArray<uint8>&& RawBytes, FString ContentType)
{
	TUniquePtr<FHttpServerResponse> Response = MakeUnique<FHttpServerResponse>(MoveTemp(RawBytes));
	Response->Code = EHttpServerResponseCodes::Ok;

	TArray<FString> ContentTypeValue = { MoveTemp(ContentType) };
	Response->Headers.Add(UE_HTTP_SERVER_HEADER_KEYS_CONTENT_TYPE, MoveTemp(ContentTypeValue));
	return Response;
}

TUniquePtr<FHttpServerResponse> FHttpServerResponse::Create(const TArrayView<uint8>& RawBytes, FString ContentType)
{
	TUniquePtr<FHttpServerResponse> Response = MakeUnique<FHttpServerResponse>();
	Response->Code = EHttpServerResponseCodes::Ok;
	Response->Body.Append(RawBytes.GetData(), RawBytes.Num());

	TArray<FString> ContentTypeValue = { MoveTemp(ContentType) };
	Response->Headers.Add(UE_HTTP_SERVER_HEADER_KEYS_CONTENT_TYPE, MoveTemp(ContentTypeValue));
	return Response;
}

TUniquePtr<FHttpServerResponse> FHttpServerResponse::Create(TSharedRef<FArchive, ESPMode::ThreadSafe> Stream, FString ContentType)
{
	if (!FHttpConnectionResponseWriteContext::IsReadableBodyStream(*Stream))
	{
		UE_LOGF(LogHttpConnectionResponseWriteContext, Warning, "%ls (%ls); creating a 500 response",
			UE_HTTP_SERVER_ERROR_STR_INVALID_BODY_STREAM, *FHttpConnectionResponseWriteContext::DescribeBodyStream(*Stream));
		return Error(EHttpServerResponseCodes::ServerError, UE_HTTP_SERVER_ERROR_STR_INVALID_BODY_STREAM);
	}

	TUniquePtr<FHttpServerResponse> Response = MakeUnique<FHttpServerResponse>();
	Response->Code = EHttpServerResponseCodes::Ok;
	Response->BodyStream = MoveTemp(Stream);

	TArray<FString> ContentTypeValue = { MoveTemp(ContentType) };
	Response->Headers.Add(UE_HTTP_SERVER_HEADER_KEYS_CONTENT_TYPE, MoveTemp(ContentTypeValue));
	return Response;
}

TUniquePtr<FHttpServerResponse> FHttpServerResponse::Ok()
{
	TUniquePtr<FHttpServerResponse> Response = MakeUnique<FHttpServerResponse>();
	Response->Code = EHttpServerResponseCodes::NoContent;
	return Response;
}

TUniquePtr<FHttpServerResponse> FHttpServerResponse::Error(EHttpServerResponseCodes ResponseCode, 
	const FString& ErrorCode /*=TEXT("")*/, const FString& ErrorMessage /*=TEXT("")*/)
{
	const FString ErrorCodeEscaped = ErrorCode.ReplaceCharWithEscapedChar();
	const FString ErrorMessageEscaped = ErrorMessage.ReplaceCharWithEscapedChar();
	const FString ResponseBody = FString::Printf(TEXT("{\"errorCode\": \"%s\", \"errorMessage\": \"%s\"}"), *ErrorCodeEscaped, *ErrorMessageEscaped);
	auto Response = Create(ResponseBody, TEXT("application/json"));
	Response->Code = ResponseCode;
	return Response;
}
