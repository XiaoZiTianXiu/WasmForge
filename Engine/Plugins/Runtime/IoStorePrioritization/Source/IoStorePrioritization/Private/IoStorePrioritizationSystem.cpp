// Copyright Epic Games, Inc. All Rights Reserved.
// Use of this file is governed by the Unreal Engine End User License Agreement in LICENSE.txt (https://www.unrealengine.com/eula), unless a custom license from Epic governs your use.

#include "IoStorePrioritizationSystem.h"
#include "IO/HttpIoDispatcher.h"
#include "IO/IoChunkMetadataSink.h"
#include "IO/IoDispatcherPrioritizer.h"
#include "HAL/PlatformTime.h"
#include "Misc/ScopeLock.h"
#include "Logging/LogMacros.h"
#include "Misc/ConfigCacheIni.h"
#include "Misc/Parse.h"
#include "IO/IoDispatcher.h"
#include "IoStoreCompositeMetadataProvider.h"
#include "IoStoreSystemMetadataProvider.h"
#include "IoStoreAssetMetadataProvider.h"
#include "IoStoreAssetMetadataRegistry.h"
#include "Misc/CoreDelegates.h"
#include "Internationalization/Text.h"
#include "ProfilingDebugging/CountersTrace.h"

DEFINE_LOG_CATEGORY_STATIC(LogIoStorePrioritization, Log, All);

static int32 GIoStorePrioritizationEnabled = 1;

// Forward declare the callback so it can access the class after it's defined
static void OnPrioritizationEnabledChanged(IConsoleVariable* Var);

static FAutoConsoleVariableRef CVar_IoStorePrioritizationEnabled(
	TEXT("IoStore.PrioritizationEnabled"),
	GIoStorePrioritizationEnabled,
	TEXT("Enable/disable the IoStore prioritization system (0=disabled, 1=enabled). Disable for regression testing."),
	FConsoleVariableDelegate::CreateStatic(&OnPrioritizationEnabledChanged),
	ECVF_Default);

#if !UE_BUILD_SHIPPING
static bool GDisplayRules = false;
static FAutoConsoleVariableRef CVar_DisplayRules(
	TEXT("IoStore.DisplayRules"),
	GDisplayRules,
	TEXT("Enables on-screen display of prioritization rules with analytics"));

static int32 GDisplayRulesMaxEntries = 10;
static FAutoConsoleVariableRef CVar_DisplayRulesMaxEntries(
	TEXT("IoStore.DisplayRulesMaxEntries"),
	GDisplayRulesMaxEntries,
	TEXT("Maximum number of rules to display on screen (0 = all)"));
#endif

