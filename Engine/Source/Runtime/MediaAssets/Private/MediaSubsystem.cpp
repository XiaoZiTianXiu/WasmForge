// Copyright Epic Games, Inc. All Rights Reserved.
// Use of this file is governed by the Unreal Engine End User License Agreement in LICENSE.txt (https://www.unrealengine.com/eula), unless a custom license from Epic governs your use.

#include "MediaSubsystem.h"

#include "CanvasItem.h"
#include "CanvasTypes.h"
#include "Engine/Engine.h"
#include "Engine/Font.h"
#include "GameFramework/Actor.h"
#include "HAL/PlatformProperties.h"
#include "IMediaModule.h"
#include "IMediaOptions.h"
#include "IMediaPlayerFactory.h"
#include "Kismet/KismetSystemLibrary.h"
#include "MediaHelpers.h"
#include "MediaPlayer.h"
#include "MediaPlayerPlaybackInfo.h"
#include "MediaPlayerFacade.h"
#include "MediaSource.h"
#include "Misc/CoreDelegates.h"
#include "Misc/Paths.h"
#include "Modules/ModuleManager.h"
#include "Templates/Function.h"
#include "UObject/Class.h"
#include "UObject/Package.h"
#include "UObject/UObjectIterator.h"
#include "UnrealClient.h"

#include UE_INLINE_GENERATED_CPP_BY_NAME(MediaSubsystem)

#define LOCTEXT_NAMESPACE "MediaSubsystem"


namespace UE::MediaAssets::Private
{
	static const IMediaModule* GetMediaModuleOrRaise()
	{
		const IMediaModule* MediaModule = FModuleManager::LoadModulePtr<IMediaModule>("Media");
		if (!MediaModule)
		{
			UKismetSystemLibrary::RaiseScriptError(TEXT("The Media module is not loaded."));
		}
		return MediaModule;
	}

	static FMediaPlayerProbeResult Probe(const IMediaModule& MediaModule, const FString& Url, const IMediaOptions* Options)
	{
		FMediaPlayerProbeResult Result;
		Result.Url = Url;
		Result.DesiredPlayerName = Options ? Options->GetDesiredPlayerName() : NAME_None;

		for (MediaUtils::FMediaPlayerFactoryPlayability& Ranked : MediaUtils::RankPlayerFactories(MediaModule, Url, Options, true))
		{
			FMediaPlayerPluginPlayability& Playability = Result.Plugins.Emplace_GetRef();
			Playability.PlayerName = Ranked.Factory->GetPlayerName();
			Playability.bSupportsRunningPlatform = Ranked.bSupportsRunningPlatform;
			Playability.ConfidenceScore = Ranked.ConfidenceScore;
			Playability.Warnings = MoveTemp(Ranked.Warnings);
			Playability.Errors = MoveTemp(Ranked.Errors);
		}

		// Same choice as an open: a requested player is used as is, otherwise the best candidate that can play the URL.
		if (!Result.DesiredPlayerName.IsNone())
		{
			if (MediaModule.GetPlayerFactory(Result.DesiredPlayerName))
			{
				Result.SelectedPlayerName = Result.DesiredPlayerName;
			}
		}
		else if (!Result.Plugins.IsEmpty() && Result.Plugins[0].ConfidenceScore > 0)
		{
			Result.SelectedPlayerName = Result.Plugins[0].PlayerName;
		}

		return Result;
	}

#if !UE_BUILD_SHIPPING
	static const TCHAR* StatMediaPlayersName = TEXT("STAT_MediaPlayers");

	/** The file name a media URL ends with, without the parts that can carry credentials: the query, fragment and user info. */
	static FString GetMediaDisplayName(const FString& Url)
	{
		int32 QueryStart = INDEX_NONE;
		FString Path = Url.FindChar(TEXT('?'), QueryStart) ? Url.Left(QueryStart) : Url;
		int32 FragmentStart = INDEX_NONE;
		if (Path.FindChar(TEXT('#'), FragmentStart))
		{
			Path.LeftInline(FragmentStart);
		}

		const int32 SchemeEnd = Path.Find(TEXT("://"));
		if (SchemeEnd != INDEX_NONE)
		{
			const int32 AuthorityStart = SchemeEnd + 3;
			const int32 AuthorityEnd = Path.Find(TEXT("/"), ESearchCase::CaseSensitive, ESearchDir::FromStart, AuthorityStart);
			const int32 UserInfoEnd = Path.Find(TEXT("@"), ESearchCase::CaseSensitive, ESearchDir::FromStart, AuthorityStart);
			if (UserInfoEnd != INDEX_NONE && (AuthorityEnd == INDEX_NONE || UserInfoEnd < AuthorityEnd))
			{
				Path.RemoveAt(AuthorityStart, UserInfoEnd + 1 - AuthorityStart);
			}
		}

		// A URL can end with its last path segment followed by a slash, ex: rtsp://host/stream/.
		while (Path.EndsWith(TEXT("/")) || Path.EndsWith(TEXT("\\")))
		{
			Path.LeftChopInline(1);
		}
		return FPaths::GetCleanFilename(Path);
	}

