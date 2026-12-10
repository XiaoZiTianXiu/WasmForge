// Copyright Epic Games, Inc. All Rights Reserved.
// Use of this file is governed by the Unreal Engine End User License Agreement in LICENSE.txt (https://www.unrealengine.com/eula), unless a custom license from Epic governs your use.

#pragma once

#if WITH_DEV_AUTOMATION_TESTS

#include "CoreMinimal.h"
#include "ISourceControlChangelist.h"
#include "ISourceControlChangelistState.h"
#include "ISourceControlModule.h"
#include "ISourceControlProvider.h"
#include "ISourceControlRevision.h"
#include "ISourceControlState.h"

#if SOURCE_CONTROL_WITH_SLATE
#include "Textures/SlateIcon.h"
#include "Widgets/SNullWidget.h"
#endif

namespace UE::SourceControl::Testing
{
	/// Local alias for the spelling ISourceControlRevision uses everywhere it's
	/// passed around (the upstream SourceControl module defines the equivalent
	/// FSourceControlStatePtr for ISourceControlState but never added one for
	/// revisions). Test-only.
	using FSourceControlRevisionPtr = TSharedPtr<ISourceControlRevision, ESPMode::ThreadSafe>;

	/// One entry in a fake file's revision history. The fake provider hands these
	/// out wrapped in FFakeSourceControlRevision when GetHistoryItem is called.
	struct FFakeAssetRevisionData
	{
		FString Filename;
		FString Revision = TEXT("1");
		int32 RevisionNumber = 1;
		int32 Changelist = -1;
		FString UserName;
		FString ClientSpec;
		FString Action;
		FDateTime Date;
		FString Description;
		int32 FileSize = 0;
		/// Path returned from FFakeSourceControlRevision::Get(InOutFilename). Empty
		/// means Get() returns false (the default — a fake can't produce real
		/// revision bytes). Set this to the local path of an existing package to
		/// exercise paths that load the revision as a UPackage (e.g.
		/// USourceControlHelpers::LoadAssetRevision's success branch).
		FString MockGetFilePath;
	};

	/// State that FFakeSourceControlProvider returns from GetState() for a given file.
	/// Defaults describe a clean tracked file ("controlled, current, not checked out");
	/// set only the fields a test needs to flip.
	struct FFakeSourceControlStateData
	{
		FString Filename;
		bool bIsCheckedOut = false;
		bool bIsCheckedOutOther = false;
		/// User name reported through IsCheckedOutOther(FString* Who) when
		/// bIsCheckedOutOther is true.
		FString CheckedOutOther;
		/// Whether the file is tracked by source control at all. Defaults to true
		/// since the common test case is a tracked asset; flip to false to exercise
		/// the local-only path.
		bool bIsSourceControlled = true;
		/// What CanCheckIn() reports, for the code paths that collect the files to submit.
		bool bCanCheckIn = false;
		/// What IsModified() reports.
		bool bIsModified = false;
		/// Revision history in newest-first order, matching how
		/// ISourceControlState::GetHistoryItem(0) returns the newest revision.
		TArray<FFakeAssetRevisionData> History;
	};

	/// ISourceControlChangelist returned by the fake provider after a successful
	/// FNewChangelist operation. The identifier is set by the fake provider from
	/// FFakeSourceControlProvider::NextChangelistIdentifier so tests can control
	/// the value the code under test returns to its caller.
	class FFakeSourceControlChangelist : public ISourceControlChangelist
	{
	public:
		explicit FFakeSourceControlChangelist(FString InIdentifier, bool bInIsDefault = false)
			: Identifier(MoveTemp(InIdentifier)), bIsDefault(bInIsDefault) {}

		virtual FString GetIdentifier() const override { return Identifier; }
		virtual bool IsDefault() const override { return bIsDefault; }

	private:
		FString Identifier;
		bool bIsDefault;
	};

