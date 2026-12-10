// Copyright Epic Games, Inc. All Rights Reserved.
// Use of this file is governed by the Unreal Engine End User License Agreement in LICENSE.txt (https://www.unrealengine.com/eula), unless a custom license from Epic governs your use.

#pragma once

#include "Containers/Map.h"
#include "Containers/Set.h"
#include "Containers/UnrealString.h"
#include "Delegates/Delegate.h"
#include "Internationalization/Text.h"
#include "Misc/Paths.h"
#include "Misc/Optional.h"
#include "Templates/Function.h"

#include "AIAssistantAgentSelection.h"
#include "AIAssistantConversationTypes.h"
#include "AIAssistantCurrentConfig.h"

class UAIAssistantContextUser;

namespace UE::AIAssistant
{
	// What a search for a program name did about the npm directory.
	enum class EExternalAgentNpmSearch : uint8
	{
		// The search did not get to the directory: PATH has the program, the platform is Mac or Linux, or
		// APPDATA is unset.
		NotConsidered,
		// The search looked in the directory after PATH.
		Searched,
		// The search did not look in the directory after PATH, because PATH has no node. When PATH has the
		// directory, the search of PATH looked in it.
		SkippedWithoutNode,
	};

	// What a search for a program name found, and where the search looked.
	struct FExternalAgentProgramSearch
	{
		// The full path of the program found, or an empty string.
		FString Program;
		// What the search did about the npm directory after PATH.
		EExternalAgentNpmSearch NpmSearch = EExternalAgentNpmSearch::NotConsidered;
	};

	// The editor services and project directory used to resolve and approve settings agents.
	struct FExternalAgentEnvironment
	{
		// Searches for a program name.
		TFunction<FExternalAgentProgramSearch(const FString&)> FindProgram;
		// Returns whether the user approved the command line with this approval key.
		TFunction<bool(const FString&)> IsApproved;
		// Asks the user to approve the agent, whose command is a full path, under the approval key
		// for the project directory.
		TFunction<void(const FExternalAgentLaunch&, const FString&, const FString&)> RequestApproval;
		// The agent's session starts here and reads the project's own agent configuration, so an
		// approval covers one project.
		FString ProjectDirectory = FPaths::ConvertRelativePathToFull(FPaths::ProjectDir());
	};

	// Returns the selected preset or Custom command. Custom commands have surrounding whitespace
	// trimmed, and Custom arguments exclude empty entries. Returns unset when the mode is off or
	// the Custom command is blank.
	TOptional<FExternalAgentLaunch> GetSelectedExternalAgent(const UAIAssistantContextUser& Settings);

	// Returns an approval key for the program path, arguments, and project directory.
	FString GetExternalAgentApprovalKey(const FExternalAgentLaunch& Agent, const FString& ProjectDirectory);

	// Returns the approval notification's detail: the command line, the project, and what the page
	// can make the agent do, escaped for the notification's rich text.
	FText GetExternalAgentApprovalDetail(const FExternalAgentLaunch& Agent, const FString& ProjectDirectory);

	// Returns the selected agent with a full program path when the user approved that command
	// line. Otherwise asks for approval when the program exists, and returns unset.
	TOptional<FExternalAgentLaunch> FindApprovedExternalAgent(
		const UAIAssistantContextUser& Settings, const FExternalAgentEnvironment& Environment);

	// Returns the agent FindApprovedExternalAgent would, except that while the selected agent cannot start, such as a
	// Custom full path to a missing program, RunningAgent goes on running, as long as it is still the approved program
	// it was.
	TOptional<FExternalAgentLaunch> FindApprovedExternalAgent(
		const UAIAssistantContextUser& Settings,
		const FExternalAgentEnvironment& Environment,
		const TOptional<FExternalAgentLaunch>& RunningAgent);

	// Describes what the assistant panel runs with these settings, or why it runs no agent. A
	// non-empty AgentConfigFile names the configuration file whose agent makes the panel ignore
	// the settings.
	FString DescribeExternalAgentStatus(
		const UAIAssistantContextUser& Settings,
		const FExternalAgentEnvironment& Environment,
		const FString& AgentConfigFile);

	// Uses the current settings and the editor's environment. RunningAgent is the agent the panel runs, if any.
	TOptional<FExternalAgentLaunch> FindApprovedExternalAgent(const TOptional<FExternalAgentLaunch>& RunningAgent);

	// Compares the program and arguments case-sensitively, matching the approval key.
	bool IsSameExternalAgent(const TOptional<FExternalAgentLaunch>& A, const TOptional<FExternalAgentLaunch>& B);

	// Broadcasts after the user approves a command line and the editor saves the approval.
	FSimpleMulticastDelegate& OnExternalAgentApproved();

	// Returns whether an approval notification for the command line this selection resolves to
	// waits for the user's answer. A request for another command line does not count.
	bool IsExternalAgentApprovalPending(const TOptional<FExternalAgentLaunch>& SelectedAgent);