	/** The owning actor names a media player best: the players created by components all have the same generic name. */
	static FString GetMediaPlayerDisplayName(const UMediaPlayer& MediaPlayer)
	{
		if (const AActor* Owner = MediaPlayer.GetTypedOuter<AActor>())
		{
#if WITH_EDITOR
			// Without creating a label: that would change the actor, and what is bound to its label, ex: in Sequencer.
			const FString& Label = Owner->GetActorLabel(false);
			return Label.IsEmpty() ? Owner->GetName() : Label;
#else
			return Owner->GetName();
#endif
		}
		const UObject* Outer = MediaPlayer.GetOuter();
		return (Outer && !Outer->IsA<UPackage>()) ? FString::Printf(TEXT("%s.%s"), *Outer->GetName(), *MediaPlayer.GetName()) : MediaPlayer.GetName();
	}

	static FLinearColor GetStatusColor(EMediaPlaybackInfoStatus Status)
	{
		switch (Status)
		{
		case EMediaPlaybackInfoStatus::Warning:
			return FLinearColor::Yellow;
		case EMediaPlaybackInfoStatus::Error:
			return FLinearColor::Red;
		default:
			return FLinearColor::Green;
		}
	}

	/** Keeps a long value, ex: a file name, from pushing the rest of the table off screen. */
	static FString FitCell(const FString& InValue, int32 InMaxLength = 28)
	{
		return (InValue.Len() > InMaxLength) ? InValue.Left(InMaxLength - 3) + TEXT("...") : InValue;
	}

	/** An estimate only: text is drawn at the DPI-scaled font size, which can come out wider than measured here. */
	static int32 MeasureText(const UFont* Font, const FString& InText)
	{
		int32 Width = 0;
		int32 Height = 0;
		StringSize(Font, Width, Height, InText);
		return Width;
	}

	/** Draws a shadowed string like FCanvas::DrawShadowedString, and returns the width it drew, in canvas units. */
	static int32 DrawText(FCanvas* Canvas, int32 X, int32 Y, const FString& InText, const UFont* Font, const FLinearColor& Color)
	{
		FCanvasTextStringViewItem TextItem(FVector2D(X, Y), InText, Font, Color);
		if (Font->ImportOptions.bUseDistanceFieldAlpha)
		{
			TextItem.BlendMode = SE_BLEND_MaskedDistanceFieldShadowed;
		}
		else
		{
			TextItem.EnableShadow(FLinearColor::Black);
		}
		Canvas->DrawItem(TextItem);

		// Runtime fonts report the drawn size in pixels, at the DPI-scaled font size.
		const double DrawnWidth = (Font->FontCacheType == EFontCacheType::Runtime) ? TextItem.DrawnSize.X / Canvas->GetDPIScale() : TextItem.DrawnSize.X;
		return FMath::CeilToInt(DrawnWidth);
	}

	/** One media player with media open: a row of the stat MediaPlayers table. */
	struct FStatMediaPlayer
	{
		FString Name;
		FString Media;
		TArray<FMediaPlaybackInfoSection> PlaybackInfo;
	};

	/** A playback info row, identified by its section and label: a column of the stat MediaPlayers table. */
	struct FStatColumn
	{
		FString Section;
		FString Label;
	};

	static const FMediaPlaybackInfoRow* FindPlaybackInfoRow(const TArray<FMediaPlaybackInfoSection>& PlaybackInfo, const FStatColumn& Column)
	{
		for (const FMediaPlaybackInfoSection& Section : PlaybackInfo)
		{
			// A player plugin can add a section with the same title as a common one, so keep looking past a section without the row.
			if (Section.Title == Column.Section)
			{
				if (const FMediaPlaybackInfoRow* Row = Section.Rows.FindByPredicate([&Column](const FMediaPlaybackInfoRow& Row) { return Row.Label == Column.Label; }))
				{
					return Row;
				}
			}
		}
		return nullptr;
	}

