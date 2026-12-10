// Copyright Epic Games, Inc. All Rights Reserved.
// Use of this file is governed by the Unreal Engine End User License Agreement in LICENSE.txt (https://www.unrealengine.com/eula), unless a custom license from Epic governs your use.

#include "Traits/WFTraitRegistry.h"
#include "Internationalization/Text.h"
#include "Misc/Paths.h"
#include "ProfilingDebugging/CpuProfilerTrace.h"
#include "Styling/ISlateStyle.h"
#include "Styling/SlateBrush.h"
#include "Styling/SlateColor.h"
#include "Styling/SlateStyleRegistry.h"
#include "Styling/SlateWidgetStyle.h"
#include "Types/ISlateMetaData.h"
#include "UObject/NameTypes.h"
#include "UObject/Object.h"
#include "WFCoreRecord.h"
#include "WFLog.h"
#include "Widgets/Images/SImage.h"
#include "Widgets/Images/SLayeredImage.h"
#include "Widgets/Input/SButton.h"
#include "Widgets/Input/SCheckBox.h"
#include "Widgets/Input/SEditableText.h"
#include "Widgets/Input/SEditableTextBox.h"
#include "Widgets/Input/SMultiLineEditableTextBox.h"
#include "Widgets/IToolTip.h"
#include "Widgets/Layout/SBorder.h"
#include "Widgets/SlateControlledConstruction.h"
#include "Widgets/SToolTip.h"
#include "Widgets/SWidget.h"
#include "Widgets/Text/STextBlock.h"
#include "Widgets/Views/STableViewBase.h"

// The query term registry matches the Meta:: keys written here by name. Both sides use the same constants,
// so a key cannot drift.

namespace UE::WidgetFinder::Private
{
	namespace Traits
	{
		static FString CheckStateToString(ECheckBoxState State)
		{
			switch (State)
			{
			case ECheckBoxState::Checked:   return TEXT("checked");
			case ECheckBoxState::Unchecked: return TEXT("unchecked");
			default:                        return TEXT("undetermined");
			}
		}

		/**
		 * Both values of a widget's text: the displayed (localized) string a user reads, and the authored source
		 * string a script can rely on across cultures.
		 *
		 * A password field stores what it draws, one bullet per typed character, so the store mirrors the view
		 * and never holds what was typed. Mirrors FSlatePasswordRun::GetPasswordChar, which is protected.
		 */
		static void EmitText(const FText& Text, bool bIsPassword, FTraitOutput& Out)
		{
			if (bIsPassword)
			{
				constexpr TCHAR PasswordChar = TEXT('\u2022');
				const FString Masked = FString::ChrN(Text.ToString().Len(), PasswordChar);
				Out.Emplace(Meta::DisplayText, Masked);
				Out.Emplace(Meta::SourceText, Masked);
				return;
			}
			Out.Emplace(Meta::DisplayText, Text.ToString());
			Out.Emplace(Meta::SourceText, FTextInspector::GetSourceStringRef(Text));
		}

		/** "#RRGGBBAA", or a marker for an inherited foreground color. */
		static FString ColorToString(const FSlateColor& Color)
		{
			if (Color.IsColorSpecified())
			{
				return TEXT("#") + Color.GetSpecifiedColor().ToFColor(/*bSRGB=*/true).ToHex();
			}
			return TEXT("Foreground");
		}

		/**
		 * The field's own key, numbered by layer. Numbering an interned name costs no lookup, where spelling
		 * the layer into the key would intern one per layer per field.
		 */
		static FName BrushKey(FName Key, int32 Layer)
		{
			return FName(Key, Meta::LayerKeyNumber(Layer));
		}