	/// A pending changelist the fake provider reports from GetChangelists() and
	/// GetState(changelists). Register with FFakeSourceControlProvider::AddChangelist.
	struct FFakeChangelistData
	{
		FString Identifier;
		FString Description;
		/// False mirrors the default Perforce changelist, whose description can't be saved.
		bool bSupportsPersistentDescription = true;
		/// Number of (stub) files the changelist reports. Ignored when Files is set.
		int32 NumFiles = 1;
		/// Whether the changelist is the default changelist.
		bool bIsDefault = false;
		/// Local paths of the files the changelist holds, each reported as checked out.
		TArray<FString> Files;
	};

	/// ISourceControlChangelistState exposing a FFakeChangelistData.
	class FFakeSourceControlChangelistState : public ISourceControlChangelistState
	{
	public:
		/// bInFilesLoaded false makes the state report no files, as a cached changelist state does before its files are requested.
		FFakeSourceControlChangelistState(FFakeChangelistData InData, FSourceControlChangelistRef InChangelist, bool bInFilesLoaded)
			: Data(MoveTemp(InData)), Changelist(MoveTemp(InChangelist)), bFilesLoaded(bInFilesLoaded), TimeStamp(FDateTime::UtcNow()) {}

		virtual FName GetIconName() const override                                                       { return NAME_None; }
		virtual FName GetSmallIconName() const override                                                  { return NAME_None; }
		virtual FText GetDisplayText() const override                                                    { return FText::GetEmpty(); }
		virtual FText GetDescriptionText() const override                                                { return FText::FromString(Data.Description); }
		virtual bool SupportsPersistentDescription() const override                                      { return Data.bSupportsPersistentDescription; }
		virtual FText GetDisplayTooltip() const override                                                 { return FText::GetEmpty(); }
		virtual const FDateTime& GetTimeStamp() const override                                           { return TimeStamp; }
		virtual const TArray<FSourceControlStateRef> GetFilesStates() const override;
		virtual int32 GetFilesStatesNum() const override                                                 { return !bFilesLoaded ? 0 : Data.Files.IsEmpty() ? Data.NumFiles : Data.Files.Num(); }
		virtual const TArray<FSourceControlStateRef> GetShelvedFilesStates() const override              { return {}; }
		virtual int32 GetShelvedFilesStatesNum() const override                                          { return 0; }
		virtual FSourceControlChangelistRef GetChangelist() const override                               { return Changelist; }

	private:
		FFakeChangelistData Data;
		FSourceControlChangelistRef Changelist;
		bool bFilesLoaded;
		FDateTime TimeStamp;
	};

	/// ISourceControlRevision that exposes a FFakeAssetRevisionData. Only the fields
	/// the changelist and revision helpers read are wired to caller-controlled data; Get/GetAnnotated
	/// return false (a fake can't materialize real revision bytes).
	class FFakeSourceControlRevision : public ISourceControlRevision
	{
	public:
		explicit FFakeSourceControlRevision(FFakeAssetRevisionData InData) : Data(MoveTemp(InData)) {}

		// Fields that matter to the changelist and revision helpers.
		virtual const FString& GetRevision() const override                                              { return Data.Revision; }
		virtual int32 GetRevisionNumber() const override                                                 { return Data.RevisionNumber; }
		virtual int32 GetCheckInIdentifier() const override                                              { return Data.Changelist; }
		virtual const FString& GetUserName() const override                                              { return Data.UserName; }
		virtual const FDateTime& GetDate() const override                                                { return Data.Date; }
		virtual const FString& GetDescription() const override                                           { return Data.Description; }
		virtual const FString& GetAction() const override                                                { return Data.Action; }
		virtual const FString& GetFilename() const override                                              { return Data.Filename; }
		virtual const FString& GetClientSpec() const override                                            { return Data.ClientSpec; }
		virtual int32 GetFileSize() const override                                                       { return Data.FileSize; }

		// If MockGetFilePath is set, point Get() at it so USourceControlHelpers::LoadPackageForDiff
		// can load that file as a package; otherwise Get() returns false (a fake can't
		// produce real revision bytes on its own).
		virtual bool Get(FString& InOutFilename, EConcurrency::Type InConcurrency = EConcurrency::Synchronous) const override;
		virtual bool GetAnnotated(TArray<FAnnotationLine>&) const override                               { return false; }
		virtual bool GetAnnotated(FString&) const override                                               { return false; }
		virtual FSourceControlRevisionPtr GetBranchSource() const override { return nullptr; }

