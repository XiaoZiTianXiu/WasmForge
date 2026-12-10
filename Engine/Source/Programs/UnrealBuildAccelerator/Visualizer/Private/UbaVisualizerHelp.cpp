// Copyright Epic Games, Inc. All Rights Reserved.
// Use of this file is governed by the Unreal Engine End User License Agreement in LICENSE.txt (https://www.unrealengine.com/eula), unless a custom license from Epic governs your use.
#include "UbaVisualizer.h"
#include "UbaVersion.h"
#include "UbaNetworkBackendTcp.h"

namespace uba
{
	void Visualizer::ShowHelp()
	{
		Unselect();
		m_helpVisible = true;
		m_selectionPinned = true;
		m_tooltipScroll = 0;
		m_tooltipScrollRemainder = 0;
		m_tooltipZoomRemainder = 0;
		auto button = GetSummaryButtonRect(Button_Help);
		m_tooltipAnchor = {button.right, button.bottom - 12};
		Redraw(false);
	}

	void Visualizer::BuildHelpTooltip(TooltipReport& report, bool mac)
	{
		report = {};
		report.wrapAtWords = true;
		report.maxWidth = 680;
		auto section = [&](StringView title) { report.Add(TooltipReport::Section, title); };
		auto tip = [&](StringView gesture, StringView action) { report.Add(TooltipReport::Pair, gesture, action); };
		report.Add(TooltipReport::Title, TCV("UbaVisualizer · Help"));
		tip(TCV("Version"), ToView(GetVersionString()));
		StringBuffer<> value;
		tip(TCV("Trace formats"), value.Appendf(TC("v%u – v%u"), TraceReadCompatibilityVersion, TraceVersion));
		report.Add(TooltipReport::Note, TCV("Scroll this card to see more. Press Esc or click outside to close. The build keeps running."));
		section(TCV("Navigate and zoom"));
		tip(TCV("Scroll"), mac ? TCV("Move vertically; two-finger trackpad scrolling also moves horizontally.") : TCV("Move vertically through sessions and process lanes."));
		tip(TCV("Drag empty canvas"), TCV("Pan the view. Middle-button dragging also pans."));
		tip(TCV("Ctrl + scroll on titles"), TCV("Resize title, summary and timeline text. Process text has its own size."));
		tip(TCV("Ctrl + scroll on graphs"), TCV("Change graph height without changing process lanes. Graphs and processes share the same time axis."));
		tip(TCV("Ctrl + scroll on processes"), TCV("Zoom process time and lane height around the pointer. The first section under the pointer owns the gesture until Ctrl is released."));
		tip(TCV("Shift + scroll"), TCV("Zoom time horizontally around the pointer. Manual time zoom turns off automatic horizontal fitting; restore it in View > Timeline and guides."));
		if (mac)
		{
			tip(TCV("Cmd + scroll"), TCV("Also zooms time horizontally."));
			tip(TCV("Pinch on trackpad"), TCV("Resize the section under the pointer, like Ctrl + scroll."));
		}
		section(TCV("Views, layers and helpers"));
		tip(TCV("View / Ctrl+L"), TCV("Switch views, toggle common layers, choose graph heights and manage helpers directly. Only less-used controls live under Advanced display. Ctrl + scroll on a graph also changes its height."));
		tip(TCV("Ctrl+Tab"), TCV("Switch between Overview and Active Work. View offers both modes explicitly; choose Overview to return from Active Work."));
		tip(TCV("Active Work"), TCV("Only unfinished processes are shown. Rows expand as work finishes and text fades in. Ctrl + scroll adjusts their maximum height."));
		tip(TCV("Click a session title"), TCV("Expand or collapse that session. Info shows details; the adjacent link opens the helper's client page when available."));
		tip(TCV("Expand / collapse all"), TCV("Expand all helpers and Collapse all helpers are directly in View and the helper context menu. They do not affect the main session. Automatic/new-helper collapse options are alongside them."));
		section(TCV("Inspect, select and copy"));
		tip(TCV("Trace tabs"), TCV("New builds are selected automatically, except during explicit replay. Click a tab to revisit a build. +N opens the full trace list when space is tight; its number counts hidden tabs. A single trace only shows its pin."));
		tip(TCV("Pin a trace"), TCV("Use the pin beside the header controls, or the pin inside a tab. The selected pinned trace keeps focus when new builds start. Pinned traces stay available after their build exits. Unpin to release them. Pins last until this visualizer closes; Save trace writes a permanent file."));
		tip(TCV("Hover"), TCV("Inspect a process, graph sample, Info button or error count. Double-click the same target to pin its details; a single left-button drag remains available for panning."));
		tip(TCV("Pinned details"), TCV("The accent outline and Pinned label confirm it is locked. Scroll moves inside the card; Ctrl + scroll or the context menu's - / + buttons change and remember its font size."));
		tip(TCV("Drag text / Shift-click"), TCV("Select text or extend the selection. Right-click for copy commands."));
		tip(mac ? TCV("Cmd+C / Cmd+A") : TCV("Ctrl+C / Ctrl+A"), TCV("Copy selected text / select all details. Copy all details in the menu includes offscreen rows."));
		tip(TCV("File paths in errors"), TCV("Hover to underline a path; click to open it, or right-click to copy its path. Missing local files can still be copied."));
		tip(TCV("First error"), TCV("Errors can open automatically on the first failure. Toggle Pop up the first error directly in the three-dot menu."));
		section(TCV("Find and replay"));
		tip(TCV("Type in Overview"), TCV("Filter process descriptions and breadcrumbs, or work entries. Space separates terms; every term must match. Backspace edits; Esc clears. Compact view below the filter hides empty lanes and session details, including matches in collapsed helpers. Close pinned details first."));
		tip(TCV("Click the bottom timeline"), TCV("Seek within a recorded or locally readable trace. Network streams cannot seek."));
		tip(TCV("Space"), TCV("Pause or resume playback. For a completed trace, use the three-dot menu > Replay from start."));
		tip(mac ? TCV("+ / -") : TCV("Keypad + / -"), TCV("Increase or decrease replay speed. The three-dot menu has replay and jump-to-end actions directly."));
		tip(TCV("? / F1"), TCV("Open this card again. The three-dot menu has playback, appearance and preference controls directly. Right-click opens a styled menu with zoom controls for the hovered item."));
		section(TCV("Command line"));
		if (mac)
		{
			tip(TCV("UbaVisualizer \"trace.uba\""), TCV("Open a recording; pass the file path as the first argument. Quote paths containing spaces."));
			tip(TCV("No arguments"), TCV("Listen for live sessions on the Default channel."));
			report.Add(TooltipReport::Note, TCV("The macOS launcher currently accepts a positional trace path, not the Windows switches. Use Replay from start in the three-dot menu; settings are in ~/.epic/UbaVisualizerConfig.toml."));
		}
		else
		{
			report.Add(TooltipReport::Note, TCV("Use -name=value syntax. Quote file paths containing spaces. With no source specified, listen on the Default channel."));
			tip(TCV("trace.uba / -file=<path>"), TCV("Open a recorded trace. A positional file path is also accepted."));
			tip(TCV("-replay[=<speed>]"), TCV("Replay incrementally; the optional integer speed defaults to 1."));
			tip(TCV("-listen[=<channel>]"), TCV("Listen for session announcements; the channel defaults to Default."));
			tip(TCV("-host=<host>[:<port>]"), value.Clear().Appendf(TC("Connect to a remote UBA host; the default port is %u."), DefaultPort));
			tip(TCV("-port=<port>"), TCV("Set the remote connection port separately."));
			tip(TCV("-named=<name>"), TCV("Attach to a named trace memory buffer."));
			tip(TCV("-config=<path>"), TCV("Use a specific configuration file."));
			tip(TCV("-parent=<hwnd>"), TCV("Embed in a Windows parent window, using its host-supplied handle. Active Work is the default embedded view."));
			tip(TCV("-nocopy"), TCV("Run this executable directly instead of copying it to the temporary directory first."));
			tip(TCV("-d2d / -gdi"), TCV("Choose Direct2D or the GDI fallback renderer."));
			tip(TCV("-ownerPid / -ownerId"), TCV("Integration arguments, supplied as -ownerPid=<pid> and -ownerId=<id>, for identifying the owning build process."));
			tip(TCV("-help"), TCV("Show command-line usage and exit."));
			report.Add(TooltipReport::Text, TCV("Example: UbaVisualizer.exe -file=\"C:\\Traces\\Build.uba\" -replay=2 -nocopy"));
		}
	}

	void Visualizer::PaintHelpTooltip(PaintContext& context)
	{
		if (m_helpReport.rows.empty()) BuildHelpTooltip(m_helpReport, !PLATFORM_WINDOWS);
		PaintTooltipReport(context, m_helpReport);
	}
}