		/**
		 * Searchable brush metadata: short name, full path, style name and set, and tint. Layer keeps a layered
		 * image's brushes from colliding, each numbering the same keys.
		 */
		static void EmitBrushMeta(const FSlateBrush* Brush, FTraitOutput& Out, int32 Layer = 0)
		{
			if (!Brush)
			{
				return;
			}

			FString BrushPath;
			FString BrushName;

			if (const UObject* ResourceObject = Brush->GetResourceObject())
			{
				// Asset-backed: a full object path plus a short name.
				BrushPath = ResourceObject->GetPathName();
				BrushName = ResourceObject->GetName();
			}
			else
			{
				// File or atlas: the resource name is a path-like string, so derive a short leaf name.
				const FName ResourceName = Brush->GetResourceName();
				if (!ResourceName.IsNone())
				{
					BrushPath = ResourceName.ToString();
					BrushName = FPaths::GetBaseFilename(BrushPath);
				}
			}

			if (!BrushName.IsEmpty())
			{
				Out.Emplace(BrushKey(Meta::BrushName, Layer), BrushName);
			}
			if (!BrushPath.IsEmpty())
			{
				Out.Emplace(BrushKey(Meta::BrushPath, Layer), BrushPath);
			}

			// Where the brush was registered, distinct from the image resource above.
			FName StyleSet;
			FName StyleKey;
			FName WidgetStyleType;
			if (FTraitRegistry::Get().FindBrushStyle(Brush, StyleSet, StyleKey, WidgetStyleType))
			{
				Out.Emplace(BrushKey(Meta::StyleName, Layer), StyleKey.ToString());
				Out.Emplace(BrushKey(Meta::StyleSetName, Layer), StyleSet.ToString());

				// Only where the brush lives inside a widget style, not as a top-level entry.
				if (!WidgetStyleType.IsNone())
				{
					Out.Emplace(BrushKey(Meta::StyleType, Layer), WidgetStyleType.ToString());
				}
			}

			Out.Emplace(BrushKey(Meta::Tint, Layer), ColorToString(Brush->TintColor));
		}
	}

	FTraitRegistry& FTraitRegistry::Get()
	{
		static FTraitRegistry Instance;
		return Instance;
	}

	FTraitRegistry::FTraitRegistry()
	{
		RegisterBuiltins();
	}

	FTraitExtractorHandle FTraitRegistry::Register(FName WidgetType, FTraitFn Extractor)
	{
		const int32 Id = NextExtractorId++;
		Extractors.FindOrAdd(WidgetType).Add(FRegisteredExtractor{ Id, MoveTemp(Extractor) });
		return FTraitExtractorHandle{ Id };
	}

	FTraitExtractorHandle FTraitRegistry::RegisterBase(FName BaseWidgetType, FTraitFn Extractor)
	{
		const int32 Id = NextExtractorId++;
		BaseExtractors.FindOrAdd(BaseWidgetType).Add(FRegisteredExtractor{ Id, MoveTemp(Extractor) });
		return FTraitExtractorHandle{ Id };
	}

	bool FTraitRegistry::IsDeclaredClass(FName Key, const TCHAR* GeneratedTypeName)
	{
		FString Expected(GeneratedTypeName);

		// SLATE_DECLARE_WIDGET stringifies the class without template arguments, drop those first.
		int32 TemplateStart = INDEX_NONE;
		if (Expected.FindChar(TEXT('<'), TemplateStart))
		{
			Expected.LeftInline(TemplateStart);
		}

		// The compiler spelling is not portable: MSVC formats it "class SCheckBox" vs "SCheckBox", keep last segment.
		int32 LastSpace = INDEX_NONE;
		if (Expected.FindLastChar(TEXT(' '), LastSpace))
		{
			Expected.RightChopInline(LastSpace + 1);
		}

		// SLATE_DECLARE_WIDGET stringifies the bare class name, while the compiler spelling carries any namespace.
		const int32 LastScope = Expected.Find(TEXT("::"), ESearchCase::CaseSensitive, ESearchDir::FromEnd);
		if (LastScope != INDEX_NONE)
		{
			Expected.RightChopInline(LastScope + 2);
		}

		const FString KeyName = Key.ToString();
		if (!Expected.IsEmpty() && !Expected.Equals(KeyName, ESearchCase::CaseSensitive))
		{
			UE_LOGF(LogWidgetFinder, Error,
				"Trait registered for %ls resolved to class %ls: %ls has no SLATE_DECLARE_WIDGET of its own, so the "
				"extractor would run for every %ls and cast it wrongly. Not registered, register it by name instead.",
				*Expected, *KeyName, *Expected, *KeyName);
			return false;
		}
		return true;
	}

