# The packager's head-marker placement (WasmPlatform.Automation.cs PlaceAtHeadMarker, -WasmAddTextureSet's ue-texture-sets tag),
# compiled from its own source: a page with the marker gets the tag on the line after it (and a second package replaces it); a
# project's own template without the marker gets it before its first </head> with a warning to add the marker; two markers, or
# neither a marker nor a </head>, stop with an error naming the page. Also checks that the engine's page template holds exactly
# one marker, inside its head.
# usage: powershell -NoProfile -File head_marker_test.ps1
$ErrorActionPreference = 'Stop'
$here = Split-Path -Parent $MyInvocation.MyCommand.Path
$source = Get-Content -Raw (Join-Path $here '..\..\Source\Programs\AutomationTool\WasmPlatform.Automation.cs')
$start = $source.IndexOf('	public const string HeadMarker = ')
$end = $source.IndexOf("`n	}", $source.IndexOf('	public static string PlaceAtHeadMarker(', $start)) + 3
if ($start -lt 0 -or $end -lt 3) { throw 'PlaceAtHeadMarker not found in WasmPlatform.Automation.cs' }
$ostart = $source.IndexOf('	static string OptionValue(string Options, string Name)')
$oend = $source.IndexOf("`n	}", $source.IndexOf('	static string WordValue(string Options, string Name)', $ostart)) + 3
if ($ostart -lt 0) { throw 'OptionValue not found in WasmPlatform.Automation.cs' }
$code = @"
using System;
public class AutomationException : Exception { public AutomationException(string Format, params object[] Args) : base(String.Format(Format, Args)) {} }
public static class HeadMarkerTest {
$($source.Substring($start, $end - $start))
  public static string Place(string Html, string Tag, string PageName, out string Warning) { return PlaceAtHeadMarker(Html, Tag, "ue-texture-sets", PageName, out Warning); }
$($source.Substring($ostart, $oend - $ostart))
  public static string Option(string Options) { return OptionValue(Options, "WasmAddTextureSet"); }
}
"@
Add-Type -TypeDefinition $code -Language CSharp
$failures = 0
function Check($ok, $label) {
  if ($ok) { "ok   $label" } else { "FAIL $label"; $script:failures++ }
}
function Place($html, $tag) {
  $warning = $null
  $out = [HeadMarkerTest]::Place($html, $tag, 'C:/Stage/index.html', [ref]$warning)
  return @($out, $warning)
}
function Fails($html) {
  try { [void](Place $html $tag); return '' } catch { $e = $_.Exception; while ($e.InnerException) { $e = $e.InnerException }; return $e.Message }
}
$tag = '<meta name="ue-texture-sets" content="bc=texture-compression-bc;astc=texture-compression-astc">'
$tag2 = '<meta name="ue-texture-sets" content="bc=texture-compression-bc">'
$page = "<html><head><title>x</title>`r`n<!--UE_HEAD_INJECT-->`r`n</head><body></body></html>"

$once = Place $page $tag
Check ($once[0] -eq "<html><head><title>x</title>`r`n<!--UE_HEAD_INJECT-->`n$tag`r`n</head><body></body></html>" -and $once[1] -eq $null) 'marker present: the tag goes on the line after it, the marker stays, no warning'
$twice = Place $once[0] $tag2
Check ($twice[0] -eq "<html><head><title>x</title>`r`n<!--UE_HEAD_INJECT-->`n$tag2`r`n</head><body></body></html>") 'a second package: its tag replaces the first, one tag'
$fake = "<html><head><script>var s = '</head>';</script>`n<!--UE_HEAD_INJECT-->`n</head>"
Check ((Place $fake $tag)[0].Contains("<!--UE_HEAD_INJECT-->`n$tag")) 'a </head> in a script is never looked at when the marker is there'