	/**
	 * A column for every row any player reports, grouped by section. Within a section, a column that only some players
	 * report goes after the column those players report before it, so each player's rows keep their order.
	 */
	static TArray<FStatColumn> GetStatColumns(const TArray<FStatMediaPlayer>& Players)
	{
		TArray<FString> Sections;
		for (const FStatMediaPlayer& Player : Players)
		{
			for (const FMediaPlaybackInfoSection& Section : Player.PlaybackInfo)
			{
				Sections.AddUnique(Section.Title);
			}
		}

		TArray<FStatColumn> Columns;
		for (const FString& SectionTitle : Sections)
		{
			const int32 SectionStart = Columns.Num();
			for (const FStatMediaPlayer& Player : Players)
			{
				for (const FMediaPlaybackInfoSection& Section : Player.PlaybackInfo)
				{
					if (Section.Title != SectionTitle)
					{
						continue;
					}
					int32 InsertIndex = SectionStart;
					for (const FMediaPlaybackInfoRow& Row : Section.Rows)
					{
						int32 ColumnIndex = INDEX_NONE;
						for (int32 Index = SectionStart; Index < Columns.Num(); ++Index)
						{
							if (Columns[Index].Label == Row.Label)
							{
								ColumnIndex = Index;
								break;
							}
						}
						if (ColumnIndex == INDEX_NONE)
						{
							ColumnIndex = Columns.Insert({ SectionTitle, Row.Label }, InsertIndex);
						}
						InsertIndex = ColumnIndex + 1;
					}
				}
			}
		}
		return Columns;
	}

	/** The media players of one player plugin: a table of the stat MediaPlayers overlay. */
	struct FStatTable
	{
		FName Plugin;
		TArray<FStatMediaPlayer> Players;
	};