	void FTraitRegistry::Unregister(FTraitExtractorHandle Handle)
	{
		if (!Handle.IsValid())
		{
			return;
		}

		// Ids are unique across both maps, so the first hit is the only one. The type key is not in the
		// handle: unregistering happens once at module shutdown, where a scan over a few dozen entries is
		// cheaper than widening the handle every caller has to store.
		auto RemoveById = [Handle](TMap<FName, TArray<FRegisteredExtractor>>& Map)
		{
			for (TPair<FName, TArray<FRegisteredExtractor>>& Pair : Map)
			{
				const int32 Removed = Pair.Value.RemoveAll(
					[Handle](const FRegisteredExtractor& Entry) { return Entry.Id == Handle.Id; });
				if (Removed > 0)
				{
					return true;
				}
			}
			return false;
		};

		if (!RemoveById(Extractors))
		{
			RemoveById(BaseExtractors);
		}
	}

	void FTraitRegistry::Apply(const SWidget& Widget, FTraitOutput& OutMeta) const
	{
		TRACE_CPUPROFILER_EVENT_SCOPE(WidgetFinder::FTraitRegistry::Apply);

		// One walk to collect the chain, then a probe per class in it. Giving each base extractor its own
		// hierarchy walk would cost a full walk per registration, and other modules register them too.
		TArray<FName, TInlineAllocator<16>> Chain;
		for (const FSlateWidgetClassData* ClassData = &Widget.GetWidgetClass(); ClassData != nullptr; ClassData = ClassData->GetParentClass())
		{
			Chain.Add(ClassData->GetWidgetType());
		}

		auto RunAll = [&Widget, &OutMeta](const TArray<FRegisteredExtractor>* Found)
		{
			if (Found)
			{
				for (const FRegisteredExtractor& Entry : *Found)
				{
					Entry.Extractor(Widget, OutMeta);
				}
			}
		};

		// Base first, so a record's meta order follows the class hierarchy rather than registration order.
		for (int32 Index = Chain.Num() - 1; Index >= 0; --Index)
		{
			RunAll(BaseExtractors.Find(Chain[Index]));
		}

		// Type-specific data on top of any base match. GetType() first, because a widget without
		// SLATE_DECLARE_WIDGET reports a type its class data does not carry.
		const FName ConcreteType = Widget.GetType();
		RunAll(Extractors.Find(ConcreteType));

		// SNew stringifies its argument, so a templated widget GetType() carries the item type (SListView<FMyItem>)
		// while the declared name does not. Probing the head of the chain as well is what lets one registration cover every instantiation.
		// Skipped when the two agree, the usual case.
		if (!Chain.IsEmpty() && Chain[0] != ConcreteType)
		{
			RunAll(Extractors.Find(Chain[0]));
		}
	}

	void FTraitRegistry::EnsureStyleIndex() const
	{
		if (bStyleIndexBuilt)
		{
			return;
		}
		TRACE_CPUPROFILER_EVENT_SCOPE(WidgetFinder::FTraitRegistry::EnsureStyleIndex);
		bStyleIndexBuilt = true;
		BrushStyleIndex.Reset();

		// A widget's brush pointer is the same instance the style set stores, so recording each style key's
		// pointer gives a reverse map from a brush back to where it was registered.
		FSlateStyleRegistry::IterateAllStyles([this](const ISlateStyle& Style)
		{
			const FName StyleSetName = Style.GetStyleSetName();
			const TSet<FName>& WidgetStyleNames = Style.GetWidgetStyleNames();
			for (const FName StyleKey : Style.GetStyleKeys())
			{
				// A null default returns null for non-brush keys without logging.
				if (const FSlateBrush* Brush = Style.GetOptionalBrush(StyleKey, nullptr, nullptr))
				{
					BrushStyleIndex.Add(Brush, FBrushStyleInfo{ StyleSetName, StyleKey, NAME_None });
					continue; // a direct brush is never also a widget style
				}

				// Not a direct brush, so the key may be a widget style whose sub-brushes are not top-level
				// entries. Indexing those resolves a widget drawing one back to its set, key and style type.
				// Sub-brushes are distinct allocations, so they never alias a direct brush.
				for (const FName WidgetStyleName : WidgetStyleNames)
				{
					const FSlateWidgetStyle* WidgetStyle = Style.GetWidgetStyle(WidgetStyleName, StyleKey, nullptr, nullptr, false);
					if (!WidgetStyle)
					{
						continue;
					}

					const FName WidgetStyleType = WidgetStyle->GetTypeName();
					TArray<const FSlateBrush*> SubBrushes;
					WidgetStyle->GetResources(SubBrushes);
					for (const FSlateBrush* SubBrush : SubBrushes)
					{
						if (SubBrush && !BrushStyleIndex.Contains(SubBrush))
						{
							BrushStyleIndex.Add(SubBrush, FBrushStyleInfo{ StyleSetName, StyleKey, WidgetStyleType });
						}
					}
				}
			}
			return true; // keep iterating
		});
	}