	// Returns whether a refresh replaces the panel's browser with one that runs LoadedAgent. The
	// page stays while no panel is open, while it already runs that agent, and while the selected
	// agent's approval notification is pending and the configuration resolves no agent.
	bool ShouldReplaceExternalAgentBrowser(
		bool bHasBrowser,
		const TOptional<FExternalAgentLaunch>& LoadedAgent,
		const TOptional<FExternalAgentLaunch>& BrowserAgent,
		bool bSelectedAgentApprovalPending);

	// Lists the assistant service and each preset for the page's agent selector. A preset's status
	// comes from resolving its own command, whether or not the settings select it, and resolving asks
	// for no approval. The selection is the preset that runs RunningAgent, Custom for an agent no
	// preset runs, or the service when RunningAgent is unset, so the page follows what the panel runs
	// rather than a switch that is still waiting. The agent the settings ask for comes alongside. A
	// non-empty AgentConfigFile locks the selector.
	FAvailableAgents GetAvailableAgents(
		const UAIAssistantContextUser& Settings,
		const FExternalAgentEnvironment& Environment,
		const FString& AgentConfigFile,
		const TOptional<FExternalAgentLaunch>& RunningAgent);

	// Uses the current settings, the editor's environment and the configuration file.
	FAvailableAgents GetAvailableAgents(const TOptional<FExternalAgentLaunch>& RunningAgent);

	// Returns whether the preset AgentId would start RunningAgent, with its command as written or as
	// found, so its settings have not changed since RunningAgent started.
	bool DoesPresetRunAgent(
		const UAIAssistantContextUser& Settings,
		const FExternalAgentEnvironment& Environment,
		const FString& AgentId,
		const TOptional<FExternalAgentLaunch>& RunningAgent);

	// Applies the page's agent selection by its ID from GetAvailableAgents: "eda" turns external-agent
	// mode off, and a preset turns it on with that preset. Reports the change to the settings'
	// listeners, which switch the panel and ask for approval. Returns false, changing nothing, for an
	// unknown ID.
	bool SelectExternalAgent(UAIAssistantContextUser& Settings, const FString& AgentId);

	// Uses the current settings and saves them.
	void SelectExternalAgent(const FString& AgentId);

	// Returns whether the page's selection of AgentId waits for the user to confirm it. Every
	// external agent does, because the page can only ask: a compromised page could otherwise start
	// driving a local agent the user approved earlier. The service applies at once.
	bool NeedsAgentSelectionConfirmation(const FString& AgentId);

	// Returns whether the settings select AgentId already: the service while external-agent mode
	// is off, or that preset while it is on. Selecting it again changes nothing.
	bool IsSelectedAgent(const UAIAssistantContextUser& Settings, const FString& AgentId);

	// The confirmation's text for the page's selection of an agent.
	struct FAgentSelectionConfirmationText
	{
		FText Title;
		// Escaped for the notification's rich text.
		FText Detail;
		// The program found, while it is not yet approved, so Switch can approve the command line the
		// user was shown.
		TOptional<FExternalAgentLaunch> AgentToApprove;
		// The approval key of the program found, whether or not it is approved yet.
		FString ApprovalKey;
	};

	// Returns the confirmation's text for AgentId from the settings, so nothing the page sends reaches
	// it. Shows the full path of the program Environment finds, as the run approval does, or the
	// command as written when none is found. Returns unset for an unknown ID.
	TOptional<FAgentSelectionConfirmationText> GetAgentSelectionConfirmationText(
		const UAIAssistantContextUser& Settings, const FString& AgentId, const FExternalAgentEnvironment& Environment);

	// Applies the page's selection of the service at once, and shows a confirmation for an external
	// agent that applies the selection only when the user accepts it. Selecting what already runs
	// changes nothing, and repeating the selection being confirmed keeps that confirmation.
	void RequestAgentSelection(const FString& AgentId);

	// Broadcasts after the user declines the page's selection, or the editor ignores it, so the page
	// can be told again what the panel runs.
	FSimpleMulticastDelegate& OnExternalAgentSelectionDeclined();

	// Broadcasts after the user confirms a switch the page asked for. The settings change alone does not
	// refresh the panel when the previous preset ran the same command, so listeners refresh it, which
	// starts the agent or asks to approve it.
	FSimpleMulticastDelegate& OnAgentSelectionConfirmed();

	// Paces the confirmations of the page's agent selections. One shows at a time and a newer
	// selection replaces it, so a button on a replaced confirmation does nothing. After the page
	// withdraws a confirmation, its next request waits ConfirmDelaySeconds, so it cannot stack up
	// prompts by asking and withdrawing.
	class FAgentSelectionConfirmations
	{
	public:
		// Seconds before Switch responds, so a click aimed at the page cannot land on it.
		static constexpr double ConfirmDelaySeconds = 1.0;