namespace UE::IoStore
{

//------------------------------------------------------------------------------
// FIoStorePrioritizationSystem Implementation
//------------------------------------------------------------------------------

FIoStorePrioritizationSystem::FIoStorePrioritizationSystem()
	: FTSTickerObjectBase(0.0f) // Register with FTSTicker, tick every frame (we'll throttle internally)
	, bEnabled(true)
	, bInitialized(false)
	, PriorityUpdatesThisSecond(0)
	, RuleEvaluationsThisSecond(0)
	, LastAnalyticsReset(0.0)
	, TotalEvaluationTime(0.0)
	, TotalEvaluations(0)
{
}

FIoStorePrioritizationSystem::~FIoStorePrioritizationSystem()
{
	Shutdown();
}

void FIoStorePrioritizationSystem::Initialize(const TArray<FIoStorePriorityRule>& RuleRows, const FIoStorePrioritizationConfig& InConfig)
{
	if (bInitialized)
	{
		UE_LOG(LogIoStorePrioritization, Warning, TEXT("IoStorePrioritizationSystem already initialized. Call Shutdown() first."));
		return;
	}

	Config = InConfig;
	bEnabled = InConfig.bEnabled;

	// Sync with CVar
	GIoStorePrioritizationEnabled = bEnabled ? 1 : 0;

	LoadRules(RuleRows);

	// Create composite metadata provider with default providers (Phase 1)
	// External code can add additional providers via AddMetadataProvider()
	TSharedPtr<FCompositeMetadataProvider> CompositeProvider = MakeShared<FCompositeMetadataProvider>();

	// Add system-level provider (Memory.AvailableMB, Network.ConnectionType)
	CompositeProvider->AddProvider(MakeShared<FIoStoreSystemMetadataProvider>());

	// Add asset-level provider (Asset.Type, Asset.LODLevel, Asset.SizeKB)
	// Uses global registry populated by streaming hooks
	CompositeProvider->AddProvider(MakeShared<FIoStoreAssetMetadataProvider>());

	SetMetadataProvider(CompositeProvider);

	LastAnalyticsReset = FPlatformTime::Seconds();
	MetadataCache.LastUpdateTime = 0.0;

	// Mark initialized BEFORE publishing the interface pointers. If we set the
	// pointers first, a dispatcher-thread caller of GetPriority could race ahead
	// and observe a not-yet-initialized state.
	bInitialized = true;

	// Note: registration with FHttpIoDispatcher and IIoChunkMetadataSink lives
	// in the module's StartupModule / ShutdownModule so that the system can be
	// owned by a TSharedPtr (which the per-backend prioritizer ownership
	// requires) without the system itself needing to know about the SharedPtr.

#if !UE_BUILD_SHIPPING
	// Register delegate for on-screen display of rules
	OnScreenRulesDisplayHandle = FCoreDelegates::OnGetOnScreenMessages.AddRaw(this, &FIoStorePrioritizationSystem::DisplayRules);
#endif

	UE_LOG(LogIoStorePrioritization, Log, TEXT("IoStorePrioritizationSystem initialized with %d rules, 2 default providers (auto-ticking every %.2fs) - %s"),
		Rules.Num(), Config.UpdateInterval, bEnabled ? TEXT("ENABLED") : TEXT("DISABLED"));

	if (!bEnabled)
	{
		UE_LOG(LogIoStorePrioritization, Warning, TEXT("Prioritization system is DISABLED - requests will use default priorities"));
		UE_LOG(LogIoStorePrioritization, Warning, TEXT("To enable, use console command: IoStore.PrioritizationEnabled 1"));
	}
}

void FIoStorePrioritizationSystem::Initialize(const FIoStorePrioritizationConfig& InConfig)
{
	LLM_SCOPE_BYNAME(TEXT("PrioritizationSystem"));

	// Load rules from default config section
	TArray<FIoStorePriorityRule> LoadedRules = LoadPrioritizationRulesFromConfig(TEXT("DefaultPrioritizationRules"));

	if (LoadedRules.Num() == 0)
	{
		UE_LOG(LogIoStorePrioritization, Log, TEXT("No rules loaded from [DefaultPrioritizationRules] config section"));
	}

	// Call the main initialize function with loaded rules
	Initialize(LoadedRules, InConfig);
}

TArray<FIoStorePriorityRule> FIoStorePrioritizationSystem::LoadPrioritizationRulesFromConfig(const FString& ConfigSection)
{
	TArray<FIoStorePriorityRule> LoadedRules;

	if (!GConfig)
	{
		UE_LOG(LogIoStorePrioritization, Error, TEXT("GConfig is not available"));
		return LoadedRules;
	}

	FConfigBranch* ConfigBranch = GConfig->FindBranch(TEXT("IoStorePrioritization"), FString());
	if (!ConfigBranch)
	{
		UE_LOG(LogIoStorePrioritization, Log, TEXT("Unable to find config for IoStorePrioritization"));
		return LoadedRules;
	}

	// Load rule entries from config
	TArray<FString> RuleStrings;
	GConfig->GetArray(*ConfigSection, TEXT("Rules"), RuleStrings, ConfigBranch->IniPath);

	UE_LOG(LogIoStorePrioritization, Log, TEXT("Loading rules from config section [%s]: found %d entries"), *ConfigSection, RuleStrings.Num());

	// Parse each rule entry using hand-rolled ImportTextItem.
	// (USTRUCT-based parsing crashed at PostConfigInit loading phase because the
	// UScriptStruct reflection isn't fully initialized that early.)
	for (int32 i = 0; i < RuleStrings.Num(); ++i)
	{
		const TCHAR* Buffer = *RuleStrings[i];
		FIoStorePriorityRule Rule;

		UE_LOG(LogIoStorePrioritization, VeryVerbose, TEXT("Parsing rule %d: %s"), i, *RuleStrings[i]);

		if (!Rule.ImportTextItem(Buffer, 0, nullptr, nullptr))
		{
			UE_LOG(LogIoStorePrioritization, Warning, TEXT("Failed to parse rule entry %d: %s"), i, *RuleStrings[i]);
			continue;
		}

		// Validate required fields
		if (Rule.RuleName.IsEmpty() || Rule.Expression.IsEmpty())
		{
			UE_LOG(LogIoStorePrioritization, Warning, TEXT("Skipping invalid rule entry %d: RuleName and Expression are required (RuleName='%s', Expression='%s'). Raw config string: %s"),
				i, *Rule.RuleName, *Rule.Expression, *RuleStrings[i]);
			continue;
		}

		LoadedRules.Add(Rule);

		UE_LOG(LogIoStorePrioritization, Verbose, TEXT("  Loaded rule [%d]: '%s' | Expression: '%s' | Priority: %d+%d | Order: %d | Enabled: %s"),
			i, *Rule.RuleName, *Rule.Expression, Rule.BasePriority, Rule.PriorityBoost, Rule.Order, Rule.bEnabled ? TEXT("Yes") : TEXT("No"));
	}

	UE_LOG(LogIoStorePrioritization, Log, TEXT("Successfully loaded %d rules from [%s]"), LoadedRules.Num(), *ConfigSection);

	return LoadedRules;
}

void FIoStorePrioritizationSystem::Shutdown()
{
	if (!bInitialized)
	{
		return;
	}

	// FHttpIoDispatcher::SetPrioritizer(nullptr) and IIoChunkMetadataSink::Set(nullptr)
	// are owned by the module — the module holds the TSharedPtr and is responsible
	// for the lifecycle. By the time we get here, the module has already cleared
	// those, so no new dispatcher-thread calls will land on this instance.

	{
		FScopeLock Lock(&RulesMutex);
		Rules.Empty();
	}

	MetadataProvider.Reset();

#if !UE_BUILD_SHIPPING
	// Unregister on-screen display delegate
	if (OnScreenRulesDisplayHandle.IsValid())
	{
		FCoreDelegates::OnGetOnScreenMessages.Remove(OnScreenRulesDisplayHandle);
		OnScreenRulesDisplayHandle.Reset();
	}
#endif

	bInitialized = false;

	UE_LOG(LogIoStorePrioritization, Log, TEXT("IoStorePrioritizationSystem shut down"));
}

void FIoStorePrioritizationSystem::AddChunkMetadata(const FIoChunkId& ChunkId, TConstArrayView<FChunkMetadataEntry> Metadata)
{
	LLM_SCOPE_BYNAME(TEXT("PrioritizationSystem/Metadata"));

	// Convert from the Core-level FChunkMetadataValue (TVariant<double, FName>) to the
	// plugin's internal FIoStorePriorityValue (which has an FEmptyVariantState slot for
	// the expression evaluator) and forward to the registry in one lock acquisition.
	TArray<TPair<FName, FIoStorePriorityValue>, TInlineAllocator<8>> Converted;
	Converted.Reserve(Metadata.Num());
	for (const FChunkMetadataEntry& Entry : Metadata)
	{
		if (Entry.Key.IsNone())
		{
			continue;
		}
		if (const double* AsDouble = Entry.Value.TryGet<double>())
		{
			Converted.Emplace(Entry.Key, MakePriorityValueNumber(*AsDouble));
		}
		else if (const FName* AsName = Entry.Value.TryGet<FName>())
		{
			Converted.Emplace(Entry.Key, MakePriorityValueFName(*AsName));
		}
	}
	FIoStoreAssetMetadataRegistry::Get().SetMetadataBatch(ChunkId, Converted);
}

void FIoStorePrioritizationSystem::RemoveChunkMetadata(const FIoChunkId& ChunkId)
{
	FIoStoreAssetMetadataRegistry::Get().RemoveChunk(ChunkId);
}

bool FIoStorePrioritizationSystem::GetChunkMetadata(const FIoChunkId& ChunkId, TMap<FName, FChunkMetadataValue>& OutValues) const
{
	// Read from registry, convert FIoStorePriorityValue -> FChunkMetadataValue
	TMap<FName, FIoStorePriorityValue> Internal;
	if (!FIoStoreAssetMetadataRegistry::Get().GetMetadata(ChunkId, Internal))
	{
		return false;
	}
	OutValues.Reserve(Internal.Num());
	for (const TPair<FName, FIoStorePriorityValue>& KV : Internal)
	{
		if (const double* AsDouble = KV.Value.TryGet<double>())
		{
			OutValues.Add(KV.Key, FChunkMetadataValue(TInPlaceType<double>(), *AsDouble));
		}
		else if (const FName* AsName = KV.Value.TryGet<FName>())
		{
			OutValues.Add(KV.Key, FChunkMetadataValue(TInPlaceType<FName>(), *AsName));
		}
	}
	return true;
}

void FIoStorePrioritizationSystem::ReloadRules(const TArray<FIoStorePriorityRule>& RuleRows)
{
	LoadRules(RuleRows);

	UE_LOG(LogIoStorePrioritization, Log, TEXT("Reloaded %d rules"), Rules.Num());

	// Ask the dispatcher to re-evaluate priorities now that rules have changed.
	if (bInitialized)
	{
		IIoDispatcherPrioritizer::RequestPriorityUpdate();
	}
}

void FIoStorePrioritizationSystem::UpdateConfig(const FIoStorePrioritizationConfig& NewConfig)
{
	Config = NewConfig;
	UE_LOG(LogIoStorePrioritization, Log, TEXT("Configuration updated"));
}

void FIoStorePrioritizationSystem::SetMetadataProvider(TSharedPtr<IIoStoreMetadataProvider> Provider)
{
	MetadataProvider = Provider;

	// Invalidate cached metadata so it gets refreshed on next update
	MetadataCache.LastUpdateTime = 0.0;

	UE_LOG(LogIoStorePrioritization, Log, TEXT("Metadata provider %s"), Provider.IsValid() ? TEXT("set") : TEXT("cleared"));
}

void FIoStorePrioritizationSystem::AddMetadataProvider(TSharedPtr<IIoStoreMetadataProvider> Provider)
{
	LLM_SCOPE_BYNAME(TEXT("PrioritizationSystem/Metadata"));

	if (!Provider.IsValid())
	{
		UE_LOG(LogIoStorePrioritization, Warning, TEXT("Attempted to add null metadata provider"));
		return;
	}

	// Check if current provider is already a composite (it always is after Initialize())
	TSharedPtr<FCompositeMetadataProvider> Composite;
	if (MetadataProvider.IsValid())
	{
		// MetadataProvider is always a FCompositeMetadataProvider when set by Initialize()
		Composite = StaticCastSharedPtr<FCompositeMetadataProvider>(MetadataProvider);
	}

	if (!Composite.IsValid())
	{
		// Current provider is not a composite - create one and migrate existing provider
		Composite = MakeShared<FCompositeMetadataProvider>();

		if (MetadataProvider.IsValid())
		{
			Composite->AddProvider(MetadataProvider);
			UE_LOG(LogIoStorePrioritization, Log, TEXT("Created composite provider and migrated existing provider"));
		}

		MetadataProvider = Composite;
	}

	// Add new provider to composite
	Composite->AddProvider(Provider);

	// Invalidate cached metadata so it gets refreshed on next update
	MetadataCache.LastUpdateTime = 0.0;

	UE_LOG(LogIoStorePrioritization, Log, TEXT("Added metadata provider to composite"));
}

bool FIoStorePrioritizationSystem::Tick(float DeltaTime)
{
	if (!bInitialized || !bEnabled)
	{
		// Return true to keep ticker registered, but do nothing if not initialized/enabled
		return true;
	}

	TRACE_CPUPROFILER_EVENT_SCOPE(PrioritizationSystem::Tick);

	double CurrentTime = FPlatformTime::Seconds();

	// Ask the dispatcher to re-scan in-flight requests at the configured cadence.
	// The dispatcher owns the in-flight list now; we just signal it to call
	// GetPriority() for each request on its next Run-loop iteration.
	if (Config.UpdateInterval > 0.0f && (CurrentTime - LastPriorityUpdateRequestTime) >= Config.UpdateInterval)
	{
		IIoDispatcherPrioritizer::RequestPriorityUpdate();
		LastPriorityUpdateRequestTime = CurrentTime;
	}

	// Update analytics
	if (Config.bEnableAnalytics)
	{
		UpdateAnalytics();
	}

	// Safety net: purge any stale chunk metadata that wasn't cleaned up on completion
	// (e.g. backends that don't signal completion). Run once every minute at most.
	static constexpr double PurgeInterval = 60.0;
	static constexpr double PurgeMaxAge = 120.0;
	if ((CurrentTime - LastPurgeTime) >= PurgeInterval)
	{
		FIoStoreAssetMetadataRegistry::Get().PurgeStaleEntries(PurgeMaxAge);
		LastPurgeTime = CurrentTime;
	}

	// Return true to keep the ticker active
	return true;
}

FIoStorePriorityStats FIoStorePrioritizationSystem::GetStats() const
{
	FIoStorePriorityStats Stats;

	Stats.PriorityUpdatesPerSecond = PriorityUpdatesThisSecond;
	Stats.RuleEvaluationsPerSecond = RuleEvaluationsThisSecond;

	if (TotalEvaluations > 0)
	{
		Stats.AverageEvaluationTimeMs = static_cast<float>((TotalEvaluationTime / TotalEvaluations) * 1000.0);
	}

	return Stats;
}

void FIoStorePrioritizationSystem::DumpDebugInfo() const
{
	UE_LOG(LogIoStorePrioritization, Display, TEXT("=== IoStore Prioritization System Debug Info ==="));
	UE_LOG(LogIoStorePrioritization, Display, TEXT("Enabled: %s"), bEnabled ? TEXT("Yes") : TEXT("No"));
	UE_LOG(LogIoStorePrioritization, Display, TEXT("Initialized: %s"), bInitialized ? TEXT("Yes") : TEXT("No"));
	UE_LOG(LogIoStorePrioritization, Display, TEXT("Total Rules: %d"), Rules.Num());

	UE_LOG(LogIoStorePrioritization, Display, TEXT(""));
	UE_LOG(LogIoStorePrioritization, Display, TEXT("Configuration:"));
	UE_LOG(LogIoStorePrioritization, Display, TEXT("  Update Interval: %.3f sec"), Config.UpdateInterval);
	UE_LOG(LogIoStorePrioritization, Display, TEXT("  Debug Logging: %s"), Config.bEnableDebugLogging ? TEXT("On") : TEXT("Off"));

	UE_LOG(LogIoStorePrioritization, Display, TEXT(""));
	UE_LOG(LogIoStorePrioritization, Display, TEXT("Rules (in evaluation order):"));

	FScopeLock Lock(&RulesMutex);
	for (int32 i = 0; i < Rules.Num(); ++i)
	{
		const FIoStoreCompiledPriorityRule& Rule = Rules[i];
		UE_LOG(LogIoStorePrioritization, Display, TEXT("  [%d] %s (Priority: %d)"), i + 1, *Rule.Name, Rule.BasePriority);
		UE_LOG(LogIoStorePrioritization, Display, TEXT("      Expression: %s"), *Rule.Expression);
		UE_LOG(LogIoStorePrioritization, Display, TEXT("      Enabled: %s | Order: %d | Boost: %d"),
			Rule.bEnabled ? TEXT("Yes") : TEXT("No"), Rule.Order, Rule.PriorityBoost);
		if (!Rule.Category.IsEmpty())
		{
			UE_LOG(LogIoStorePrioritization, Display, TEXT("      Category: %s"), *Rule.Category);
		}
		if (!Rule.Description.IsEmpty())
		{
			UE_LOG(LogIoStorePrioritization, Display, TEXT("      Description: %s"), *Rule.Description);
		}
		if (Rule.RequiredMetadataKeys.Num() > 0)
		{
			FString RequiredKeys;
			for (int32 k = 0; k < Rule.RequiredMetadataKeys.Num(); ++k)
			{
				if (k > 0) RequiredKeys += TEXT(", ");
				RequiredKeys += Rule.RequiredMetadataKeys[k].ToString();
			}
			UE_LOG(LogIoStorePrioritization, Display, TEXT("      Required Metadata: %s"), *RequiredKeys);
		}
		UE_LOG(LogIoStorePrioritization, Display, TEXT("      Match Count: %d | Skipped (Missing Metadata): %d"),
			Rule.MatchCount, Rule.SkippedDueToMissingMetadata);
		if (Rule.MatchCount > 0)
		{
			UE_LOG(LogIoStorePrioritization, Display, TEXT("      Avg Eval Time: %.4f ms"),
				(Rule.TotalEvaluationTime / Rule.MatchCount) * 1000.0);
		}
	}

	FIoStorePriorityStats Stats = GetStats();
	UE_LOG(LogIoStorePrioritization, Display, TEXT(""));
	UE_LOG(LogIoStorePrioritization, Display, TEXT("Statistics:"));
	UE_LOG(LogIoStorePrioritization, Display, TEXT("  Priority Updates/sec: %d"), Stats.PriorityUpdatesPerSecond);
	UE_LOG(LogIoStorePrioritization, Display, TEXT("  Rule Evaluations/sec: %d"), Stats.RuleEvaluationsPerSecond);
	UE_LOG(LogIoStorePrioritization, Display, TEXT("  Average Eval Time: %.4f ms"), Stats.AverageEvaluationTimeMs);

	UE_LOG(LogIoStorePrioritization, Display, TEXT(""));
	UE_LOG(LogIoStorePrioritization, Display, TEXT("Asset Metadata Registry:"));
	int32 RegistryEntryCount = FIoStoreAssetMetadataRegistry::Get().GetEntryCount();
	UE_LOG(LogIoStorePrioritization, Display, TEXT("  Total Registered Chunks: %d"), RegistryEntryCount);

	if (RegistryEntryCount == 0)
	{
		UE_LOG(LogIoStorePrioritization, Warning, TEXT("  WARNING: Asset metadata registry is EMPTY!"));
		UE_LOG(LogIoStorePrioritization, Warning, TEXT("  Asset.Type and Asset.SizeKB will be unavailable for prioritization rules."));
		UE_LOG(LogIoStorePrioritization, Warning, TEXT("  Enable 'Log LogContentStreaming VeryVerbose' to see if chunks are being registered."));
	}

	UE_LOG(LogIoStorePrioritization, Display, TEXT(""));
	UE_LOG(LogIoStorePrioritization, Display, TEXT("================================================"));
}

#if !UE_BUILD_SHIPPING
void FIoStorePrioritizationSystem::DisplayRules(FCoreDelegates::FSeverityMessageMap& OutMessages) const
{
	if (!GDisplayRules)
	{
		return;
	}

	FScopeLock Lock(&RulesMutex);

	if (Rules.Num() == 0)
	{
		return;
	}

	OutMessages.Add(FCoreDelegates::EOnScreenMessageSeverity::Info,
		FText::FromString(FString::Printf(TEXT("=== Prioritization Rules: %d (System %s) ==="),
			Rules.Num(), bEnabled ? TEXT("ENABLED") : TEXT("DISABLED"))));

	// The Rules vector is already sorted by Order ascending in LoadRules so a
	// straight iteration shows them in the order GetPriority evaluates them.
	// "Base"/"Boost" are shown separately because the rule semantics differ:
	// BasePriority replaces the request's priority when non-zero, PriorityBoost
	// adds to whatever priority the request already has.
	const int32 MaxDisplay = (GDisplayRulesMaxEntries > 0) ? GDisplayRulesMaxEntries : Rules.Num();
	for (int32 i = 0; i < FMath::Min(MaxDisplay, Rules.Num()); ++i)
	{
		const FIoStoreCompiledPriorityRule& Rule = Rules[i];

		float AvgEvalTimeMs = 0.0f;
		if (Rule.MatchCount > 0)
		{
			AvgEvalTimeMs = (float)(Rule.TotalEvaluationTime / Rule.MatchCount * 1000.0);
		}

		FString StatusStr = Rule.bEnabled ? TEXT("ON") : TEXT("OFF");

		FString Line = FString::Printf(
			TEXT("[%d] %s (Order=%d, %s) Base:%d Boost:%+d Matches:%d Skipped:%d AvgMs:%.3f"),
			i + 1,
			*Rule.Name,
			Rule.Order,
			*StatusStr,
			Rule.BasePriority,
			Rule.PriorityBoost,
			Rule.MatchCount,
			Rule.SkippedDueToMissingMetadata,
			AvgEvalTimeMs
		);

		OutMessages.Add(FCoreDelegates::EOnScreenMessageSeverity::Info, FText::FromString(Line));

		FString ExpressionLine = FString::Printf(TEXT("    Expr: %s"), *Rule.Expression);
		OutMessages.Add(FCoreDelegates::EOnScreenMessageSeverity::Info, FText::FromString(ExpressionLine));
	}

	if (Rules.Num() > MaxDisplay)
	{
		OutMessages.Add(FCoreDelegates::EOnScreenMessageSeverity::Info,
			FText::FromString(FString::Printf(TEXT("... and %d more rules"), Rules.Num() - MaxDisplay)));
	}
}
#endif

int32 FIoStorePrioritizationSystem::GetPriority(const FIoChunkId& ChunkId, int32 CurrentPriority)
{
	if (!bInitialized || !bEnabled)
	{
		return CurrentPriority;
	}

	TRACE_CPUPROFILER_EVENT_SCOPE(PrioritizationSystem::Tick);

	double EvalStartTime = FPlatformTime::Seconds();

	TMap<FName, FIoStorePriorityValue> Metadata = BuildRequestMetadata(CurrentPriority, ChunkId);
	FIoStorePriorityExpressionContext Context(Metadata);

	int32 FinalPriority = CurrentPriority;
	bool bAnyRuleMatched = false;

	FScopeLock Lock(&RulesMutex);

	for (FIoStoreCompiledPriorityRule& Rule : Rules)
	{
		if (!Rule.bEnabled)
		{
			continue;
		}

		bool bHasAllRequiredMetadata = true;
		for (const FName& RequiredKey : Rule.RequiredMetadataKeys)
		{
			if (!Metadata.Contains(RequiredKey))
			{
				bHasAllRequiredMetadata = false;
				Rule.SkippedDueToMissingMetadata++;

				if (Config.bEnableDebugLogging)
				{
					UE_LOG(LogIoStorePrioritization, VeryVerbose, TEXT("Rule '%s' skipped - missing required metadata: %s"),
						*Rule.Name, *RequiredKey.ToString());
				}
				break;
			}
		}

		if (!bHasAllRequiredMetadata)
		{
			continue;
		}

		double RuleStartTime = FPlatformTime::Seconds();

		FText ErrorText;
		bool bMatches = Evaluator.Evaluate(Rule.Condition, Context, &ErrorText);

		if (!ErrorText.IsEmpty())
		{
			UE_LOG(LogIoStorePrioritization, Warning, TEXT("Rule '%s' evaluation error: %s"),
				*Rule.Name, *ErrorText.ToString());
			continue;
		}

		if (bMatches)
		{
			if (Rule.BasePriority != 0)
			{
				FinalPriority = Rule.BasePriority;
			}

			if (Rule.PriorityBoost != 0)
			{
				int64 NewPriority = static_cast<int64>(FinalPriority) + static_cast<int64>(Rule.PriorityBoost);
				FinalPriority = static_cast<int32>(FMath::Clamp(NewPriority, static_cast<int64>(INT32_MIN), static_cast<int64>(INT32_MAX)));
			}

			bAnyRuleMatched = true;

			Rule.MatchCount++;
			Rule.TotalEvaluationTime += FPlatformTime::Seconds() - RuleStartTime;

			if (Config.bEnableDebugLogging)
			{
				UE_LOG(LogIoStorePrioritization, Verbose, TEXT("Rule '%s' matched - Priority: %d, Continue: %s"),
					*Rule.Name, FinalPriority, Rule.bContinueRules ? TEXT("Yes") : TEXT("No"));
			}

			if (!Rule.bContinueRules)
			{
				break;
			}
		}

		RuleEvaluationsThisSecond++;
	}

	double EvalTime = FPlatformTime::Seconds() - EvalStartTime;
	TotalEvaluationTime += EvalTime;
	TotalEvaluations++;

	if (bAnyRuleMatched)
	{
		PriorityUpdatesThisSecond++;
	}

	return FinalPriority;
}

TMap<FName, FIoStorePriorityValue> FIoStorePrioritizationSystem::BuildRequestMetadata(int32 CurrentPriority, const FIoChunkId& ChunkId) const
{
	TMap<FName, FIoStorePriorityValue> Metadata;

	TMap<FName, FIoStorePriorityValue> RequestMetadata = GetRequestMetadata(CurrentPriority);
	Metadata.Append(RequestMetadata);

	TMap<FName, FIoStorePriorityValue> ChunkMetadataMap = GetChunkSyntheticMetadata(ChunkId);
	Metadata.Append(ChunkMetadataMap);

	double CurrentTime = FPlatformTime::Seconds();
	if (MetadataProvider.IsValid())
	{
		if (CurrentTime - MetadataCache.LastUpdateTime > 1.0)
		{
			MetadataCache.PlayerContext = MetadataProvider->GetPlayerContext();
			MetadataCache.SystemContext = MetadataProvider->GetSystemContext();
			MetadataCache.LastUpdateTime = CurrentTime;
		}

		Metadata.Append(MetadataCache.PlayerContext);
		Metadata.Append(MetadataCache.SystemContext);

		TMap<FName, FIoStorePriorityValue> AssetContext = MetadataProvider->GetAssetContext(ChunkId);
		Metadata.Append(AssetContext);
	}

	return Metadata;
}

TMap<FName, FIoStorePriorityValue> FIoStorePrioritizationSystem::GetRequestMetadata(int32 CurrentPriority) const
{
	TMap<FName, FIoStorePriorityValue> Metadata;
	Metadata.Add(TEXT("Request.Priority"), MakePriorityValueNumber(static_cast<double>(CurrentPriority)));
	return Metadata;
}

TMap<FName, FIoStorePriorityValue> FIoStorePrioritizationSystem::GetChunkSyntheticMetadata(const FIoChunkId& ChunkId) const
{
	TMap<FName, FIoStorePriorityValue> Metadata;

	EIoChunkType ChunkType = ChunkId.GetChunkType();
	Metadata.Add(TEXT("Chunk.Type"), MakePriorityValueFName(FName(LexToString(ChunkType))));
	Metadata.Add(TEXT("Chunk.TypeInt"), MakePriorityValueNumber(static_cast<uint8>(ChunkType)));

	return Metadata;
}

void FIoStorePrioritizationSystem::LoadRules(const TArray<FIoStorePriorityRule>& RuleRows)
{
	FScopeLock Lock(&RulesMutex);

	Rules.Empty();

	for (const FIoStorePriorityRule& Row : RuleRows)
	{
		FIoStoreCompiledExpression CompiledCondition = Evaluator.Compile(Row.Expression);

		if (!CompiledCondition.GetErrorText().IsEmpty())
		{
			UE_LOG(LogIoStorePrioritization, Error, TEXT("Failed to compile rule '%s': %s"),
				*Row.RuleName, *CompiledCondition.GetErrorText().ToString());
			continue;
		}

		FIoStoreCompiledPriorityRule CompiledRule;
		CompiledRule.Name = Row.RuleName;
		CompiledRule.Expression = Row.Expression;
		CompiledRule.Condition = MoveTemp(CompiledCondition);
		CompiledRule.BasePriority = Row.BasePriority;
		CompiledRule.PriorityBoost = Row.PriorityBoost;
		CompiledRule.Order = Row.Order;
		CompiledRule.bEnabled = Row.bEnabled;
		CompiledRule.bContinueRules = Row.bContinueRules;
		CompiledRule.Category = Row.Category;
		CompiledRule.Description = Row.Description;
		CompiledRule.MatchCount = 0;
		CompiledRule.TotalEvaluationTime = 0.0;
		CompiledRule.SkippedDueToMissingMetadata = 0;

		if (!Row.RequiredMetadata.IsEmpty())
		{
			TArray<FString> Keys;
			Row.RequiredMetadata.ParseIntoArray(Keys, TEXT(","), true);
			for (const FString& Key : Keys)
			{
				FString TrimmedKey = Key.TrimStartAndEnd();
				if (!TrimmedKey.IsEmpty())
				{
					CompiledRule.RequiredMetadataKeys.Add(FName(*TrimmedKey));
				}
			}
		}

		Rules.Add(MoveTemp(CompiledRule));

		UE_LOG(LogIoStorePrioritization, Verbose, TEXT("Loaded rule '%s': %s"),
			*Row.RuleName, *Row.Expression);
	}

	Rules.Sort([](const FIoStoreCompiledPriorityRule& A, const FIoStoreCompiledPriorityRule& B) {
		return A.Order < B.Order;
	});

	UE_LOG(LogIoStorePrioritization, Log, TEXT("Loaded %d rules"), Rules.Num());
}

void FIoStorePrioritizationSystem::UpdateAnalytics()
{
	double CurrentTime = FPlatformTime::Seconds();

	if (CurrentTime - LastAnalyticsReset >= 1.0)
	{
		PriorityUpdatesThisSecond = 0;
		RuleEvaluationsThisSecond = 0;
		LastAnalyticsReset = CurrentTime;
	}
}

} // namespace UE::IoStore