	private:
		FFakeAssetRevisionData Data;
	};

	/// ISourceControlState that exposes a FFakeSourceControlStateData. Most accessors
	/// are no-op stubs, only the fields the helpers read (Filename,
	/// IsCheckedOut, IsCheckedOutOther, history) are wired up to caller-controlled data.
	class FFakeSourceControlState : public ISourceControlState
	{
	public:
		explicit FFakeSourceControlState(FFakeSourceControlStateData InData) : Data(MoveTemp(InData)), TimeStamp(FDateTime::UtcNow()) {}

		// Fields that matter to the changelist and revision helpers.
		virtual bool IsCheckedOut() const override                                                       { return Data.bIsCheckedOut; }
		virtual bool IsCheckedOutOther(FString* Who = nullptr) const override
		{
			if (Data.bIsCheckedOutOther && Who)
			{
				*Who = Data.CheckedOutOther;
			}
			return Data.bIsCheckedOutOther;
		}
		virtual bool IsSourceControlled() const override                                                 { return Data.bIsSourceControlled; }
		virtual const FString& GetFilename() const override                                              { return Data.Filename; }
		virtual const FDateTime& GetTimeStamp() const override                                           { return TimeStamp; }
		virtual int32 GetHistorySize() const override                                                    { return Data.History.Num(); }

		virtual FSourceControlRevisionPtr GetHistoryItem(int32 Index) const override;
		virtual FSourceControlRevisionPtr FindHistoryRevision(int32 InRevisionNumber) const override;
		virtual FSourceControlRevisionPtr FindHistoryRevision(const FString& InRevision) const override;
		virtual FSourceControlRevisionPtr GetCurrentRevision() const override;

		// Stubs for the rest of the ISourceControlState surface.
#if SOURCE_CONTROL_WITH_SLATE
		virtual FSlateIcon GetIcon() const override                                                      { return FSlateIcon(); }
#endif
		virtual FText GetDisplayName() const override                                                    { return FText::GetEmpty(); }
		virtual FText GetDisplayTooltip() const override                                                 { return FText::GetEmpty(); }
		virtual bool CanCheckIn() const override                                                         { return Data.bCanCheckIn; }
		virtual bool CanCheckout() const override                                                        { return !Data.bIsCheckedOut && !Data.bIsCheckedOutOther; }
		virtual bool IsCheckedOutInOtherBranch(const FString& /*CurrentBranch*/ = FString()) const override                   { return false; }
		virtual bool IsModifiedInOtherBranch(const FString& /*CurrentBranch*/ = FString()) const override                     { return false; }
		virtual bool IsCheckedOutOrModifiedInOtherBranch(const FString& /*CurrentBranch*/ = FString()) const override         { return false; }
		virtual TArray<FString> GetCheckedOutBranches() const override                                   { return {}; }
		virtual FString GetOtherUserBranchCheckedOuts() const override                                   { return {}; }
		virtual bool GetOtherBranchHeadModification(FString&, FString&, int32&) const override           { return false; }
		virtual bool IsCurrent() const override                                                          { return true; }
		virtual bool IsAdded() const override                                                            { return false; }
		virtual bool IsDeleted() const override                                                          { return false; }
		virtual bool IsIgnored() const override                                                          { return false; }
		virtual bool CanEdit() const override                                                            { return !Data.bIsCheckedOutOther; }
		virtual bool CanDelete() const override                                                          { return false; }
		virtual bool IsUnknown() const override                                                          { return false; }
		virtual bool IsModified() const override                                                         { return Data.bIsModified; }
		virtual bool CanAdd() const override                                                             { return false; }
		virtual bool CanRevert() const override                                                          { return Data.bIsCheckedOut; }

	private:
		FFakeSourceControlStateData Data;
		FDateTime TimeStamp;
	};