# a project's own template from before the marker: the tag goes before the first </head> (any case), with a warning
$custom = "<html><HEAD><title>x</title></HEAD><body></body></html>"
$fallback = Place $custom $tag
Check ($fallback[0] -eq "<html><HEAD><title>x</title>$tag`n</HEAD><body></body></html>") 'marker missing: the tag goes before the first </head>, any case'
Check ($fallback[1] -and $fallback[1].Contains('C:/Stage/index.html') -and $fallback[1].Contains('Add <!--UE_HEAD_INJECT--> inside <head>')) "marker missing: a warning names the page and says to add the marker ($($fallback[1]))"
$again = Place $fallback[0] $tag2
Check ($again[0] -eq "<html><HEAD><title>x</title>$tag2`n</HEAD><body></body></html>") 'marker missing, a second package: its tag replaces the first before </head>'

$scripted = Place "<html><head><script>var m = '<!--UE_HEAD_INJECT-->';</script><title>x</title></head></html>" $tag
Check ($scripted[0] -eq "<html><head><script>var m = '<!--UE_HEAD_INJECT-->';</script><title>x</title>$tag`n</head></html>" -and $scripted[1]) 'a marker inside a script line is not the marker: the fallback and its warning'
$commented = Place "<html><head><!-- an old </head> note --><title>x</title></head></html>" $tag
Check ($commented[0] -eq "<html><head><!-- an old </head> note --><title>x</title>$tag`n</head></html>") 'marker missing: a </head> inside a comment is passed over'
$message = Fails "<html><head>`n<!--UE_HEAD_INJECT-->`n  <!--UE_HEAD_INJECT-->`n</head></html>"
Check ($message.Contains('C:/Stage/index.html') -and $message.Contains('has 2 <!--UE_HEAD_INJECT--> markers') -and $message.Contains('page template')) "marker duplicated: the package stops with an error naming the page ($message)"
$message = Fails "<html><body>no head</body></html>"
Check ($message.Contains('C:/Stage/index.html') -and $message.Contains('no <!--UE_HEAD_INJECT--> marker and no </head>')) "no marker and no </head>: the package stops with an error naming the page ($message)"

# -WasmAddTextureSet from -AdditionalPackageOptions: split as a command line, one option per word
foreach ($case in @(
  @('"-WasmAddTextureSet=C:/My Builds/ASTC" -WasmNoBrotli', 'C:/My Builds/ASTC'),
  @('-WasmAddTextureSet="C:/Builds - Release/ASTC"', 'C:/Builds - Release/ASTC'),
  @("-WasmAddTextureSet='C:/Builds/ASTC' -WasmNoBrotli", 'C:/Builds/ASTC'),
  @("-WasmAddTextureSet=C:/Users/O'Brien/ASTC", "C:/Users/O'Brien/ASTC"),
  @("-WasmAddTextureSet=`"C:/James' Builds - x/ASTC`"", "C:/James' Builds - x/ASTC"),
  @('-WasmNoBrotli WasmAddTextureSet=C:/Builds/ASTC', 'C:/Builds/ASTC'),
  @('-WasmAddTextureSet=', ''),
  @('"-WasmNoBrotli -WasmAddTextureSet=C:/Builds/ASTC"', 'C:/Builds/ASTC'),
  @('"-WasmAddTextureSet=C:/My Builds/ASTC"', 'C:/My Builds/ASTC'),
  @('-NotWasmAddTextureSet=C:/x -WasmNoBrotli', $null))) {
  $got = [HeadMarkerTest]::Option($case[0])
  Check ($got -eq $case[1]) "option [$($case[0])] -> [$got] (want [$($case[1])])"
}

$template = Get-Content -Raw (Join-Path $here '..\Template\index.html')
$markers = ([regex]::Matches($template, [regex]::Escape('<!--UE_HEAD_INJECT-->'))).Count
$at = $template.IndexOf('<!--UE_HEAD_INJECT-->')
Check ($markers -eq 1 -and $at -gt $template.IndexOf('<head') -and $at -lt $template.IndexOf('</head>')) "the engine's page template holds one marker, in its head ($markers)"

if ($failures) { "head_marker_test: $failures FAILED"; exit 1 } else { 'head_marker_test: all passed'; exit 0 }