		// Returns the serial of a new confirmation to show for AgentId, replacing any shown one, or
		// unset within ConfirmDelaySeconds of a withdrawal, so a page cannot stack up prompts by
		// asking and withdrawing.
		TOptional<uint32> HandleRequested(const FString& AgentId, double NowSeconds);

		// Returns whether Switch on the confirmation with this serial responds at NowSeconds.
		bool IsConfirmEnabled(uint32 Serial, double NowSeconds) const;

		// Returns whether the confirmation showing is for AgentId.
		bool IsPendingFor(const FString& AgentId) const;

		// Whether a confirmation is being shown, for any agent.
		bool HasPending() const { return Pending.IsSet(); }

		// Returns the selection to apply when the confirmation with this serial is the one showing and
		// Switch responds.
		TOptional<FString> HandleConfirmed(uint32 Serial, double NowSeconds);

		// Returns whether the confirmation with this serial was the one showing.
		bool HandleDeclined(uint32 Serial);

		// Forgets the confirmation showing because the page moved on: it selected the service or what
		// already runs.
		void HandleWithdrawn(double NowSeconds);

	private:
		struct FPending
		{
			uint32 Serial = 0;
			FString AgentId;
			double ShownSeconds = 0.0;
		};
		TOptional<FPending> Pending;
		uint32 LastSerial = 0;
		TOptional<double> WithdrawnSeconds;
	};

	// Turns external-agent mode off when the settings still resolve to the command line the user
	// declined, however they spell it, and reports the change to the settings' listeners. Returns
	// whether the settings changed.
	bool TurnOffDeclinedExternalAgent(
		UAIAssistantContextUser& Settings, const FString& DeclinedApprovalKey, const FExternalAgentEnvironment& Environment);

	// Searches the absolute directories in PathVariable for the program. On Windows, a name
	// without an extension also matches each extension in PathExtVariable, as cmd.exe does,
	// so an npm .cmd shim resolves. On Mac and Linux, only a file with execute permission matches.
	FString FindProgramOnPath(
		const FString& Name, const FString& PathVariable, const FString& PathExtVariable);

	// Searches PathVariable as FindProgramOnPath does. On Windows, when PathVariable does not have
	// the program, the function also searches AppDataVariable\npm. The Node.js installer configures
	// npm to install the programs of global packages there, and adds that directory to PATH only
	// for the account that ran the installer. Those programs start node by name, so the function
	// searches the directory only when PathVariable has node. The result tells whether the function
	// searched the directory, or skipped it because PathVariable has no node.
	FExternalAgentProgramSearch FindProgramOnPathOrInNpmDirectory(
		const FString& Name, const FString& PathVariable, const FString& PathExtVariable, const FString& AppDataVariable);

	// Approval notifications waiting for the user's answer, by approval key.
	class FExternalAgentApprovalRequests
	{
	public:
		bool Contains(const FString& ApprovalKey) const;
		// Dismiss closes the request's notification.
		void Add(const FString& ApprovalKey, TFunction<void()> Dismiss = nullptr);
		void Remove(const FString& ApprovalKey);
		// Dismisses and forgets the request for ApprovalKey, once its command line is approved another
		// way, so Don't Allow on its notification cannot turn the approved agent off.
		void Dismiss(const FString& ApprovalKey);
		// Returns whether a request is pending for the command line this selection resolves to.
		bool IsPendingFor(const TOptional<FExternalAgentLaunch>& SelectedAgent, const FExternalAgentEnvironment& Environment) const;
		// Dismisses and forgets the requests for every other command line, so Allow or Don't Allow
		// on an old notification cannot act on an agent the settings no longer select.
		void DismissOthers(const TOptional<FExternalAgentLaunch>& SelectedAgent, const FExternalAgentEnvironment& Environment);

	private:
		TMap<FString, TFunction<void()>> Requests;
	};

	// Delays browser replacement while a turn runs. Rebuilding during a turn can discard the
	// reply to the tool call that changed the agent settings.
	class FExternalAgentSwitchWait
	{
	public:
		// The page can report Complete between model rounds while tool work continues.
		static constexpr double NextRoundWaitSeconds = 3.0;
		// The wait expires after this interval without conversation events, starting no earlier
		// than the most recent switch request, even if a turn is unfinished.
		static constexpr double MaxWaitSeconds = 120.0;

		void HandleConversationUpdated(const FConversationUpdateEvent& Event, double NowSeconds);

		// Each request restarts the timeout, so an older request cannot cut a later one short.
		void HandleSwitchRequested(double NowSeconds);

		// Returns whether the requested switch still waits at NowSeconds.
		bool ShouldWait(double NowSeconds) const;

		// Forgets every turn, for a new page.
		void Reset();

	private:
		// Conversations the page reported started and not yet complete or stopped.
		TSet<FConversationId> GeneratingConversations;
		// Conversations the page reported stopped. The Complete it sends right after ends no round.
		TSet<FConversationId> StoppedConversations;
		TOptional<double> LastCompleteSeconds;
		TOptional<double> LastEventSeconds;
		double RequestedSeconds = 0.0;
	};
}
