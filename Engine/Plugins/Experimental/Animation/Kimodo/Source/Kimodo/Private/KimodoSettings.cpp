// Copyright Epic Games, Inc. All Rights Reserved.
// Use of this file is governed by the Unreal Engine End User License Agreement in LICENSE.txt (https://www.unrealengine.com/eula), unless a custom license from Epic governs your use.

#include "KimodoSettings.h"
#include "AnimGenOfflineLog.h"
#include "AnimGenOfflineModule.h"
#include "Editor.h"
#include "Framework/Text/ISlateRun.h"
#include "Framework/Text/ITextDecorator.h"
#include "Framework/Text/RichTextLayoutMarshaller.h"
#include "Framework/Text/SlateHyperlinkRun.h"
#include "Framework/Text/SlateTextRun.h"
#include "Framework/Text/TextDecorators.h"
#include "HAL/FileManager.h"
#include "HAL/PlatformProcess.h"
#include "HAL/PlatformTime.h"
#include "Internationalization/Regex.h"
#include "Logging/StructuredLog.h"
#include "Misc/ConfigCacheIni.h"
#include "Scripting/KimodoWorkerShutdown.h"
#include "Styling/AppStyle.h"
#include "Styling/CoreStyle.h"
#include "Widgets/SBoxPanel.h"
#include "Widgets/SWindow.h"
#include "Widgets/Input/SButton.h"
#include "Widgets/Input/SMultiLineEditableTextBox.h"
#include "Widgets/Layout/SBorder.h"
#include "Widgets/Layout/SScrollBox.h"

#define LOCTEXT_NAMESPACE "Kimodo"

FText UKimodoSettings::GetSectionText() const
{
	return NSLOCTEXT("Kimodo", "KimodoSettingsName", "Kimodo");
}

FText UKimodoSettings::GetSectionDescription() const
{
	return NSLOCTEXT("Kimodo", "KimodoSettingsDescription",
		"Per-user settings for the Kimodo motion generation plugin.");
}

void UKimodoSettings::PostEditChangeProperty(FPropertyChangedEvent& PropertyChangedEvent)
{
	Super::PostEditChangeProperty(PropertyChangedEvent);

	// Only the user settings react to a change, and the settings a running test put in their place.
	// Another instance is a copy a change is tried on.
	const bool bIsUserSettings = HasAnyFlags(RF_ClassDefaultObject);
	if (!bIsUserSettings && !UE::Kimodo::Scripting::IsTestSettingsObject(*this))
	{
		return;
	}

	// UDeveloperSettings does not save on a property change, so the value is saved here. Python reads the CDO at use time.
	// The settings of a test are not saved, because saving an instance writes its values over the user settings.
	if (bIsUserSettings)
	{
		SaveConfig();
	}

	// The worker fixes device and dtype when it loads, so a resident model no longer matches these
	// settings. Only these three strand memory, which is why the token and the timeouts are excluded.
	const FName ChangedProperty = PropertyChangedEvent.GetPropertyName();
	const bool bAffectsResidentModel =
		ChangedProperty == GET_MEMBER_NAME_CHECKED(UKimodoSettings, ModelPlacement)
		|| ChangedProperty == GET_MEMBER_NAME_CHECKED(UKimodoSettings, TextEncoderPlacement)
		|| ChangedProperty == GET_MEMBER_NAME_CHECKED(UKimodoSettings, TextEncoderPrecision);

	// A script tool that changes these settings stops the workers itself before it applies the change.
	if (!bAffectsResidentModel || UE::Kimodo::Scripting::IsApplyingScriptedSettings())
	{
		return;
	}

	// Drop the worker now so a cheaper precision or placement frees its memory at once. Every queued and running generation
	// is canceled with it, because a queued one would start the worker again and the new settings outdate them anyway.
	UE_LOGFMT(LogAnimGenOffline, Display,
		"Kimodo: {Property} changed, so every generation is canceled and the inference worker is shutting down. "
		"The next generation relaunches it and reloads the model with the new configuration.",
		("Property", ChangedProperty));
	UE::Kimodo::Scripting::ShutdownWorkersAndGenerations();
}