	/**
	 * Draws one player plugin's table: a title bar with the plugin name, the section titles, the row labels, then one row
	 * per player.
	 *
	 * @return The Y below the table.
	 */
	static int32 RenderStatTable(FCanvas* Canvas, const FStatTable& Table, int32 X, int32 Y, int32 MaxX)
	{
		const UFont* Font = GEngine->GetSmallFont();
		const int32 LineHeight = FMath::TruncToInt(Font->GetMaxCharHeight() + 2.0f);
		// Measured on visible characters: whitespace measures as nothing.
		const int32 ColumnSpacing = MeasureText(Font, TEXT("MM"));
		// The colors and row backgrounds of the engine's stat groups (StatsRender2.cpp), so the tables read alike.
		const FLinearColor TitleColor = FLinearColor::White;
		const FLinearColor LabelColor = FLinearColor(1.0f, 0.2f, 0.0f);
		const FLinearColor ValueColor = FLinearColor::Green;
		const FLinearColor BackgroundColors[2] = { FLinearColor(0.05f, 0.05f, 0.05f, 0.92f), FLinearColor(0.02f, 0.02f, 0.02f, 0.88f) };
		const FLinearColor TitleBarColor = FLinearColor(0.1f, 0.22f, 0.4f, 0.92f);
		const FLinearColor SeparatorColor = FLinearColor(0.25f, 0.25f, 0.25f, 0.6f);

		const TArray<FStatMediaPlayer>& Players = Table.Players;
		const FString PluginName = Table.Plugin.ToString();
		const TArray<FStatColumn> Columns = GetStatColumns(Players);

		// Estimated widths, with a margin for the drawn text being wider, only decide where the columns wrap into bands.
		// The columns are then placed from the widths actually drawn.
		constexpr float DrawnWidthMargin = 1.15f;
		auto EstimateWidth = [Font](const FString& InText)
		{
			return FMath::CeilToInt(MeasureText(Font, InText) * DrawnWidthMargin);
		};
		int32 NamesWidth = EstimateWidth(TEXT("Player"));
		int32 MediaWidth = EstimateWidth(TEXT("Media"));
		for (const FStatMediaPlayer& Player : Players)
		{
			NamesWidth = FMath::Max(NamesWidth, EstimateWidth(Player.Name));
			MediaWidth = FMath::Max(MediaWidth, EstimateWidth(Player.Media));
		}
		TArray<int32> EstimatedWidths;
		for (int32 Index = 0; Index < Columns.Num(); ++Index)
		{
			int32 Width = EstimateWidth(Columns[Index].Label);
			if (Index == 0 || Columns[Index].Section != Columns[Index - 1].Section)
			{
				Width = FMath::Max(Width, EstimateWidth(Columns[Index].Section));
			}
			for (const FStatMediaPlayer& Player : Players)
			{
				if (const FMediaPlaybackInfoRow* Row = FindPlaybackInfoRow(Player.PlaybackInfo, Columns[Index]))
				{
					Width = FMath::Max(Width, EstimateWidth(FitCell(Row->Value)));
				}
			}
			EstimatedWidths.Add(Width);
		}

		// Columns that do not fit, ex: on an HD nDisplay node, wrap into bands below, each repeating the player names.
		int32 ColumnIndex = 0;
		bool bIsFirstBand = true;
		do
		{
			const int32 BandTitleBarY = Y;
			const int32 BandSectionY = Y + LineHeight;
			const int32 BandLabelY = Y + 2 * LineHeight;
			const int32 BandFirstRowY = Y + 3 * LineHeight;
			const int32 BandBottomY = BandFirstRowY + Players.Num() * LineHeight;

			const int32 BandBegin = ColumnIndex;
			int32 BandEnd = ColumnIndex;
			int32 EstimatedBandEndX = X + NamesWidth + ColumnSpacing + (bIsFirstBand ? MediaWidth + ColumnSpacing : 0);
			while (BandEnd < Columns.Num())
			{
				// A band repeats the title of the section it starts in, over its first column.
				const int32 Width = (BandEnd == BandBegin) ? FMath::Max(EstimatedWidths[BandEnd], EstimateWidth(Columns[BandEnd].Section)) : EstimatedWidths[BandEnd];
				// The first band also has the Media column, so even its first column can move on to the next band, which takes
				// at least one.
				if ((BandEnd != BandBegin || bIsFirstBand) && EstimatedBandEndX + Width > MaxX)
				{
					break;
				}
				EstimatedBandEndX += Width + ColumnSpacing;
				++BandEnd;
			}
			const FString TitleText = bIsFirstBand
				? FString::Printf(TEXT("%s - %d %s"), *PluginName, Players.Num(), (Players.Num() == 1) ? TEXT("player") : TEXT("players"))
				: FString::Printf(TEXT("%s (continued)"), *PluginName);
			EstimatedBandEndX = FMath::Max(EstimatedBandEndX, X + EstimateWidth(TitleText) + ColumnSpacing);

			// Backgrounds first, so the text draws over them.
			Canvas->DrawTile(X, BandTitleBarY, EstimatedBandEndX - X, LineHeight, 0.0f, 0.0f, 1.0f, 1.0f, TitleBarColor);
			for (int32 RowY = BandSectionY, RowIndex = 0; RowY < BandBottomY; RowY += LineHeight, ++RowIndex)
			{
				Canvas->DrawTile(X, RowY, EstimatedBandEndX - X, LineHeight, 0.0f, 0.0f, 1.0f, 1.0f, BackgroundColors[RowIndex & 1]);
			}
			DrawText(Canvas, X, BandTitleBarY, TitleText, Font, TitleColor);

			// Drawn column by column, each placed after the widest text the previous one drew.
			auto DrawFixedColumn = [Canvas, Font, &Players, &LabelColor, &ValueColor, BandLabelY, BandFirstRowY, LineHeight, ColumnSpacing](int32 ColumnX, const TCHAR* Label, TFunctionRef<const FString& (const FStatMediaPlayer&)> GetValue)
			{
				int32 Width = DrawText(Canvas, ColumnX, BandLabelY, Label, Font, LabelColor);
				int32 RowY = BandFirstRowY;
				for (const FStatMediaPlayer& Player : Players)
				{
					Width = FMath::Max(Width, DrawText(Canvas, ColumnX, RowY, GetValue(Player), Font, ValueColor));
					RowY += LineHeight;
				}
				return ColumnX + Width + ColumnSpacing;
			};

			int32 ColumnX = DrawFixedColumn(X, TEXT("Player"), [](const FStatMediaPlayer& Player) -> const FString& { return Player.Name; });
			if (bIsFirstBand)
			{
				ColumnX = DrawFixedColumn(ColumnX, TEXT("Media"), [](const FStatMediaPlayer& Player) -> const FString& { return Player.Media; });
			}

			for (int32 Index = BandBegin; Index < BandEnd; ++Index)
			{
				const FStatColumn& Column = Columns[Index];
				int32 Width = 0;
				if (Index == BandBegin || Column.Section != Columns[Index - 1].Section)
				{
					// A thin line in the gap before each section shows where it starts, from its title down to the last row.
					Canvas->DrawTile(ColumnX - ColumnSpacing / 2, BandSectionY, 1.0f, BandBottomY - BandSectionY, 0.0f, 0.0f, 1.0f, 1.0f, SeparatorColor);
					Width = DrawText(Canvas, ColumnX, BandSectionY, Column.Section, Font, TitleColor);
				}
				Width = FMath::Max(Width, DrawText(Canvas, ColumnX, BandLabelY, Column.Label, Font, LabelColor));

				int32 RowY = BandFirstRowY;
				for (const FStatMediaPlayer& Player : Players)
				{
					if (const FMediaPlaybackInfoRow* Row = FindPlaybackInfoRow(Player.PlaybackInfo, Column))
					{
						Width = FMath::Max(Width, DrawText(Canvas, ColumnX, RowY, FitCell(Row->Value), Font, GetStatusColor(Row->Status)));
					}
					RowY += LineHeight;
				}
				ColumnX += Width + ColumnSpacing;
			}

			Y = BandBottomY + LineHeight / 2;
			ColumnIndex = BandEnd;
			bIsFirstBand = false;
		}
		while (ColumnIndex < Columns.Num());

		return Y;
	}

