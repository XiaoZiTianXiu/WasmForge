// Copyright Epic Games, Inc. All Rights Reserved.
// Use of this file is governed by the Unreal Engine End User License Agreement in LICENSE.txt (https://www.unrealengine.com/eula), unless a custom license from Epic governs your use.

#include "HttpRouter.h"
#include "HttpRouteHandle.h"
#include "HttpPath.h"
#include "HttpConnection.h"
#include "HttpServerRequest.h"
#include "HttpServerResponse.h"
#include "HttpRequestHandler.h"
#include "HttpRequestHandlerIterator.h"

DEFINE_LOG_CATEGORY_STATIC(LogHttpRouter, Log, All);

bool FHttpRouter::Query(const TSharedPtr<FHttpServerRequest>& Request, const FHttpResultCallback& OnProcessingComplete)
{
	bool bRequestHandled = false;

	TArray<FHttpRequestHandler> PreprocessorsArray;
	RequestPreprocessors.GenerateValueArray(PreprocessorsArray);
	FHttpRequestHandlerIterator Iterator(Request, RequestHandlerRegistrar, MoveTemp(PreprocessorsArray));
	while (const FHttpRequestHandler* RequestHandlerPtr = Iterator.Next())
	{
		if (!RequestHandlerPtr->IsBound())
		{
			UE_LOGF(LogHttpRouter, Verbose, "Skipping an unbound FHttpRequestHandler.");
			continue;
		}

		bRequestHandled = RequestHandlerPtr->Execute(*Request, OnProcessingComplete);
		if (bRequestHandled)
		{
			break;
		}
	}

	return bRequestHandled;
}

FHttpRouteHandle FHttpRouter::BindRoute(const FHttpPath& HttpPath,  const EHttpServerRequestVerbs& HttpVerbs,  const FHttpRequestHandler& Handler)
{
	return BindRoute(HttpPath, HttpVerbs, Handler, FHttpRouteOptions());
}

FHttpRouteHandle FHttpRouter::BindRoute(const FHttpPath& HttpPath,  const EHttpServerRequestVerbs& HttpVerbs,  const FHttpRequestHandler& Handler,  const FHttpRouteOptions& Options)
{
	check(HttpPath.IsValidPath());
	check(EHttpServerRequestVerbs::VERB_NONE != HttpVerbs);

	if (RequestHandlerRegistrar.ContainsRoute(HttpPath, HttpVerbs))
	{
		return nullptr;
	}

	auto RouteHandle = MakeShared<FHttpRouteHandleInternal>(HttpPath.GetPath(), HttpVerbs, Handler, Options);
	RequestHandlerRegistrar.AddRoute(RouteHandle);

	return RouteHandle;
}

void FHttpRouter::UnbindRoute(const FHttpRouteHandle& RouteHandle)
{
	if (!ensure(RouteHandle.IsValid()))
	{
		return;
	}

	if (FRouteQueryResult QueryResult = RequestHandlerRegistrar.QueryRoute(RouteHandle->Path, RouteHandle->Verbs))
	{
		// Ensure caller is unbinding a route they actually own
		check(QueryResult.RouteHandle == RouteHandle);
		RequestHandlerRegistrar.RemoveRoute(RouteHandle);
	}
}

FDelegateHandle FHttpRouter::RegisterRequestPreprocessor(FHttpRequestHandler RequestPreprocessor)
{
	FDelegateHandle Handle = FDelegateHandle(FDelegateHandle::GenerateNewHandle);
	RequestPreprocessors.Add(Handle, MoveTemp(RequestPreprocessor));
	return Handle;
}

void FHttpRouter::UnregisterRequestPreprocessor(const FDelegateHandle& RequestPreprocessorHandle)
{
	RequestPreprocessors.Remove(RequestPreprocessorHandle);
}

FHttpRequestHandlerIterator FHttpRouter::CreateRequestHandlerIterator(const TSharedPtr<FHttpServerRequest>& Request) const
{
	TArray<FHttpRequestHandler> PreprocessorsArray;
	RequestPreprocessors.GenerateValueArray(PreprocessorsArray);
	FHttpRequestHandlerIterator Iterator(Request, RequestHandlerRegistrar, MoveTemp(PreprocessorsArray));
	return Iterator;
}

