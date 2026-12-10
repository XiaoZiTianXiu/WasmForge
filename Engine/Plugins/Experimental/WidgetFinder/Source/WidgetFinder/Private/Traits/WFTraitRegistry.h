// Copyright Epic Games, Inc. All Rights Reserved.
// Use of this file is governed by the Unreal Engine End User License Agreement in LICENSE.txt (https://www.unrealengine.com/eula), unless a custom license from Epic governs your use.

#pragma once

#include "Containers/Array.h"
#include "Containers/Map.h"
#include "CoreTypes.h"
#include "Misc/GeneratedTypeName.h"
#include "Templates/Function.h"
#include "Templates/UnrealTemplate.h"
#include "UObject/NameTypes.h"
#include "WFExtensions.h"

class SWidget;
struct FSlateBrush;

namespace UE::WidgetFinder::Private
{
	/**
	 * Registry of the traits pulling data off Slate widgets into the store's meta table. Two flavours:
	 * per-type extractors matched by exact SWidget::GetType(), and base extractors that also run for every
	 * subclass, including the universal meta registered against SWidget itself.
	 *
	 * Slate has no RTTI, so a per-type trait static-casts only once the type name matches, and a base trait
	 * matches against the widget's class chain. Registration is additive, any number of extractors targeting
	 * one type and one extractor emitting several keys, which is why the term-to-extractor relation is N:M.
	 * Other modules register through the public extension API instead of here.
	 */
	class FTraitRegistry
	{
	public:
		/** Singleton accessor. */
		static FTraitRegistry& Get();

		/** Add an extractor for a widget type name, matched against the concrete and the declared name. */
		FTraitExtractorHandle Register(FName WidgetType, FTraitFn Extractor);

		/** Add an extractor matched against the class chain, so "SImage" also covers SLayeredImage. */
		FTraitExtractorHandle RegisterBase(FName BaseWidgetType, FTraitFn Extractor);

		/**
		 * Type-safe forms of the two above: the key comes from the widget class descriptor, a templated
		 * widget registers under its plain declared name (SListView, not SListView<FMyItem>), and the
		 * extractor is handed the concrete type instead of needing a cast.
		 *
		 * Needs WidgetType to carry its own SLATE_DECLARE_WIDGET. Without it the key resolves to the nearest
		 * declared ancestor and the cast would be wrong for every widget of it, so the call registers nothing
		 * and returns an invalid handle.
		 */
		template <typename WidgetType, typename ExtractorType>
		FTraitExtractorHandle Register(ExtractorType&& Extractor)
		{
			const FName Key = WidgetType::StaticWidgetClass().GetWidgetType();
			if (!IsDeclaredClass(Key, GetGeneratedTypeName<WidgetType>()))
			{
				return FTraitExtractorHandle();
			}
			return Register(Key, MakeTypedExtractor<WidgetType>(Forward<ExtractorType>(Extractor)));
		}

		template <typename WidgetType, typename ExtractorType>
		FTraitExtractorHandle RegisterBase(ExtractorType&& Extractor)
		{
			const FName Key = WidgetType::StaticWidgetClass().GetWidgetType();
			if (!IsDeclaredClass(Key, GetGeneratedTypeName<WidgetType>()))
			{
				return FTraitExtractorHandle();
			}
			return RegisterBase(Key, MakeTypedExtractor<WidgetType>(Forward<ExtractorType>(Extractor)));
		}

		/** Drop an extractor by handle, so its owning module can unload. No-op for an unknown handle. */
		void Unregister(FTraitExtractorHandle Handle);

		/** Run every matching extractor for the widget, base traits first, appending to OutMeta. */
		void Apply(const SWidget& Widget, FTraitOutput& OutMeta) const;

		/**
		 * Resolve which registered style set and key a brush came from, through a lazily-built reverse index
		 * over all registered styles. OutWidgetStyleType is the FSlateWidgetStyle the brush lives inside, or
		 * NAME_None for a top-level entry. False for brushes no style set owns, dynamic ones among them.
		 */
		bool FindBrushStyle(const FSlateBrush* Brush, FName& OutStyleSet, FName& OutStyleKey, FName& OutWidgetStyleType) const;

		/** Drop the cached brush-to-style index so it rebuilds on next use, as a reprime does. */
		void InvalidateStyleIndex();

	private:
		FTraitRegistry();

		/** Does Key, the class descriptor's name, name the templated type itself? Logs an error when not. */
		static bool IsDeclaredClass(FName Key, const TCHAR* GeneratedTypeName);

		/** The cast the templated registrations save their callers, safe because the key selected the type. */
		template <typename WidgetType, typename ExtractorType>
		static FTraitFn MakeTypedExtractor(ExtractorType&& Extractor)
		{
			return [Extractor = Forward<ExtractorType>(Extractor)](const SWidget& Widget, FTraitOutput& Out)
			{
				Extractor(static_cast<const WidgetType&>(Widget), Out);
			};
		}

		/** Install the built-in traits: text widgets, buttons and toggles, list and tree views. */
		void RegisterBuiltins();

		/** Build the brush-to-origin index across all registered styles, if needed. */
		void EnsureStyleIndex() const;

		/** Where a brush was registered: style set and key, plus the widget-style type it came from. */
		struct FBrushStyleInfo
		{
			FName StyleSet;
			FName StyleKey;
			FName WidgetStyleType;
		};

		/** An extractor plus the id its handle removes it by. */
		struct FRegisteredExtractor
		{
			int32 Id = INDEX_NONE;
			FTraitFn Extractor;
		};

		/** Additive lists, so several modules can contribute to one type without displacing each other. */
		TMap<FName, TArray<FRegisteredExtractor>> Extractors;
		TMap<FName, TArray<FRegisteredExtractor>> BaseExtractors;

		/** Handed out by Register, so an id is unique across both maps. */
		int32 NextExtractorId = 0;

		mutable TMap<const FSlateBrush*, FBrushStyleInfo> BrushStyleIndex;
		mutable bool bStyleIndexBuilt = false;
	};
}
