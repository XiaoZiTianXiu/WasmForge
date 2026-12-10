// Copyright Epic Games, Inc. All Rights Reserved.
// Use of this file is governed by the Unreal Engine End User License Agreement in LICENSE.txt (https://www.unrealengine.com/eula), unless a custom license from Epic governs your use.
#include "HttpRequestHandlerIterator.h"
#include "HttpServerRequest.h"
#include "HttpRouteHandle.h"


FHttpRequestHandlerIterator::FHttpRequestHandlerIterator(
	TSharedPtr<FHttpServerRequest> InRequest, 
	const FHttpRequestHandlerRegistrar& InRequestHandlerRegistrar,
	TArray<FHttpRequestHandler> InRequestPreprocessors)
	: HttpPathIterator(InRequest->RelativePath)
	, Request(MoveTemp(InRequest))
	, RequestHandlerRegistrar(InRequestHandlerRegistrar)
	, RequestPreprocessors(MoveTemp(InRequestPreprocessors)) 
{
}

const FHttpRequestHandler* const FHttpRequestHandlerIterator::Next()
{
	MatchedRoute.Reset();

	// Preprocessors match no route, so each call starts with default options instead of retaining the previous match.
	MatchedRouteOptions = FHttpRouteOptions();

	if (RequestPreprocessors.IsValidIndex(CurrentPreprocessorIndex))
	{
		return &RequestPreprocessors[CurrentPreprocessorIndex++];
	}
	
	while (HttpPathIterator.HasNext())
	{
		// Determine if we have a matching handler for the next route
  		const auto& NextRoute = HttpPathIterator.Next();

		// Filter by http route
		FRouteQueryResult QueryResult = RequestHandlerRegistrar.QueryRoute(NextRoute, Request->Verb, &HttpPathIterator.ParsedTokens);
		if (!QueryResult)
		{
			// Not a matching route
			continue;
		}
		MatchedRoute = MoveTemp(QueryResult.RouteHandle);

		// Make request path relative to the respective handler
		Request->RelativePath.MakeRelative(NextRoute);
		Request->PathParams = MoveTemp(QueryResult.PathParams);
		MatchedRouteOptions = MatchedRoute->Options;

		return &(MatchedRoute->Handler);
	}
	return nullptr;
}

FHttpRequestHandlerIterator::FHttpPathIterator::FHttpPathIterator(const FHttpPath& HttpPath)
{
	NextPath = HttpPath.GetPath();
}

bool FHttpRequestHandlerIterator::FHttpPathIterator::HasNext() const
{
	return !bLastIteration;
}

const FString& FHttpRequestHandlerIterator::FHttpPathIterator::Next()
{
	// Callers should always test HasNext() first!
	check(!bLastIteration); 

	if (!bFirstIteration)
	{
		int32 SlashIndex = 0;
		if (NextPath.FindLastChar(TCHAR('/'), SlashIndex))
		{
			ParsedTokens.Insert(NextPath.RightChop(SlashIndex + 1), 0);
			NextPath.RemoveAt(SlashIndex, NextPath.Len() - SlashIndex, EAllowShrinking::No);

			if (0 == NextPath.Len())
			{
				NextPath.AppendChar(TCHAR('/'));
				bLastIteration = true;
			}
		}
		else
		{
			bLastIteration = true;
		}
	}
	bFirstIteration = false;
	return NextPath;
}