	bool FTraitRegistry::FindBrushStyle(const FSlateBrush* Brush, FName& OutStyleSet, FName& OutStyleKey, FName& OutWidgetStyleType) const
	{
		if (!Brush)
		{
			return false;
		}

		EnsureStyleIndex();

		if (const FBrushStyleInfo* Found = BrushStyleIndex.Find(Brush))
		{
			OutStyleSet = Found->StyleSet;
			OutStyleKey = Found->StyleKey;
			OutWidgetStyleType = Found->WidgetStyleType;
			return true;
		}
		return false;
	}

	void FTraitRegistry::InvalidateStyleIndex()
	{
		bStyleIndexBuilt = false;
		BrushStyleIndex.Reset();
	}

	void FTraitRegistry::RegisterBuiltins()
	{
		using namespace Traits;

		// SWidget is the root declared widget class, so this runs for every widget, covering the generic data
		// tied to no concrete type: tags, the class chain and the tooltip. One base extractor keeps that to a
		// single hierarchy walk per widget.
		RegisterBase<SWidget>([](const SWidget& Widget, FTraitOutput& Out)
		{
			// Joined into one value, so `tag(x)` matches a widget carrying any tag containing x.
			{
				TArray<FString> Tags;
				for (const TSharedRef<FTagMetaData>& TagData : Widget.GetAllMetaData<FTagMetaData>())
				{
					if (!TagData->Tag.IsNone())
					{
						Tags.Add(TagData->Tag.ToString());
					}
				}
				if (!Tags.IsEmpty())
				{
					Out.Emplace(Meta::Tag, FString::Join(Tags, Meta::MultiValueSeparator));
				}
			}

			// The concrete type plus each declared superclass, so `isa(SImage)` matches it and every subclass.
			// The concrete type is seeded first, since only SLATE_DECLARE_WIDGET types appear in the chain.
			{
				TArray<FString> Chain;
				Chain.Add(Widget.GetType().ToString());
				for (const FSlateWidgetClassData* ClassData = &Widget.GetWidgetClass(); ClassData != nullptr; ClassData = ClassData->GetParentClass())
				{
					// The internal root sentinel, not a real widget type. Stopping at it, by identity against
					// its singleton, ends the chain at SWidget.
					if (ClassData->GetWidgetType() == FSlateControlledConstruction::StaticWidgetClass().GetWidgetType())
					{
						break;
					}

					const FString TypeName = ClassData->GetWidgetType().ToString();
					if (!Chain.Contains(TypeName))
					{
						Chain.Add(TypeName);
					}
				}
				Out.Emplace(Meta::IsA, FString::Join(Chain, Meta::MultiValueSeparator));
			}

			// The type is recorded whenever a tooltip exists, the text only where a direct accessor is
			// available. Rich and custom tooltips are recorded by type alone, never walked for text, so
			// ingest stays cheap. GetToolTip is non-const but only reads metadata, so this cast mutates
			// nothing, and the accessors below return already-built widgets.
			{
				static const FLazyName NAME_SToolTip = "SToolTip";
				if (const TSharedPtr<IToolTip> ToolTip = const_cast<SWidget&>(Widget).GetToolTip())
				{
					if (!ToolTip->IsEmpty())
					{
						Out.Emplace(Meta::TooltipType, ToolTip->GetContentWidget()->GetType().ToString());

						// A plain text tooltip carries its text on the SToolTip itself, an O(1) accessor with
						// no child walk. Classes whose text lives elsewhere are covered by extractors the
						// owning module registers against this same key (see WidgetFinderEditor).
						const TSharedRef<SWidget> ToolTipWidget = ToolTip->AsWidget();
						if (ToolTipWidget->GetType() == NAME_SToolTip)
						{
							const FText TooltipText = static_cast<SToolTip&>(ToolTipWidget.Get()).GetTextTooltip();
							if (!TooltipText.IsEmpty())
							{
								Out.Emplace(Meta::TooltipText, TooltipText.ToString());
							}
						}
					}
				}
			}
		});

		// Text widgets.
		// SEditableTextBox and SMultiLineEditableTextBox do not use SLATE_DECLARE_WIDGET so register by name instead of widget type
		Register(TEXT("SEditableTextBox"), [](const SWidget& Widget, FTraitOutput& Out)
		{
			const SEditableTextBox& Typed = static_cast<const SEditableTextBox&>(Widget);
			EmitText(Typed.GetText(), Typed.IsPassword(), Out);
		});

		// No password mode on the multi-line box.
		Register(TEXT("SMultiLineEditableTextBox"), [](const SWidget& Widget, FTraitOutput& Out)
		{
			const SMultiLineEditableTextBox& Typed = static_cast<const SMultiLineEditableTextBox&>(Widget);
			EmitText(Typed.GetText(), /*bIsPassword*/ false, Out);
		});

		// The inner widget of a password box is one too, so it masks as well or the box's mask is pointless.
		Register<SEditableText>([](const SEditableText& Typed, FTraitOutput& Out)
		{
			EmitText(Typed.GetText(), Typed.IsTextPassword(), Out);
		});

		Register<STextBlock>([](const STextBlock& Typed, FTraitOutput& Out)
		{
			EmitText(Typed.GetText(), /*bIsPassword*/ false, Out);
		});

		// Buttons and toggles: their interactive state.
		Register<SButton>([](const SButton& Typed, FTraitOutput& Out)
		{
			Out.Emplace(Meta::Pressed, Typed.IsPressed() ? TEXT("true") : TEXT("false"));
		});

		Register<SCheckBox>([](const SCheckBox& Typed, FTraitOutput& Out)
		{
			Out.Emplace(Meta::Checked, CheckStateToString(Typed.GetCheckedState()));
		});

		// Report realized child widgets of lists, trees and tiles through their shared non-templated base.
		RegisterBase<STableViewBase>([](const STableViewBase& Typed, FTraitOutput& Out)
		{
			Out.Emplace(Meta::RowCount, FString::FromInt(Typed.GetNumGeneratedChildren()));
		});

		// Icons and brushes, so widgets are searchable by icon or color. One base-type extractor covers SImage
		// and every subclass.
		RegisterBase<SImage>([](const SImage& Typed, FTraitOutput& Out)
		{
			EmitBrushMeta(Typed.GetImage(), Out);
			Out.Emplace(Meta::Color, ColorToString(Typed.GetColorAndOpacity()));
		});

		// SLayeredImage adds overlay layers on top of the base image covered above. Layer 0 is that base, so
		// start at 1, and namespace the keys per layer to avoid collisions. Another without SLATE_DECLARE_WIDGET macro.
		Register(TEXT("SLayeredImage"), [](const SWidget& Widget, FTraitOutput& Out)
		{
			const SLayeredImage& Typed = static_cast<const SLayeredImage&>(Widget);

			// Stored as the engine reports it, base image included, so layernum counts the layer indices the
			// brush terms address: layernum(3) means brushname(V, 0..2). The loop starts at 1 because the
			// SImage extractor above already emitted layer 0.
			const int32 NumLayers = Typed.GetNumLayers();
			Out.Emplace(Meta::LayerNum, FString::FromInt(NumLayers));
			for (int32 LayerIndex = 1; LayerIndex < NumLayers; ++LayerIndex)
			{
				EmitBrushMeta(Typed.GetLayerBrush(LayerIndex), Out, LayerIndex);
			}
		});

		// A base-type extractor, as SImage is: SButton, SDockTab, SEditableTextBox and the rest draw their
		// state through SBorder's own border image, so an exact-type match would have left every one of them
		// with no brush at all. A button's brush is its FButtonStyle sub-brush, which is what resolves
		// styletype(ButtonStyle).
		RegisterBase<SBorder>([](const SBorder& Typed, FTraitOutput& Out)
		{
			EmitBrushMeta(Typed.GetBorderImage(), Out);
			Out.Emplace(Meta::Color, ColorToString(Typed.GetBorderBackgroundColor()));
		});
	}
}
