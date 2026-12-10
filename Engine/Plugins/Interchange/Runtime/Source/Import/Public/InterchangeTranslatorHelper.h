// Copyright Epic Games, Inc. All Rights Reserved.
// Use of this file is governed by the Unreal Engine End User License Agreement in LICENSE.txt (https://www.unrealengine.com/eula), unless a custom license from Epic governs your use.
#pragma once

#include "InterchangeSourceData.h"
#include "InterchangeTranslatorBase.h"
#include "Containers/UnrealString.h"

#define UE_API INTERCHANGEIMPORT_API

class UInterchangeResultsContainer;
class UInterchangeAnalyticsHandlerBase;

namespace UE::Interchange::Private
{
	struct FScopedTranslator
	{
	public:
		UE_API FScopedTranslator(const FString& PayLoadKey, UInterchangeResultsContainer* Results, TObjectPtr<UInterchangeAnalyticsHandlerBase> AnalyticsHandler);
		UE_API ~FScopedTranslator();

		template <class T>
		const T* GetPayLoadInterface() const
		{
			if(!IsValid())
			{ 
				return nullptr;
			}
			const T* PayloadInterface = Cast<T>(SourceTranslator);
			return PayloadInterface;
		}
	
	private:
		UE_API bool IsValid() const;

		TObjectPtr<UInterchangeTranslatorBase> SourceTranslator = nullptr;
		TObjectPtr<UInterchangeSourceData> PayloadSourceData = nullptr;
	};
} //namespace UE::Interchange::Private

#undef UE_API