void UKimodoSettings::PostInitProperties()
{
	Super::PostInitProperties();

	if (!HasAnyFlags(RF_ClassDefaultObject) || GConfig == nullptr)
	{
		return;
	}

	// ModelPlacement replaced the Device enum. A saved legacy value maps over once, with a saved new
	// key winning. The retired text encoder bool is deliberately not migrated: SaveConfig persisted
	// its default for everyone, indistinguishable from a choice, and migrating it would override the
	// new TextEncoderPlacement default. File and section both derive from the object so the pair
	// keeps describing this class's own storage.
	const FString IniFileName = GetConfigFilename(this);
	const FString SectionName = GetClass()->GetPathName();

	FString LegacyDevice;
	if (GConfig->GetString(*SectionName, TEXT("Device"), LegacyDevice, IniFileName))
	{
		FString NewKeyValue;
		if (!GConfig->GetString(*SectionName, TEXT("ModelPlacement"), NewKeyValue, IniFileName))
		{
			ModelPlacement = LegacyDevice.EndsWith(TEXT("Cpu")) ? EKimodoModelPlacement::Cpu : EKimodoModelPlacement::Gpu;
			GConfig->SetString(*SectionName, TEXT("ModelPlacement"),
				ModelPlacement == EKimodoModelPlacement::Cpu ? TEXT("Cpu") : TEXT("Gpu"), IniFileName);
		}

		// The retired key is consumed either way, so the mapping does not re-fire from this ini once
		// the flush lands. A lower config layer resupplying the key or an unwritable ini re-runs the
		// mapping on a later load, benign since a persisted ModelPlacement then wins the guard above.
		GConfig->RemoveKey(*SectionName, TEXT("Device"), IniFileName);
		GConfig->Flush(false, IniFileName);
	}
}

namespace
{
	// Bold text decorator. Renders <b>...</> rich-text runs with a Bold variant of the base style,
	// so ShowErrorDialog can emphasize **bold** (markdown, converted below) message parts.
	class FKimodoBoldTextDecorator : public ITextDecorator
	{
	public:
		static TSharedRef<FKimodoBoldTextDecorator> Create(const FTextBlockStyle& InBaseStyle)
		{
			return MakeShared<FKimodoBoldTextDecorator>(InBaseStyle);
		}

		explicit FKimodoBoldTextDecorator(const FTextBlockStyle& InBaseStyle)
			: BoldStyle(InBaseStyle)
		{
			// Swap the typeface to "Bold". UE's stock Roboto ships a Bold face under that name,
			// so this works without any project-side font setup.
			FSlateFontInfo BoldFont = BoldStyle.Font;
			BoldFont.TypefaceFontName = FName(TEXT("Bold"));
			BoldStyle.SetFont(BoldFont);
		}

		virtual bool Supports(const FTextRunParseResults& RunParseResult, const FString& Text) const override
		{
			return RunParseResult.Name == TEXT("b");
		}

		virtual TSharedRef<ISlateRun> Create(const TSharedRef<FTextLayout>& TextLayout,
		                                     const FTextRunParseResults& RunParseResult, const FString& OriginalText,
		                                     const TSharedRef<FString>& InOutModelText, const ISlateStyle* Style) override
		{
			const int32 ContentBegin = RunParseResult.ContentRange.BeginIndex;
			const int32 ContentEnd = RunParseResult.ContentRange.EndIndex;

			const int32 ModelStart = InOutModelText->Len();
			*InOutModelText += OriginalText.Mid(ContentBegin, ContentEnd - ContentBegin);
			const FTextRange Range(ModelStart, InOutModelText->Len());

			return FSlateTextRun::Create(FRunInfo(RunParseResult.Name), InOutModelText, BoldStyle, Range);
		}

	private:
		FTextBlockStyle BoldStyle;
	};

	// Convert markdown **text** to <b>text</> rich-text markup. Markdown keeps the Python source
	// readable. Unmatched ** pairs are closed defensively so the marshaller never sees a stray tag.
	FString ConvertMarkdownBoldToMarkup(const FString& Body)
	{
		FString Output;
		Output.Reserve(Body.Len());
		bool bInBold = false;
		int32 Index = 0;
		while (Index < Body.Len())
		{
			if (Index + 1 < Body.Len() && Body[Index] == TEXT('*') && Body[Index + 1] == TEXT('*'))
			{
				Output.Append(bInBold ? TEXT("</>") : TEXT("<b>"));
				bInBold = !bInBold;
				Index += 2;
			}
			else
			{
				Output.AppendChar(Body[Index]);
				++Index;
			}
		}
		if (bInBold)
		{
			Output.Append(TEXT("</>"));
		}
		return Output;
	}