	static int32 RenderStatMediaPlayers(UWorld* World, FViewport* Viewport, FCanvas* Canvas, int32 X, int32 Y, const FVector* ViewLocation, const FRotator* ViewRotation)
	{
		// One table per player plugin: plugins report different rows, so mixing them would leave each table with the columns
		// of every other plugin, mostly empty.
		TArray<FStatTable> Tables;
		for (TObjectIterator<UMediaPlayer> It; It; ++It)
		{
			const UMediaPlayer* MediaPlayer = *It;
			const FString Url = MediaPlayer->GetUrl();
			if (Url.IsEmpty())
			{
				continue;
			}

			const FName PluginName = MediaPlayer->GetPlayerName();
			FStatTable* Table = Tables.FindByPredicate([PluginName](const FStatTable& InTable) { return InTable.Plugin == PluginName; });
			if (!Table)
			{
				Table = &Tables.AddDefaulted_GetRef();
				Table->Plugin = PluginName;
			}

			FStatMediaPlayer& Player = Table->Players.AddDefaulted_GetRef();
			Player.Name = FitCell(GetMediaPlayerDisplayName(*MediaPlayer), 24);
			Player.Media = FitCell(GetMediaDisplayName(Url), 24);
			MediaPlayer->GetPlayerFacade()->GetPlaybackInfo(Player.PlaybackInfo);
		}

		if (Tables.IsEmpty())
		{
			const UFont* Font = GEngine->GetSmallFont();
			DrawText(Canvas, X, Y, TEXT("No media player has media open."), Font, FLinearColor::Green);
			return Y + FMath::TruncToInt(Font->GetMaxCharHeight() + 2.0f);
		}

		// Canvas positions are in DPI-scaled units, as for the other engine stats. The right margin is as wide as the left one.
		const int32 MaxX = (Viewport != nullptr) ? FMath::FloorToInt(Viewport->GetSizeXY().X / Canvas->GetDPIScale()) - X : MAX_int32;
		for (const FStatTable& Table : Tables)
		{
			Y = RenderStatTable(Canvas, Table, X, Y, MaxX);
		}
		return Y;
	}
#endif // !UE_BUILD_SHIPPING
}


void UMediaSubsystem::Initialize(FSubsystemCollectionBase& Collection)
{
	Super::Initialize(Collection);

#if !UE_BUILD_SHIPPING
	// Engine subsystems initialize before the engine adds its own stats.
	if (GEngine && GEngine->IsInitialized())
	{
		RegisterStatMediaPlayers();
	}
	else
	{
		PostEngineInitHandle = FCoreDelegates::GetOnPostEngineInit().AddUObject(this, &UMediaSubsystem::RegisterStatMediaPlayers);
	}
#endif
}