	/// Minimal ISourceControlProvider for tests. By default reports Enabled+Available,
	/// returns caller-supplied state from GetState(), and succeeds synchronously on
	/// Execute() for both sync and async dispatch (async fires the completion delegate
	/// immediately; production providers fire from Tick after the request completes,
	/// which is invisible to OnComplete consumers). Use the bIsEnabled / bAsyncDispatchFails
	/// / bAsyncOperationFails / bSyncOperationFails flags to exercise failure paths.
	class FFakeSourceControlProvider : public ISourceControlProvider
	{
	public:
		FFakeSourceControlProvider();

		/// Configures the state returned for a given local file path. Pass the value
		/// returned by USourceControlHelpers::PackageFilename(AssetPath) so it matches
		/// the lookup key used by the code under test.
		void SetStateFor(const FString& LocalFilePath, FFakeSourceControlStateData InState);

		/// When true, Execute() returns Failed for async dispatch without firing the
		/// completion delegate. Mirrors a provider rejecting the request synchronously
		/// (e.g. workspace not mapped, command not supported).
		bool bAsyncDispatchFails = false;

		/// When true, Execute() returns Succeeded for async dispatch but fires the
		/// completion delegate with ECommandResult::Failed. Mirrors a request that
		/// dispatches successfully and then fails server-side.
		bool bAsyncOperationFails = false;

		/// Error messages the fake records on an operation it fails because of bAsyncOperationFails or bSyncOperationFails,
		/// as a provider does with the server's reason. Read back via ISourceControlOperation::GetResultInfo.
		TArray<FText> FailureErrorMessages;

		/// When true, Execute() fires the completion delegate with Failed and returns Failed for synchronous
		/// dispatch. Mirrors a provider failing a synchronous request (e.g. a status refresh).
		bool bSyncOperationFails = false;

		/// Operations Execute() fails by name, with FailureErrorMessages, regardless of how they are dispatched.
		TSet<FName> OperationsToFail;

		/// When true, async Execute() fires the completion delegate with Failed and also returns Failed,
		/// as the Perforce provider does. A caller must complete its result only once.
		bool bAsyncOperationFailsAndDispatchFails = false;

		/// Whether the provider reports IsEnabled/IsAvailable. Flip to false to
		/// exercise the "source control not available" branches in callers.
		bool bIsEnabled = true;

		/// Whether the provider reports UsesChangelists. Defaults to true so the
		/// fake exercises changelist-using code paths in callers; flip to false
		/// to exercise the "provider doesn't use changelists" branch.
		bool bUsesChangelists = true;

		/// Registers a pending changelist so GetChangelists() and GetState(changelists) report it.
		SOURCECONTROL_API void AddChangelist(FFakeChangelistData InChangelist);

		/// Identifier and description of the most recent successful FEditChangelist op.
		FString LastEditedChangelistId;
		FString LastEditedDescription;

		/// What the most recent successful FUpdatePendingChangelistsStatus op asked to update.
		bool bLastChangelistsUpdateRequestedFiles = false;
		bool bLastChangelistsUpdateRequestedShelvedFiles = false;

		/// Identifier and files of the most recent successful FMoveToChangelist op.
		FString LastMovedChangelistId;
		TArray<FString> LastMovedFiles;

		/// Identifier, description and files of the most recent successful FCheckIn op.
		/// The identifier is empty when the op was given files without a changelist.
		FString LastSubmittedChangelistId;
		FString LastSubmittedDescription;
		TArray<FString> LastSubmittedFiles;

		/// Files a successful FSyncPreview op reports as affected.
		TArray<FString> SyncPreviewAffectedFiles;

		/// Number of successful FSync ops, and the files and revision of the most recent one.
		int32 NumSyncs = 0;
		TArray<FString> LastSyncedFiles;
		FString LastSyncedRevision;

		/// Number of successful FMarkForAdd ops, and the files of the most recent one.
		int32 NumMarkForAdds = 0;
		TArray<FString> LastMarkedForAddFiles;

		/// Number of successful FCheckOut ops, and the files of the most recent one.
		int32 NumCheckOuts = 0;
		TArray<FString> LastCheckedOutFiles;