	// Replace `<`, `>`, `&` and `"` with XML entities so the rich-text marshaller does not parse
	// incidental punctuation in the message body as markup, or close an href attribute early.
	FString EscapeForRichTextMarkup(const FString& Body)
	{
		FString Escaped;
		Escaped.Reserve(Body.Len());
		for (const TCHAR Ch : Body)
		{
			if (Ch == TEXT('&'))
			{
				Escaped.Append(TEXT("&amp;"));
			}
			else if (Ch == TEXT('<'))
			{
				Escaped.Append(TEXT("&lt;"));
			}
			else if (Ch == TEXT('>'))
			{
				Escaped.Append(TEXT("&gt;"));
			}
			else if (Ch == TEXT('"'))
			{
				Escaped.Append(TEXT("&quot;"));
			}
			else
			{
				Escaped.AppendChar(Ch);
			}
		}
		return Escaped;
	}

	// Emit rich-text markup for the FRichTextLayoutMarshaller: prose is XML-escaped and **bold**
	// converted. Each URL is wrapped in <a id="browser" href="...">, trailing punctuation trimmed.
	FString BuildRichTextMarkup(const FString& Body)
	{
		const FRegexPattern Pattern(TEXT("https?://[^\\s)]+"));
		FRegexMatcher Matcher(Pattern, Body);

		FString Output;
		Output.Reserve(Body.Len() + 64);

		int32 LastEnd = 0;
		while (Matcher.FindNext())
		{
			const int32 MatchBegin = Matcher.GetMatchBeginning();
			const int32 MatchEnd = Matcher.GetMatchEnding();
			FString Url = Body.Mid(MatchBegin, MatchEnd - MatchBegin);

			int32 TrimCount = 0;
			while (Url.Len() > 0)
			{
				const TCHAR Last = Url[Url.Len() - 1];
				if (Last == TEXT('.') || Last == TEXT(',') || Last == TEXT(';')
					|| Last == TEXT(':') || Last == TEXT('\'') || Last == TEXT('"'))
				{
					Url.LeftChopInline(1, EAllowShrinking::No);
					++TrimCount;
					continue;
				}
				break;
			}
			const int32 EffectiveMatchEnd = MatchEnd - TrimCount;

			// Prose before the URL: escape, then bold-convert. Order matters because the markdown
			// conversion injects literal <b>/</> that the escape pass would otherwise mangle.
			Output.Append(ConvertMarkdownBoldToMarkup(
				EscapeForRichTextMarkup(Body.Mid(LastEnd, MatchBegin - LastEnd))));

			// URL as a hyperlink. URLs can contain &, =, ?, so escape for a correct href attribute.
			const FString EscapedUrl = EscapeForRichTextMarkup(Url);
			Output.Append(FString::Printf(
				TEXT("<a id=\"browser\" href=\"%s\">%s</>"),
				*EscapedUrl, *EscapedUrl));

			LastEnd = EffectiveMatchEnd;
		}

		// Tail prose (or the whole body if there were no URLs).
		Output.Append(ConvertMarkdownBoldToMarkup(
			EscapeForRichTextMarkup(Body.Mid(LastEnd))));
		return Output;
	}
}

