// Copyright Epic Games, Inc. All Rights Reserved.
// Use of this file is governed by the Unreal Engine End User License Agreement in LICENSE.txt (https://www.unrealengine.com/eula), unless a custom license from Epic governs your use.

#include "WFExtensions.h"
#include "Internationalization/Internationalization.h"
#include "Query/WFQueryTermRegistry.h"
#include "Traits/WFTraitRegistry.h"
#include "WFCoreRecord.h"
#include "WFLog.h"

#define LOCTEXT_NAMESPACE "WFExtensions"

namespace UE::WidgetFinder
{
	void RegisterMetaQueryTerm(FMetaQueryTermDesc Desc)
	{
		if (Desc.Key.IsNone())
		{
			UE_LOGF(LogWidgetFinder, Warning, "RegisterMetaQueryTerm: ignoring a term with no key.");
			return;
		}

		// Elements are matched as text, so an Int or Bool list would parse yet never match.
		if (Desc.bMultiValue && Desc.ValueType != EWidgetFinderQueryParamType::String)
		{
			UE_LOGF(LogWidgetFinder, Warning, "RegisterMetaQueryTerm: '%ls' is multi-value but not String, ignoring the term.", *Desc.Key.ToString());
			return;
		}

		// The registry directly, not the UE_INTERNAL accessor below, which this module would have to
		// pragma-silence to call.
		if (Private::FQueryTermRegistry::Get().FindTerm(Desc.Key) != nullptr)
		{
			// A second registration would list the key twice in GetQuerySyntax. A module only meaning to feed
			// an existing key should register just its extractor.
			UE_LOGF(LogWidgetFinder, Warning,
				"RegisterMetaQueryTerm: '%ls' is already registered; ignoring the duplicate term.", *Desc.Key.ToString());
			return;
		}

		// The builder the built-in meta terms use, so an external key behaves identically.
		Private::FQueryTermRegistry::Get().RegisterQueryTermMeta(
			Private::FQueryTermRegistry::MakeMetaTerm(
				Desc.Key, MoveTemp(Desc.Description), Desc.ValueType,
				Desc.bMultiValue ? Meta::MultiValueSeparator : TEXT(""), Desc.Rule,
				TEXT("value"), LOCTEXT("ParamMetaValue", "Value to match against the stored value; * for any, empty for an empty one.")));
	}

	bool IsMetaQueryTermRegistered(FName Key)
	{
		return Private::FQueryTermRegistry::Get().FindTerm(Key) != nullptr;
	}

	FTraitExtractorHandle RegisterWidgetTraitExtractor(FName WidgetType, FTraitFn Extractor, bool bIncludeSubclasses)
	{
		if (!Extractor)
		{
			UE_LOGF(LogWidgetFinder, Warning,
				"RegisterWidgetTraitExtractor: ignoring an unbound extractor for '%ls'.", *WidgetType.ToString());
			return FTraitExtractorHandle();
		}

		return bIncludeSubclasses
			? Private::FTraitRegistry::Get().RegisterBase(WidgetType, MoveTemp(Extractor))
			: Private::FTraitRegistry::Get().Register(WidgetType, MoveTemp(Extractor));
	}

	void UnregisterWidgetTraitExtractor(FTraitExtractorHandle Handle)
	{
		Private::FTraitRegistry::Get().Unregister(Handle);
	}
}

#undef LOCTEXT_NAMESPACE