		/// Number of successful FRevert ops, and the files and soft revert flag of the most recent one.
		int32 NumReverts = 0;
		TArray<FString> LastRevertedFiles;
		bool bLastRevertWasSoft = false;

		/// Number of successful FDelete ops, and the files of the most recent one.
		int32 NumDeletes = 0;
		TArray<FString> LastDeletedFiles;

		/// Files a successful FBranchSwitchPreview op reports as affected.
		TArray<FString> BranchSwitchPreviewAffectedFiles;

		/// Number of successful FBranchSwitch ops, and the branch and files of the most recent one.
		int32 NumBranchSwitches = 0;
		FString LastSwitchedBranch;
		TArray<FString> LastBranchSwitchFiles;

		/// Files a successful FBranchMergePreview op reports as affected.
		TArray<FString> BranchMergePreviewAffectedFiles;

		/// Number of successful FBranchMerge ops, and the branch and files of the most recent one.
		int32 NumBranchMerges = 0;
		FString LastMergedBranch;
		TArray<FString> LastBranchMergeFiles;

		/// Number of successful FBranchCreate ops, and the branch name and files of the most recent one.
		int32 NumBranchCreates = 0;
		FString LastCreatedBranchName;
		TArray<FString> LastBranchCreateFiles;

		/// Number of successful FBranchDelete ops, and the branch and files of the most recent one.
		int32 NumBranchDeletes = 0;
		FString LastDeletedBranch;
		TArray<FString> LastBranchDeleteFiles;

		/// Number of successful FBranchRestore ops, and the branch and files of the most recent one.
		int32 NumBranchRestores = 0;
		FString LastRestoredBranch;
		TArray<FString> LastBranchRestoreFiles;

		/// Details a successful FBranchInfo op reports, and the branch and files of the most recent one.
		TMap<FString, FString> BranchInfoResult;
		FString LastQueriedBranch;
		TArray<FString> LastBranchInfoFiles;

		/// Number of successful FBranchPush ops, and the branch and files of the most recent one.
		int32 NumBranchPushes = 0;
		FString LastPushedBranch;
		TArray<FString> LastBranchPushFiles;

		/// Status GetStatus() reports, and the path of the most recent GetStatus(Path) call.
		TMap<EStatus, FString> StatusResult;
		mutable FString LastStatusPath;

		/// Number of successful FResolveMine and FResolveTheirs ops, and the files of the most recent one of each.
		int32 NumResolveMines = 0;
		TArray<FString> LastResolvedMineFiles;
		int32 NumResolveTheirs = 0;
		TArray<FString> LastResolvedTheirsFiles;

		/// Number of successful FResolve ops, and the files of the most recent one.
		int32 NumResolves = 0;
		TArray<FString> LastResolvedFiles;

		/// Branches a successful FBranchList op reports, and the files of the most recent one.
		TMap<FString, FString> BranchListResult;
		TArray<FString> LastBranchListFiles;

		/// Number of successful FRestore ops, and the description and files of the most recent one.
		int32 NumRestores = 0;
		FString LastRestoreDescription;
		TArray<FString> LastRestoreFiles;
		/// Files a failed FRestore op reports as checked out by other users.
		TArray<FString> RestoreCheckedOutFiles;

		/// Identifiers a successful FGetSubmittedChangelists op reports, and the pagination and files of the most recent one.
		TArray<FString> SubmittedChangelistIds;
		FString LastSubmittedPaginationRevision;
		int32 LastSubmittedPaginationLimit = -1;
		TArray<FString> LastSubmittedChangelistsFiles;

		/// Records a successful FGetChangelistDetails op reports, and the changelist and files of the most recent one.
		TArray<TMap<FString, FString>> ChangelistDetailsResult;
		FString LastChangelistDetailsNumber;
		TArray<FString> LastChangelistDetailsFiles;

		/// Number of successful FResolveComplete ops, and the files of the most recent one.
		int32 NumResolveCompletes = 0;
		TArray<FString> LastResolveCompleteFiles;

		/// Whether the most recent successful FUpdateStatus op asked for the modified state of the files.
		bool bLastUpdateStatusRequestedModifiedState = false;