void UKimodoSettings::ShowErrorDialog(const FText& Title, const FText& Message)
{
	if (!GEditor)
	{
		// Commandlet / cooker / headless contexts: there is no Slate
		// application to host a window, so fall back to the log.
		UE_LOGFMT(LogAnimGenOffline, Error,
			"{Title}: {Message}", Title.ToString(), Message.ToString());
		return;
	}

	// Build a rich-text marshaller with inline decorators for hyperlinks and bold text. It parses
	// the markup from BuildRichTextMarkup into runs in a single SMultiLineEditableTextBox.
	TSharedRef<FRichTextLayoutMarshaller> Marshaller = FRichTextLayoutMarshaller::Create(
		TArray<TSharedRef<ITextDecorator>>(),
		&FCoreStyle::Get());

	Marshaller->AppendInlineDecorator(FHyperlinkDecorator::Create(
		TEXT("browser"),
		FSlateHyperlinkRun::FOnClick::CreateLambda([](const FSlateHyperlinkRun::FMetadata& Metadata)
			{
				const FString* Url = Metadata.Find(TEXT("href"));
				if (Url && !Url->IsEmpty())
				{
					FPlatformProcess::LaunchURL(**Url, nullptr, nullptr);
				}
			})));

	// Bold runs render with the body's base style upgraded to the Bold typeface. Resolving the
	// base style here lets the bold weight track whatever style the editor is using.
	const FTextBlockStyle BoldBaseStyle = FAppStyle::Get().GetWidgetStyle<FTextBlockStyle>(TEXT("NormalText"));
	Marshaller->AppendInlineDecorator(FKimodoBoldTextDecorator::Create(BoldBaseStyle));

	const FString WrappedBody = BuildRichTextMarkup(Message.ToString());

	TSharedRef<SWindow> Window = SNew(SWindow)
		.Title(Title)
		.SizingRule(ESizingRule::UserSized)
		.ClientSize(FVector2D(720, 320))
		.SupportsMaximize(false)
		.SupportsMinimize(false);

	TSharedRef<SVerticalBox> ContentBox = SNew(SVerticalBox);

	// Strip the editable-text-box's background brushes so it blends into the dialog instead of
	// looking like an input field. The modal dialog keeps this stack style alive through Construct.
	const FSlateBrush* const NoBrush = FAppStyle::GetNoBrush();
	FEditableTextBoxStyle TransparentTextBoxStyle = FAppStyle::Get().GetWidgetStyle<FEditableTextBoxStyle>(TEXT("NormalEditableTextBox"));
	TransparentTextBoxStyle
		.SetBackgroundImageNormal(*NoBrush)
		.SetBackgroundImageHovered(*NoBrush)
		.SetBackgroundImageFocused(*NoBrush)
		.SetBackgroundImageReadOnly(*NoBrush);

	// Selectable, clickable body. The Marshaller turns injected <a id="browser"> tags into inline
	// hyperlinks while the surrounding text stays selectable. SScrollBox handles long messages.
	ContentBox->AddSlot()
	          .FillHeight(1.0f)
	          .Padding(0.0f)
	[
		SNew(SScrollBox)
		+ SScrollBox::Slot()
		[
			SNew(SMultiLineEditableTextBox)
			.Style(&TransparentTextBoxStyle)
			.Text(FText::FromString(WrappedBody))
			.IsReadOnly(true)
			.AllowMultiLine(true)
			.AutoWrapText(true)
			.Marshaller(Marshaller)
		]
	];

	// Capture by weak ptr so the OK lambda does not extend the window's
	// lifetime past the modal dismiss.
	TWeakPtr<SWindow> WindowWeak = Window;
	ContentBox->AddSlot()
	          .AutoHeight()
	          .HAlign(HAlign_Right)
	          .Padding(FMargin(8.0f, 2.0f, 8.0f, 8.0f))
	[
		SNew(SButton)
		.Text(LOCTEXT("KimodoErrorDialogOK", "OK"))
		.OnClicked_Lambda([WindowWeak]()
			{
				if (TSharedPtr<SWindow> Pinned = WindowWeak.Pin())
				{
					Pinned->RequestDestroyWindow();
				}
				return FReply::Handled();
			})
	];

	Window->SetContent(
		SNew(SBorder)
		.Padding(4.0f)
		[
			ContentBox
		]);

	GEditor->EditorAddModalWindow(Window);
}

namespace
{
	// Rounded driver-reserved encoder footprints, including allocator pools.
	constexpr uint64 KimodoBf16TextEncoderGB = 16;
	constexpr uint64 KimodoFp32TextEncoderGB = 32;
	constexpr uint64 KimodoNf4TextEncoderGB = 6;

	// Memo of the recursive cache walk with the time it was taken, so repeatedly opening the Tools
	// menu does not re-stat a multi-GB tree. A negative time means nothing is memoized.
	constexpr double KimodoCacheSizeMemoSeconds = 5.0;
	uint64 GTextEncoderCacheBytesMemo = 0;
	double GTextEncoderCacheMemoTimeSeconds = -1.0;

#if WITH_DEV_AUTOMATION_TESTS
	// The directory a test put in place of the text encoder cache, or empty for the real one.
	FString GTextEncoderCacheDirOverride;
#endif

	// Sums every file underneath the directory, or 0 when it does not exist.
	uint64 SumDirectorySizeBytes(const FString& Directory)
	{
		if (!IFileManager::Get().DirectoryExists(*Directory))
		{
			return 0;
		}

		uint64 TotalBytes = 0;
		IFileManager::Get().IterateDirectoryStatRecursively(*Directory,
			[&TotalBytes](const TCHAR* /*FilenameOrDirectory*/, const FFileStatData& StatData)
			{
				if (!StatData.bIsDirectory && StatData.FileSize > 0)
				{
					TotalBytes += static_cast<uint64>(StatData.FileSize);
				}
				return true;
			});
		return TotalBytes;
	}
}