// CVar callback implementation (defined outside namespace to match forward declaration)
static void OnPrioritizationEnabledChanged(IConsoleVariable* Var)
{
	using namespace UE::IoStore;

	// The only implementer of IIoDispatcherPrioritizer in this process is
	// FIoStorePrioritizationSystem from this plugin, so the cast is safe.
	// SetEnabled isn't part of the Core interface because it's plugin-internal state.
	// Read back through whichever backend currently owns it (today: HTTP).
	if (TSharedPtr<IIoDispatcherPrioritizer> Interface = UE::FHttpIoDispatcher::GetPrioritizer())
	{
		FIoStorePrioritizationSystem* System = static_cast<FIoStorePrioritizationSystem*>(Interface.Get());
		const bool bEnabled = Var->GetInt() != 0;
		System->SetEnabled(bEnabled);
		UE_LOG(LogIoStorePrioritization, Display, TEXT("IoStore prioritization system %s via CVar"),
			bEnabled ? TEXT("ENABLED") : TEXT("DISABLED"));
	}
}

#if !UE_BUILD_SHIPPING
/**
 * Reload prioritization rules from a named config section at runtime.
 * Usage:
 *   IoStore.ReloadRules                       — reload from [DefaultPrioritizationRules]
 *   IoStore.ReloadRules <SectionName>         — reload from [<SectionName>]
 * Refuses to swap when the section yields zero rules; use IoStore.PrioritizationEnabled 0
 * if you want to disable rule application without changing the rule set.
 */