		/// Identifier the fake hands back from FNewChangelist::GetNewChangelist().
		/// Tests can override to assert on the value returned by callers.
		FString NextChangelistIdentifier = TEXT("12345");

		// Lifecycle / identity / availability.
		virtual void Init(bool /*bForceConnection*/ = true) override                                     {}
		virtual void Close() override                                                                    {}
		virtual const FName& GetName() const override                                                    { return InstanceName; }
		virtual FText GetStatusText() const override                                                     { return FText::GetEmpty(); }
		virtual TMap<EStatus, FString> GetStatus() const override;
		virtual TMap<EStatus, FString> GetStatus(const FString& InPath) const override;
		virtual bool IsEnabled() const override                                                          { return bIsEnabled; }
		virtual bool IsAvailable() const override                                                        { return bIsEnabled; }

		// State queries.
		virtual ECommandResult::Type GetState(
			const TArray<FString>& InFiles,
			TArray<FSourceControlStateRef>& OutState,
			EStateCacheUsage::Type InStateCacheUsage) override;
		virtual ECommandResult::Type GetState(
			const TArray<FSourceControlChangelistRef>& InChangelists,
			TArray<FSourceControlChangelistStateRef>& OutState,
			EStateCacheUsage::Type InStateCacheUsage) override;
		virtual TArray<FSourceControlStateRef> GetCachedStateByPredicate(
			TFunctionRef<bool(const FSourceControlStateRef&)> Predicate) const override;

		// Operations.
		virtual ECommandResult::Type Execute(
			const FSourceControlOperationRef& InOperation,
			FSourceControlChangelistPtr InChangelist,
			const TArray<FString>& InFiles,
			EConcurrency::Type InConcurrency = EConcurrency::Synchronous,
			const FSourceControlOperationComplete& InOperationCompleteDelegate = FSourceControlOperationComplete()) override;
		virtual bool CanExecuteOperation(const FSourceControlOperationRef&) const override               { return true; }
		virtual bool CanCancelOperation(const FSourceControlOperationRef&) const override                { return false; }
		virtual void CancelOperation(const FSourceControlOperationRef&) override                         {}

		// Delegates.
		virtual FDelegateHandle RegisterSourceControlStateChanged_Handle(
			const FSourceControlStateChanged::FDelegate&) override                                       { return {}; }
		virtual void UnregisterSourceControlStateChanged_Handle(FDelegateHandle) override                {}

		// Branch / changelist stubs.
		virtual bool QueryStateBranchConfig(const FString&, const FString&) override                     { return false; }
		virtual void RegisterStateBranches(const TArray<FString>&, const FString&) override              {}
		virtual int32 GetStateBranchIndex(const FString&) const override                                 { return INDEX_NONE; }
		virtual bool GetStateBranchAtIndex(int32, FString&) const override                               { return false; }
		virtual TArray<FSourceControlChangelistRef> GetChangelists(EStateCacheUsage::Type) override;

		// Capability flags.
		virtual bool UsesLocalReadOnlyState() const override                                             { return false; }
		virtual bool UsesChangelists() const override                                                    { return bUsesChangelists; }
		virtual bool UsesUncontrolledChangelists() const override                                        { return false; }
		virtual bool UsesCheckout() const override                                                       { return true; }
		virtual bool UsesFileRevisions() const override                                                  { return true; }
		virtual bool UsesSnapshots() const override                                                      { return false; }
		// No `override` keyword: this is pure-virtual on some streams (e.g. FNR+Main+Inc)
		// but absent on others (e.g. Bulldog-Lyra). Omitting `override` lets the same
		// declaration satisfy the pure-virtual where it exists and be a harmless extra
		// member where it doesn't.
		virtual bool UsesSoftRevertOnDelete() const                                                      { return false; }
		virtual bool AllowsDiffAgainstDepot() const override                                             { return true; }
		virtual TOptional<bool> HasChangesToSync() const override                                        { return {}; }
		virtual TOptional<bool> HasChangesToCheckIn() const override                                     { return {}; }