void UMediaSubsystem::RegisterStatMediaPlayers()
{
#if !UE_BUILD_SHIPPING
	if (GEngine && !bIsStatMediaPlayersRegistered)
	{
		GEngine->AddEngineStat(UE::MediaAssets::Private::StatMediaPlayersName, TEXT("STATCAT_Media"),
			LOCTEXT("StatMediaPlayersDescription", "Shows the playback info of every media player with media open."),
			UEngine::FEngineStatRender::CreateStatic(&UE::MediaAssets::Private::RenderStatMediaPlayers));
		bIsStatMediaPlayersRegistered = true;
	}
#endif
}


void UMediaSubsystem::Deinitialize()
{
#if !UE_BUILD_SHIPPING
	FCoreDelegates::GetOnPostEngineInit().Remove(PostEngineInitHandle);
	PostEngineInitHandle.Reset();

	if (bIsStatMediaPlayersRegistered && GEngine)
	{
		GEngine->RemoveEngineStat(UE::MediaAssets::Private::StatMediaPlayersName);
		bIsStatMediaPlayersRegistered = false;
	}
#endif

	Super::Deinitialize();
}


TArray<FMediaPlayerPluginInfo> UMediaSubsystem::ListPlayerPlugins() const
{
	using namespace UE::MediaAssets::Private;

	TArray<FMediaPlayerPluginInfo> Plugins;

	const IMediaModule* MediaModule = GetMediaModuleOrRaise();
	if (!MediaModule)
	{
		return Plugins;
	}

	const FString RunningPlatformName(FPlatformProperties::IniPlatformName());
	const UEnum* FeatureEnum = StaticEnum<EMediaFeature>();

	for (const IMediaPlayerFactory* Factory : MediaModule->GetPlayerFactories())
	{
		FMediaPlayerPluginInfo& Info = Plugins.Emplace_GetRef();
		Info.Name = Factory->GetPlayerName();
		Info.DisplayName = Factory->GetDisplayName();
		Info.Platforms = Factory->GetSupportedPlatforms();
		Info.bSupportsRunningPlatform = Factory->SupportsPlatform(RunningPlatformName);
		Info.FileExtensions = Factory->GetSupportedFileExtensions();
		Info.UriSchemes = Factory->GetSupportedUriSchemes();

		// The last entry is the generated _MAX.
		for (int32 FeatureIndex = 0; FeatureIndex < FeatureEnum->NumEnums() - 1; ++FeatureIndex)
		{
			const EMediaFeature Feature = static_cast<EMediaFeature>(FeatureEnum->GetValueByIndex(FeatureIndex));
			if (Factory->SupportsFeature(Feature))
			{
				Info.Features.Add(Feature);
			}
		}
	}

	return Plugins;
}


FMediaPlayerProbeResult UMediaSubsystem::ProbeUrl(const FString& Url) const
{
	using namespace UE::MediaAssets::Private;

	if (Url.IsEmpty())
	{
		UKismetSystemLibrary::RaiseScriptError(TEXT("Url is empty."));
		return FMediaPlayerProbeResult();
	}

	const IMediaModule* MediaModule = GetMediaModuleOrRaise();
	if (!MediaModule)
	{
		return FMediaPlayerProbeResult();
	}

	return Probe(*MediaModule, Url, nullptr);
}


FMediaPlayerProbeResult UMediaSubsystem::ProbeSource(const UMediaSource* MediaSource) const
{
	using namespace UE::MediaAssets::Private;

	if (!MediaSource)
	{
		UKismetSystemLibrary::RaiseScriptError(TEXT("MediaSource is null."));
		return FMediaPlayerProbeResult();
	}

	// Opening a source that fails validation stops before any plugin is asked.
	if (!MediaSource->Validate())
	{
		UKismetSystemLibrary::RaiseScriptError(FString::Printf(TEXT("Media source %s is not valid (URL '%s'): check that its file or URL exists and is set."),
			*MediaSource->GetPathName(), *MediaSource->GetUrl()));
		return FMediaPlayerProbeResult();
	}

	const IMediaModule* MediaModule = GetMediaModuleOrRaise();
	if (!MediaModule)
	{
		return FMediaPlayerProbeResult();
	}

	return Probe(*MediaModule, MediaSource->GetUrl(), MediaSource);
}

#undef LOCTEXT_NAMESPACE