static FAutoConsoleCommand GIoStoreReloadRulesCmd(
	TEXT("IoStore.ReloadRules"),
	TEXT("Reload prioritization rules from a named config section. Usage: IoStore.ReloadRules [SectionName] (defaults to DefaultPrioritizationRules)."),
	FConsoleCommandWithArgsDelegate::CreateLambda([](const TArray<FString>& Args)
	{
		using namespace UE::IoStore;

		TSharedPtr<IIoDispatcherPrioritizer> Interface = UE::FHttpIoDispatcher::GetPrioritizer();
		if (!Interface)
		{
			UE_LOG(LogIoStorePrioritization, Warning, TEXT("IoStore.ReloadRules: no prioritization system is registered"));
			return;
		}

		FIoStorePrioritizationSystem* System = static_cast<FIoStorePrioritizationSystem*>(Interface.Get());
		const FString SectionName = Args.Num() > 0 ? Args[0] : FString(TEXT("DefaultPrioritizationRules"));

		TArray<FIoStorePriorityRule> NewRules = System->LoadPrioritizationRulesFromConfig(SectionName);
		if (NewRules.Num() == 0)
		{
			UE_LOG(LogIoStorePrioritization, Warning,
				TEXT("IoStore.ReloadRules: section [%s] yielded 0 rules — keeping existing rule set. ")
				TEXT("Use IoStore.PrioritizationEnabled 0 if you want to disable rule application."),
				*SectionName);
			return;
		}

		System->ReloadRules(NewRules);
		UE_LOG(LogIoStorePrioritization, Display,
			TEXT("IoStore.ReloadRules: loaded %d rules from [%s]"),
			NewRules.Num(), *SectionName);
	}));
#endif // !UE_BUILD_SHIPPING