		virtual void Tick() override                                                                     {}
		virtual TArray<TSharedRef<class ISourceControlLabel>> GetLabels(const FString&) const override   { return {}; }
#if SOURCE_CONTROL_WITH_SLATE
		virtual TSharedRef<SWidget> MakeSettingsWidget() const override                                  { return SNullWidget::NullWidget; }
#endif

	private:
		// Per-instance unique provider name so multiple fakes can be registered with
		// IModularFeatures without colliding when SetProvider() picks by name.
		FName InstanceName;
		TMap<FString, FFakeSourceControlStateData> StateByFile;
		TArray<FFakeChangelistData> ChangelistData;

		// Mirrors Perforce: reading changelists or their states with ForceUpdate clears the cached
		// changelists' files, and only a refresh that requests files states restores them.
		bool bChangelistFilesLoaded = true;
	};

	/// RAII helper that registers a FFakeSourceControlProvider as a modular feature,
	/// makes it the active source-control provider for the test, and restores the
	/// original provider on destruction. One per test that needs SC state.
	class FScopedFakeSourceControl
	{
	public:
		SOURCECONTROL_API FScopedFakeSourceControl();
		SOURCECONTROL_API ~FScopedFakeSourceControl();

		FScopedFakeSourceControl(const FScopedFakeSourceControl&) = delete;
		FScopedFakeSourceControl& operator=(const FScopedFakeSourceControl&) = delete;

		FFakeSourceControlProvider& GetFake() { return *Fake; }

	private:
		TUniquePtr<FFakeSourceControlProvider> Fake;
		FName PreviousProviderName;
	};

	/// RAII helper that replaces the registered pre-submit changelist validation delegate for its lifetime and restores
	/// the previous one on destruction, so a test does not depend on the validators the editor has installed.
	class FScopedFakeChangelistValidation
	{
	public:
		/// Registers a validator that reports InResult and InErrors for every changelist.
		explicit FScopedFakeChangelistValidation(EDataValidationResult InResult, TArray<FText> InErrors = {});

		/// Registers no validator.
		FScopedFakeChangelistValidation();

		~FScopedFakeChangelistValidation();

		FScopedFakeChangelistValidation(const FScopedFakeChangelistValidation&) = delete;
		FScopedFakeChangelistValidation& operator=(const FScopedFakeChangelistValidation&) = delete;

		/// Identifiers of the changelists the fake validator was asked to validate.
		TArray<FString> ValidatedChangelistIds;

		/// Whether the most recent validation request asked for a silent run.
		bool bLastValidationWasSilent = false;

	private:
		void Validate(FSourceControlChangelistPtr Changelist, FSourceControlValidationDelegateResult& OutResult);

		FSourceControlPreSubmitChangelistValidationExDelegate PreviousDelegate;
		EDataValidationResult Result = EDataValidationResult::NotValidated;
		TArray<FText> Errors;
	};

	/// RAII helper that registers a fake pre-submit files validator, or none, and restores
	/// the previous one on destruction, so a test does not depend on the validators the editor has installed.
	class FScopedFakeFilesValidation
	{
	public:
		/// Registers a validator that reports InResult, InErrors and InWarnings for every set of files.
		explicit FScopedFakeFilesValidation(EDataValidationResult InResult, TArray<FText> InErrors = {}, TArray<FText> InWarnings = {});

		/// Registers no validator.
		FScopedFakeFilesValidation();

		~FScopedFakeFilesValidation();

		FScopedFakeFilesValidation(const FScopedFakeFilesValidation&) = delete;
		FScopedFakeFilesValidation& operator=(const FScopedFakeFilesValidation&) = delete;

		/// Files of the most recent validation request.
		TArray<FString> ValidatedFiles;

		/// Whether the most recent validation request asked for a silent run.
		bool bLastValidationWasSilent = false;

	private:
		void Validate(TArray<FSourceControlStateRef>& States, FSourceControlValidationDelegateResult& OutResult);

		FSourceControlPreSubmitFilesValidationExDelegate PreviousDelegate;
		EDataValidationResult Result = EDataValidationResult::NotValidated;
		TArray<FText> Errors;
		TArray<FText> Warnings;
	};
}

#endif  // WITH_DEV_AUTOMATION_TESTS
