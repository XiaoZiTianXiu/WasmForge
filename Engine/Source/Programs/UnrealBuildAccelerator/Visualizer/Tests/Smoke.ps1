# Copyright Epic Games, Inc. All Rights Reserved.
# Use of this file is governed by the Unreal Engine End User License Agreement in LICENSE.txt (https://www.unrealengine.com/eula), unless a custom license from Epic governs your use.

param(
    [Parameter(Mandatory=$true)][string]$Exe,
    [Parameter(Mandatory=$true)][string]$Trace,
    [Parameter(Mandatory=$true)][string]$Config,
    [Parameter(Mandatory=$true)][string]$Output,
    [int]$Frames = 120,
    [switch]$Replay,
    [switch]$Listen,
    [switch]$GDI,
    [switch]$PauseAfterLoad,
    [switch]$CheckLayers,
    [switch]$CheckOptions,
    [switch]$CheckTraceChooser,
    [switch]$ObservePanel,
    [switch]$Embedded,
    [switch]$MeasureTooltip,
    [switch]$MeasureSessionTooltip,
    [switch]$CheckErrors,
	[switch]$CheckErrorEditing,
    [switch]$CheckDetailEditing,
	[switch]$CheckHelp,
    [int]$PinTooltipX = 42,
    [int]$PinTooltipY = 51,
    [int]$ErrorHoverX = 175,
    [switch]$Exercise
)
$ErrorActionPreference = 'Stop'
Add-Type -AssemblyName System.Drawing
Add-Type @'
using System;
using System.Runtime.InteropServices;
using System.Text;
using System.Threading;
public static class VisualizerWindow {
    [DllImport("user32.dll", CharSet=CharSet.Unicode)] static extern IntPtr CreateWindowEx(uint ex, string cls, string title, uint style, int x, int y, int w, int h, IntPtr parent, IntPtr menu, IntPtr instance, IntPtr param);
    [StructLayout(LayoutKind.Sequential)] struct Msg { public IntPtr Window; public uint Message; public UIntPtr WParam; public IntPtr LParam; public uint Time; public Point Point; public uint Private; }
    [DllImport("user32.dll")] static extern int GetMessage(out Msg msg, IntPtr window, uint first, uint last);
    [DllImport("user32.dll")] static extern bool TranslateMessage(ref Msg msg);
    [DllImport("user32.dll")] static extern IntPtr DispatchMessage(ref Msg msg);
    [DllImport("user32.dll")] static extern bool EnumChildWindows(IntPtr parent, EnumProc callback, IntPtr data);
    [DllImport("user32.dll")] public static extern int GetWindowLong(IntPtr h, int index);
    [DllImport("user32.dll")] public static extern bool SetWindowPos(IntPtr h, IntPtr after, int x, int y, int w, int hgt, uint flags);
    public static IntPtr CreateTestHost() {
        IntPtr host = IntPtr.Zero; var ready = new ManualResetEvent(false);
        var thread = new Thread(() => {
            host = CreateWindowEx(0, "STATIC", "UBA embedding test", 0x10cf0000, 80, 80, 1116, 489, IntPtr.Zero, IntPtr.Zero, IntPtr.Zero, IntPtr.Zero);
            ready.Set(); Msg msg; while (GetMessage(out msg, IntPtr.Zero, 0, 0) > 0) { TranslateMessage(ref msg); DispatchMessage(ref msg); }
        });
        thread.IsBackground = true; thread.Start(); ready.WaitOne(5000); return host;
    }
    public static IntPtr FindChild(IntPtr host, int pid) {
        IntPtr result = IntPtr.Zero;
        EnumChildWindows(host, (h, l) => { uint p; GetWindowThreadProcessId(h, out p); if (p == pid) { result = h; return false; } return true; }, IntPtr.Zero);
        return result;
    }
    [StructLayout(LayoutKind.Sequential)] public struct Rect { public int Left, Top, Right, Bottom; }
    [DllImport("user32.dll")] public static extern bool GetClientRect(IntPtr h, out Rect r);
    [DllImport("user32.dll")] public static extern bool PrintWindow(IntPtr h, IntPtr dc, uint flags);
    [DllImport("user32.dll")] public static extern bool RedrawWindow(IntPtr h, IntPtr r, IntPtr region, uint flags);
    [DllImport("user32.dll")] public static extern IntPtr SendMessage(IntPtr h, uint msg, IntPtr w, IntPtr l);
    [DllImport("user32.dll")] public static extern bool PostMessage(IntPtr h, uint msg, IntPtr w, IntPtr l);
    [DllImport("user32.dll")] private static extern int GetClassName(IntPtr h, StringBuilder text, int count);
    [StructLayout(LayoutKind.Sequential)] private struct MenuBarInfo { public uint Size; public Rect Rect; public IntPtr Menu, Window; public uint Flags; }
    [DllImport("user32.dll")] private static extern bool GetMenuBarInfo(IntPtr h, int obj, int item, ref MenuBarInfo info);
    [DllImport("user32.dll")] private static extern int GetMenuItemCount(IntPtr menu);
    [DllImport("user32.dll")] private static extern uint GetMenuItemID(IntPtr menu, int position);
    [DllImport("user32.dll")] private static extern IntPtr GetSubMenu(IntPtr menu, int position);
    [DllImport("user32.dll", CharSet=CharSet.Unicode)] private static extern int GetMenuString(IntPtr menu, uint item, StringBuilder text, int max, uint flags);
    public static bool VerifyErrorMenu(IntPtr popup) {
        var info = new MenuBarInfo { Size = (uint)Marshal.SizeOf<MenuBarInfo>() };
        if (!GetMenuBarInfo(popup, -4, 0, ref info) || GetMenuItemCount(info.Menu) != 6) return false;
        var label = new StringBuilder(128); GetMenuString(info.Menu, 1, label, 128, 0x400);
        return label.ToString() == "Copy path";
    }
    public static bool VerifyDetailMenu(IntPtr popup) {
        var info = new MenuBarInfo { Size = (uint)Marshal.SizeOf<MenuBarInfo>() };
        if (!GetMenuBarInfo(popup, -4, 0, ref info) || GetMenuItemCount(info.Menu) != 3) return false;
        var label = new StringBuilder(128); GetMenuString(info.Menu, 1, label, 128, 0x400);
        return label.ToString() == "Copy all details";
    }
    public static IntPtr FindPopup(int pid) {
        IntPtr result = IntPtr.Zero;
        EnumWindows((h, l) => { uint p; GetWindowThreadProcessId(h, out p); var name = new StringBuilder(32); GetClassName(h, name, 32);
            if (p == pid && name.ToString() == "#32768") { result = h; return false; } return true; }, IntPtr.Zero);
        return result;
    }
    public static bool VerifyLayers(IntPtr popup) {
        var info = new MenuBarInfo { Size = (uint)Marshal.SizeOf<MenuBarInfo>() };
        if (!GetMenuBarInfo(popup, -4, 0, ref info) || GetMenuItemCount(info.Menu) != 22) return false;
        if (GetMenuItemID(info.Menu, 0) != 1025 || GetMenuItemID(info.Menu, 1) != 1017) return false;
        uint[] common = {12, 1010, 13, 1005, 1006, 1007};
        for (int i = 0; i < common.Length; ++i)
            if (GetMenuItemID(info.Menu, 3 + i) != common[i]) return false;
        for (int i = 0; i < 4; ++i)
            if (GetMenuItemID(info.Menu, 10 + i) != 1020 + i) return false;
        for (int i = 0; i < 21; ++i) if (GetSubMenu(info.Menu, i) != IntPtr.Zero) return false;
        if (GetSubMenu(info.Menu, 21) == IntPtr.Zero || GetMenuItemID(info.Menu, 15) != 1014 || GetMenuItemID(info.Menu, 16) != 1015) return false;
        return true;
    }
    public static bool VerifyOptions(IntPtr popup) {
        var info = new MenuBarInfo { Size = (uint)Marshal.SizeOf<MenuBarInfo>() };
        if (!GetMenuBarInfo(popup, -4, 0, ref info) || GetMenuItemCount(info.Menu) != 20) return false;
        for (int i = 0; i < 20; ++i) if (GetSubMenu(info.Menu, i) != IntPtr.Zero) return false;
        if (GetMenuItemID(info.Menu, 0) != 8 || GetMenuItemID(info.Menu, 4) != 1026 || GetMenuItemID(info.Menu, 5) != 27) return false;
        return true;
    }
    public static bool VerifyTraceChooser(IntPtr popup) {
        var info = new MenuBarInfo { Size = (uint)Marshal.SizeOf<MenuBarInfo>() };
        if (!GetMenuBarInfo(popup, -4, 0, ref info) || GetMenuItemCount(info.Menu) < 3) return false;
        for (int i = 0; i < GetMenuItemCount(info.Menu); ++i)
            if (GetMenuItemID(info.Menu, i) != 3000 + i) return false;
        return true;
    }
    public static bool VerifyActiveWorkMenu(IntPtr popup) {
        var info = new MenuBarInfo { Size = (uint)Marshal.SizeOf<MenuBarInfo>() };
        return GetMenuBarInfo(popup, -4, 0, ref info) && GetMenuItemCount(info.Menu) == 5 &&
            GetMenuItemID(info.Menu, 0) == 1025 && GetMenuItemID(info.Menu, 1) == 1017 &&
            GetMenuItemID(info.Menu, 3) == 1019;
    }
    [DllImport("user32.dll")] public static extern bool ShowWindow(IntPtr h, int command);
    [StructLayout(LayoutKind.Sequential)] public struct Point { public int X, Y; }
    [DllImport("user32.dll")] public static extern bool ClientToScreen(IntPtr h, ref Point p);
    [DllImport("user32.dll")] public static extern bool GetCursorPos(out Point p);
    [DllImport("user32.dll")] public static extern bool SetCursorPos(int x, int y);
    private delegate bool EnumProc(IntPtr h, IntPtr l);
    [DllImport("user32.dll")] private static extern bool EnumWindows(EnumProc callback, IntPtr l);
    [DllImport("user32.dll")] private static extern uint GetWindowThreadProcessId(IntPtr h, out uint process);
    public static IntPtr Find(int pid) {
        IntPtr result = IntPtr.Zero;
        EnumWindows((h, l) => { uint p; GetWindowThreadProcessId(h, out p); if (p == pid) { result = h; return false; } return true; }, IntPtr.Zero);
        return result;
    }
}
'@
$arguments = @('-nocopy', "-file=`"$Trace`"", "-config=`"$Config`"")
if ($Listen) { $arguments = @('-nocopy', "-listen=`"$Trace`"", "-config=`"$Config`"") }
$testHost = [IntPtr]::Zero
if ($Embedded) {
    $testHost = [VisualizerWindow]::CreateTestHost()
    if ($testHost -eq 0) { throw 'Could not create test embedding host' }
    $arguments += "-parent=$($testHost.ToInt64().ToString('x8'))"
}
if ($Replay) { $arguments += '-replay=4' }
if ($GDI) { $arguments += '-gdi' }
$app = Start-Process -FilePath $Exe -ArgumentList $arguments -PassThru -WindowStyle Hidden
try {
    $deadline = [DateTime]::UtcNow.AddSeconds(15)
    do {
        Start-Sleep -Milliseconds 100
        $app.Refresh()
        if ($app.HasExited) { throw "Visualizer exited with $($app.ExitCode)" }
        $handle = if ($Embedded) { [VisualizerWindow]::FindChild($testHost, $app.Id) } else { [VisualizerWindow]::Find($app.Id) }
    } while ($handle -eq 0 -and [DateTime]::UtcNow -lt $deadline)
    if ($handle -eq 0) { throw 'Visualizer window was not created' }
    if ($Embedded) {
        $style = [VisualizerWindow]::GetWindowLong($handle, -16)
        if (($style -band 0x40000000) -eq 0 -or ($style -band 0x00c40000) -ne 0) { throw 'Embedded visualizer is not a borderless child' }
        [void][VisualizerWindow]::SetWindowPos($handle, [IntPtr]::Zero, 0, 0, 1100, 450, 0x40)
    }
    [void][VisualizerWindow]::ShowWindow($handle, 4)
    Start-Sleep -Milliseconds 700
    if ($PauseAfterLoad) {
        [void][VisualizerWindow]::SendMessage($handle, 0x0100, [IntPtr]32, [IntPtr]::Zero)
    }
    function CaptureWindow([string]$path, [IntPtr]$targetHandle = $handle) {
        [void][VisualizerWindow]::RedrawWindow($targetHandle, [IntPtr]::Zero, [IntPtr]::Zero, 0x101)
        $rect = New-Object VisualizerWindow+Rect
        [void][VisualizerWindow]::GetClientRect($targetHandle, [ref]$rect)
        $bitmap = New-Object Drawing.Bitmap ($rect.Right), ($rect.Bottom)
        $graphics = [Drawing.Graphics]::FromImage($bitmap)
        $dc = $graphics.GetHdc()
        try { [void][VisualizerWindow]::PrintWindow($targetHandle, $dc, 3) }
        finally { $graphics.ReleaseHdc($dc) }
        try { $bitmap.Save($path, [Drawing.Imaging.ImageFormat]::Png) }
        finally { $graphics.Dispose(); $bitmap.Dispose() }
    }
    $panelCpu = $null
    if ($ObservePanel) {
        if (!$Replay -or $PauseAfterLoad) { throw '-ObservePanel requires an unpaused -Replay' }
        $app.Refresh()
        $panelStartCpu = $app.TotalProcessorTime.TotalMilliseconds
        $panelWatch = [Diagnostics.Stopwatch]::StartNew()
        # Follow the 39.9-second fixture at 4x, including the dense-to-readable drain.
        # One capture per second; no forced-redraw loop during this sample.
        1..11 | ForEach-Object {
            Start-Sleep -Milliseconds 1000
            CaptureWindow ([IO.Path]::ChangeExtension($Output, ".panel-$_.png"))
        }
        $app.Refresh()
        $panelCpu = [Math]::Round(($app.TotalProcessorTime.TotalMilliseconds - $panelStartCpu) / $panelWatch.Elapsed.TotalSeconds, 3)
    }
    $layersVerified = $false
    if ($CheckLayers -or $CheckTraceChooser -or $CheckOptions) {
        $clientRect = New-Object VisualizerWindow+Rect
        [void][VisualizerWindow]::GetClientRect($handle, [ref]$clientRect)
        # All header menus are rendered synchronously inside the Visualizer.
		$click = [IntPtr](($clientRect.Right - 80) -bor (28 -shl 16))
        $kind = if ($CheckTraceChooser) { 3 } elseif ($CheckOptions) { 2 } else { 1 }
        [void][VisualizerWindow]::SendMessage($handle, 0x0404, [IntPtr]$kind, $click)
        try {
            $layersVerified = [VisualizerWindow]::FindPopup($app.Id) -eq 0
            CaptureWindow ([IO.Path]::ChangeExtension($Output, '.layers-menu.png'))
            if (!$layersVerified) { throw 'Custom View/options/trace chooser validation failed' }
            CaptureWindow ([IO.Path]::ChangeExtension($Output, '.menu-background.png'))
        }
        finally {
            [void][VisualizerWindow]::SendMessage($handle, 0x001F, [IntPtr]::Zero, [IntPtr]::Zero)
            [void][VisualizerWindow]::SendMessage($handle, 0x0100, [IntPtr]27, [IntPtr]::Zero)
        }
    }
    if ($Exercise -or $CheckErrors -or $CheckErrorEditing -or $CheckDetailEditing -or $CheckHelp) {
        # Save and dismiss the default-on first-error popup before manually testing hover/pin.
        CaptureWindow ([IO.Path]::ChangeExtension($Output, '.initial.png'))
        if (!$CheckErrorEditing) { [void][VisualizerWindow]::SendMessage($handle, 0x0100, [IntPtr]27, [IntPtr]::Zero) }
        $previousCursor = New-Object VisualizerWindow+Point
        [void][VisualizerWindow]::GetCursorPos([ref]$previousCursor)
        function MoveTo([int]$x, [int]$y) {
            $point = New-Object VisualizerWindow+Point
            $point.X = $x; $point.Y = $y
            [void][VisualizerWindow]::ClientToScreen($handle, [ref]$point)
            [void][VisualizerWindow]::SetCursorPos($point.X, $point.Y)
            [void][VisualizerWindow]::SendMessage($handle, 0x0200, [IntPtr]::Zero, [IntPtr]($x -bor ($y -shl 16)))
            Start-Sleep -Milliseconds 50
        }
        function ClickAt([int]$x, [int]$y) {
            MoveTo $x $y
            $position = [IntPtr]($x -bor ($y -shl 16))
            [void][VisualizerWindow]::SendMessage($handle, 0x0201, [IntPtr]::Zero, $position)
            [void][VisualizerWindow]::SendMessage($handle, 0x0202, [IntPtr]::Zero, $position)
            [void][VisualizerWindow]::RedrawWindow($handle, [IntPtr]::Zero, [IntPtr]::Zero, 0x101)
        }
        try {
			if ($CheckHelp) {
				$helpClient = New-Object VisualizerWindow+Rect
				[void][VisualizerWindow]::GetClientRect($handle, [ref]$helpClient)
				ClickAt ($helpClient.Right - 12) 12
				CaptureWindow ([IO.Path]::ChangeExtension($Output, '.help.png'))
				[void][VisualizerWindow]::SendMessage($handle, 0x020A, [IntPtr]((-1200 -shl 16) -bor 8), [IntPtr]::Zero)
				CaptureWindow ([IO.Path]::ChangeExtension($Output, '.help-scrolled.png'))
				[void][VisualizerWindow]::SendMessage($handle, 0x0100, [IntPtr]27, [IntPtr]::Zero)
				CaptureWindow ([IO.Path]::ChangeExtension($Output, '.help-closed.png'))
				[void][VisualizerWindow]::SendMessage($handle, 0x0100, [IntPtr]112, [IntPtr]::Zero)
			}
            if ($CheckDetailEditing) {
                ClickAt $PinTooltipX $PinTooltipY
                $pinnedCapture = [IO.Path]::ChangeExtension($Output, '.detail-pinned.png')
                CaptureWindow $pinnedCapture
                # Locate the painted card (it may be clamped to the top for a long
                # session/process summary). The exact same test works in both themes.
                $card = [Drawing.Bitmap]::new($pinnedCapture)
                $textX = -1; $textY = -1
                try {
                    $backgrounds = @([Drawing.Color]::FromArgb(43, 51, 62).ToArgb(), [Drawing.Color]::White.ToArgb())
                    for ($y = 1; $y -lt $card.Height - 25 -and $textX -lt 0; ++$y) {
                        for ($x = 8; $x -lt $card.Width - 100; $x += 4) {
                            $color = $card.GetPixel($x, $y).ToArgb()
                            if ($color -notin $backgrounds) { continue }
                            if ($card.GetPixel($x + 80, $y).ToArgb() -ne $color -or $card.GetPixel($x + 40, $y + 3).ToArgb() -ne $color) { continue }
                            while ($x -gt 0 -and $card.GetPixel($x - 1, $y).ToArgb() -eq $color) { --$x }
                            $textX = $x + 8; $textY = $y + 13
                            break
                        }
                    }
                }
                finally { $card.Dispose() }
                if ($textX -lt 0) { throw 'Pinned details card was not found' }
                MoveTo $textX $textY
                [void][VisualizerWindow]::SendMessage($handle, 0x0201, [IntPtr]1, [IntPtr]($textX -bor ($textY -shl 16)))
                MoveTo ($textX + 110) $textY
                [void][VisualizerWindow]::SendMessage($handle, 0x0202, [IntPtr]::Zero, [IntPtr](($textX + 110) -bor ($textY -shl 16)))
                CaptureWindow ([IO.Path]::ChangeExtension($Output, '.detail-selected.png'))
                [void][VisualizerWindow]::PostMessage($handle, 0x0205, [IntPtr]::Zero, [IntPtr]($textX -bor ($textY -shl 16)))
                try {
                    $menuDeadline = [DateTime]::UtcNow.AddSeconds(3)
                    do {
                        Start-Sleep -Milliseconds 50
                        $popup = [VisualizerWindow]::FindPopup($app.Id)
                    } while ($popup -eq 0 -and [DateTime]::UtcNow -lt $menuDeadline)
                    if ($popup -eq 0 -or ![VisualizerWindow]::VerifyDetailMenu($popup)) { throw 'Pinned tooltip did not offer the select/copy-details menu' }
                    CaptureWindow ([IO.Path]::ChangeExtension($Output, '.detail-menu.png')) $popup
                }
                finally { [void][VisualizerWindow]::SendMessage($handle, 0x001F, [IntPtr]::Zero, [IntPtr]::Zero) }
            }
            if ($CheckErrorEditing) {
                # The FontSize=17 errors-wide fixtures place the first diagnostic at y=138
                # and its missing build-machine object path at y=162. Do not open the file
                # or mutate the user's clipboard: dispatch/copy contents have headless coverage.
                MoveTo 35 138
                [void][VisualizerWindow]::SendMessage($handle, 0x0201, [IntPtr]1, [IntPtr](35 -bor (138 -shl 16)))
                MoveTo 280 138
                [void][VisualizerWindow]::SendMessage($handle, 0x0202, [IntPtr]::Zero, [IntPtr](280 -bor (138 -shl 16)))
                CaptureWindow ([IO.Path]::ChangeExtension($Output, '.selected.png'))
                MoveTo 200 162
                CaptureWindow ([IO.Path]::ChangeExtension($Output, '.link-hover.png'))
                [void][VisualizerWindow]::PostMessage($handle, 0x0205, [IntPtr]::Zero, [IntPtr](200 -bor (162 -shl 16)))
                try {
                    $menuDeadline = [DateTime]::UtcNow.AddSeconds(3)
                    do {
                        Start-Sleep -Milliseconds 50
                        $popup = [VisualizerWindow]::FindPopup($app.Id)
                    } while ($popup -eq 0 -and [DateTime]::UtcNow -lt $menuDeadline)
                    if ($popup -eq 0 -or ![VisualizerWindow]::VerifyErrorMenu($popup)) { throw 'Missing-path tooltip did not offer its focused copy/open menu' }
                    CaptureWindow ([IO.Path]::ChangeExtension($Output, '.path-menu.png')) $popup
                }
                finally { [void][VisualizerWindow]::SendMessage($handle, 0x001F, [IntPtr]::Zero, [IntPtr]::Zero) }
                MoveTo 300 500
                CaptureWindow ([IO.Path]::ChangeExtension($Output, '.link-not-hovered.png'))
            }
            if ($Exercise) {
            # Collapse/reopen the coordinator, then manually expand an auto-collapsed helper.
            ClickAt 12 51
            ClickAt 12 51
            ClickAt 12 585
            MoveTo 1400 12
            CaptureWindow ([IO.Path]::ChangeExtension($Output, '.expanded.png'))
            # Hover and pin a real completed process; scroll its report, then release it.
            ClickAt 180 105
            CaptureWindow ([IO.Path]::ChangeExtension($Output, '.process.png'))
            [void][VisualizerWindow]::SendMessage($handle, 0x020A, [IntPtr](-120 -shl 16), [IntPtr]::Zero)
            [void][VisualizerWindow]::SendMessage($handle, 0x0100, [IntPtr]27, [IntPtr]::Zero)
            MoveTo 100 51
            CaptureWindow ([IO.Path]::ChangeExtension($Output, '.header-no-tooltip.png'))
            MoveTo 12 51
            CaptureWindow ([IO.Path]::ChangeExtension($Output, '.chevron-no-tooltip.png'))
            MoveTo 200 72
            CaptureWindow ([IO.Path]::ChangeExtension($Output, '.graph.png'))
            MoveTo 87 51
            CaptureWindow ([IO.Path]::ChangeExtension($Output, '.link.png'))
            MoveTo 42 51
            CaptureWindow ([IO.Path]::ChangeExtension($Output, '.session.png'))
            ClickAt 42 51
            [void][VisualizerWindow]::SendMessage($handle, 0x020A, [IntPtr](-1200 -shl 16), [IntPtr]::Zero)
            CaptureWindow ([IO.Path]::ChangeExtension($Output, '.session-scrolled.png'))
            [void][VisualizerWindow]::SendMessage($handle, 0x0100, [IntPtr]27, [IntPtr]::Zero)
            if ($MeasureTooltip) { ClickAt 180 105 }
            if ($MeasureSessionTooltip) { ClickAt 42 51 }
            }
            if ($CheckErrors) {
                MoveTo $ErrorHoverX 12
                CaptureWindow ([IO.Path]::ChangeExtension($Output, '.errors-hover.png'))
                ClickAt $ErrorHoverX 12
                MoveTo 900 850
                CaptureWindow ([IO.Path]::ChangeExtension($Output, '.errors-pinned.png'))
                if (!(Test-Path -LiteralPath 'C:/UBA Fixture/Source/Module1.cpp')) {
                    ClickAt 220 104
                    CaptureWindow ([IO.Path]::ChangeExtension($Output, '.errors-missing-file.png'))
                }
                [void][VisualizerWindow]::SendMessage($handle, 0x020A, [IntPtr](-240 -shl 16), [IntPtr]::Zero)
                CaptureWindow ([IO.Path]::ChangeExtension($Output, '.errors-scrolled.png'))
            }
        }
        finally { [void][VisualizerWindow]::SetCursorPos($previousCursor.X, $previousCursor.Y) }
    }
    1..15 | ForEach-Object { [void][VisualizerWindow]::RedrawWindow($handle, [IntPtr]::Zero, [IntPtr]::Zero, 0x101) }
    $app.Refresh()
    $cpu = $app.TotalProcessorTime.TotalMilliseconds
    $watch = [Diagnostics.Stopwatch]::StartNew()
    1..$Frames | ForEach-Object { [void][VisualizerWindow]::RedrawWindow($handle, [IntPtr]::Zero, [IntPtr]::Zero, 0x101) }
    $watch.Stop()
    $app.Refresh()
    $renderCpu = $app.TotalProcessorTime.TotalMilliseconds - $cpu
    CaptureWindow $Output
    $app.Refresh()
    $cpu = $app.TotalProcessorTime.TotalMilliseconds
    Start-Sleep -Seconds 2
    $app.Refresh()
    $idleCpu = $app.TotalProcessorTime.TotalMilliseconds - $cpu
    if ($ObservePanel) {
        # Active Work has its own small native menu, with an explicit Overview choice.
        # The mode transition and saved layer state are covered by PanelRegression.
        $panelRect = New-Object VisualizerWindow+Rect
        [void][VisualizerWindow]::GetClientRect($handle, [ref]$panelRect)
        $panelClick = [IntPtr](($panelRect.Right - 80) -bor (28 -shl 16))
        [void][VisualizerWindow]::PostMessage($handle, 0x0404, [IntPtr]1, $panelClick)
        $menuDeadline = [DateTime]::UtcNow.AddSeconds(3)
        do {
            Start-Sleep -Milliseconds 50
            $popup = [VisualizerWindow]::FindPopup($app.Id)
        } while ($popup -eq 0 -and [DateTime]::UtcNow -lt $menuDeadline)
        if ($popup -eq 0) { throw 'Active Work View menu did not open' }
        try {
            if (![VisualizerWindow]::VerifyActiveWorkMenu($popup)) { throw 'Active Work menu contains irrelevant layers or is missing view choices' }
            CaptureWindow ([IO.Path]::ChangeExtension($Output, '.view-menu.png')) $popup
        }
        finally { [void][VisualizerWindow]::SendMessage($handle, 0x001F, [IntPtr]::Zero, [IntPtr]::Zero) }
    }
    [pscustomobject]@{
        Executable = $Exe; Frames = $Frames
        Replay = [bool]$Replay; GDI = [bool]$GDI; Exercise = [bool]$Exercise
        PauseAfterLoad = [bool]$PauseAfterLoad
        LayersMenuVerified = $layersVerified
        EmbeddedBorderlessVerified = [bool]$Embedded
        ObservedPanelCpuMsPerSecond = $panelCpu
        CpuMsPerFrame = [Math]::Round($renderCpu / $Frames, 3)
        WallMsPerFrame = [Math]::Round($watch.Elapsed.TotalMilliseconds / $Frames, 3)
        CpuMsOver2sWithoutInput = [Math]::Round($idleCpu, 3)
        WorkingSetMB = [Math]::Round($app.WorkingSet64 / 1MB, 1)
        Screenshot = $Output
    } | ConvertTo-Json
}
finally {
    if (!$app.HasExited) {
        [void][VisualizerWindow]::SendMessage($handle, 0x0010, [IntPtr]::Zero, [IntPtr]::Zero)
        if (!$app.WaitForExit(3000)) { Stop-Process -Id $app.Id }
    }
    if ($testHost -ne 0) { [void][VisualizerWindow]::PostMessage($testHost, 0x0010, [IntPtr]::Zero, [IntPtr]::Zero) }
}