uint64 UKimodoSettings::GetTextEncoderFootprintGB(EKimodoTextEncoderPrecision Precision, bool bFullPrecisionLoadsFp32)
{
	// Quantizing also drops the fp32 upcast, because the dtype then only covers the token embeddings
	// and the norms, so a quantized CPU encode costs the same as a GPU one.
	switch (Precision)
	{
	case EKimodoTextEncoderPrecision::Nf4:
		return KimodoNf4TextEncoderGB;
	case EKimodoTextEncoderPrecision::Full:
	default:
		return bFullPrecisionLoadsFp32 ? KimodoFp32TextEncoderGB : KimodoBf16TextEncoderGB;
	}
}

FText UKimodoSettings::GetTextEncoderPrecisionDisplayText(EKimodoTextEncoderPrecision Precision)
{
	switch (Precision)
	{
	case EKimodoTextEncoderPrecision::Nf4:
		return LOCTEXT("KimodoPrecisionNf4", "4 bit");
	case EKimodoTextEncoderPrecision::Full:
	default:
		return LOCTEXT("KimodoPrecisionFull", "full precision");
	}
}

#if WITH_DEV_AUTOMATION_TESTS
void UKimodoSettings::SetTextEncoderCacheDirOverrideForTests(const FString& CacheDir)
{
	GTextEncoderCacheDirOverride = CacheDir;
	GTextEncoderCacheMemoTimeSeconds = -1.0;
}
#endif

FString UKimodoSettings::GetTextEncoderCacheDir()
{
#if WITH_DEV_AUTOMATION_TESTS
	if (!GTextEncoderCacheDirOverride.IsEmpty())
	{
		return GTextEncoderCacheDirOverride;
	}
#endif
	return UE::AnimGenOffline::FAnimGenOfflineModule::GetWorkerDerivedDataDir(
		TEXT("KimodoTextEncoderCache"));
}

uint64 UKimodoSettings::GetTextEncoderCacheSizeBytes()
{
	// Sums every configuration cached underneath, which is what the menu offers to reclaim. The walk
	// is recursive over a tree that can be several GB, so a short memo covers repeated menu opens.
	const double NowSeconds = FPlatformTime::Seconds();
	if (GTextEncoderCacheMemoTimeSeconds >= 0.0
		&& NowSeconds - GTextEncoderCacheMemoTimeSeconds < KimodoCacheSizeMemoSeconds)
	{
		return GTextEncoderCacheBytesMemo;
	}

	GTextEncoderCacheBytesMemo = SumDirectorySizeBytes(GetTextEncoderCacheDir());
	GTextEncoderCacheMemoTimeSeconds = NowSeconds;
	return GTextEncoderCacheBytesMemo;
}

FText UKimodoSettings::GetTextEncoderCacheSizeText(uint64 CacheSizeBytes)
{
	FNumberFormattingOptions SizeFormat;
	SizeFormat.MinimumFractionalDigits = 2;
	SizeFormat.MaximumFractionalDigits = 2;
	return FText::AsMemory(CacheSizeBytes, &SizeFormat);
}

void UKimodoSettings::ClearTextEncoderCache()
{
	// A resident worker can hold the cached weight file open, so the workers stop first. The queue is canceled with them,
	// so no queued generation starts a worker that rebuilds the cache right after it was deleted.
	UE::Kimodo::Scripting::ShutdownWorkersAndGenerations();
	DeleteTextEncoderCache();
}

bool UKimodoSettings::DeleteTextEncoderCache()
{
	const FString CacheDir = GetTextEncoderCacheDir();
	const uint64 FreedBytes = SumDirectorySizeBytes(CacheDir);
	const bool bDeleted = IFileManager::Get().DeleteDirectory(*CacheDir, /*RequireExists*/ false, /*Tree*/ true);
	GTextEncoderCacheMemoTimeSeconds = -1.0;
	if (!bDeleted)
	{
		LOG_ANIMGENOFFLINE(Warning, TEXT("Could not delete the Kimodo text encoder cache at %s."),
			*CacheDir);
		return false;
	}

	LOG_ANIMGENOFFLINE(Display, TEXT("Cleared the Kimodo text encoder cache at %s, freeing %s. ")
		TEXT("The next generation rebuilds it once."), *CacheDir,
		*GetTextEncoderCacheSizeText(FreedBytes).ToString());
	return true;
}

#undef LOCTEXT_NAMESPACE
