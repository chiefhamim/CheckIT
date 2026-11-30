# Porting a CheckIT settings page to WinUI 3

CheckIT is a Windows taskbar hardware monitor. Its C++/MFC settings dialog is being replaced by this WinUI 3 app
(`D:\CheckIT\CheckIT.Settings`, .NET 8, Windows App SDK 1.6, unpackaged, CommunityToolkit SettingsCard). The C++ app
(`D:\CheckIT\TrafficMonitor`, the folder name is historical) keeps running and reads `config.ini`; this app edits the
same file. **Never write "TrafficMonitor" in any user-visible text** — the product is CheckIT, a separate app.

## The reference: copy it

- `Pages\GeneralPage.xaml` + `.xaml.cs` is the finished pattern. Copy its structure exactly:
  header StackPanel (title 28 + description) outside the scroll, `ScrollViewer x:Name="Scroller"`, a StackPanel
  `Margin="24,0,28,24" Spacing="{StaticResource SettingsCardSpacing}"`, section headings `SectionHeaderStyle`
  (first one with `Margin="1,0,0,8"`), every setting its own `tk:SettingsCard` (Header, Description, control on the
  right), `c:RowToggle` for on/off (its On/Off text sits on the left), NumberBox `SpinButtonPlacementMode="Inline"`,
  ComboBox, RadioButtons/CheckBoxes in the card's Description when they sit under the text, `tk:SettingsExpander`
  for groups of sub-settings.
- Class `CheckIT.Settings.Pages.<Name>Page : Page, ISettingsPage` (see `Pages\ISettingsPage.cs`): `Load(IniFile)`,
  `Save(IniFile)`, optional `AfterApply()`, `event Changed` raised (not while loading) on every user change.
  `NavigationCacheMode = Required` in the constructor. A `public static IEnumerable<(string Text, string Anchor)>
  SearchEntries()` listing every row title with the x:Name of its card (the search box uses it).
- Texts: `Loc.T("KEY", "English fallback")` with the keys the MFC page already uses in
  `D:\CheckIT\TrafficMonitor\language\English.ini` (mnemonic '&' are stripped by Loc.T). New texts: use a new
  `TXT_WUI_*` key with an English fallback in code, and list the new keys + English text at the end of your report
  (do NOT edit the language ini files — the lead merges them).
- `IniFile` (Services\IniFile.cs): Get/GetInt/GetBool/Set. Section/key names and value formats must be exactly what
  the C++ app reads and writes: find them in `D:\CheckIT\TrafficMonitor\TrafficMonitor.cpp` (LoadConfig / SaveConfig),
  `CommonData.h/.cpp`, and the page's MFC dialog. Colours are stored as the C++ code stores them (usually a decimal
  COLORREF, 0x00BBGGRR) — check. Never invent keys; if a setting has no ini key, leave it out and say so.
- Paths: `CheckitHost.AppDir` (CheckIT.exe folder: `skins\`, `plugins\`, `language\`), `CheckitHost.ConfigDir`.
- Data only the running engine knows (connection list, plugin list, CPU sensors, disks...) comes from
  `settings_context.ini` in ConfigDir, which CheckIT will write before it starts this app (the lead adds that):
  section per list, `count = N`, `item0 = ...`. See `GeneralPage.ReadContextList`. Use these sections (create the
  format you need for yours and document it in your report): `[connections]` item = adapter description,
  `[plugins]` item = `name|file name|enabled(0/1)|version|author|description`, `[cpu_sensors]`, `[disks]`.
  When the file is missing, show the stored value and an empty/explanatory state — never crash.
- Commands that are not settings (open a folder, open the plugin manager, check for updates...) either run directly
  from C# (Process.Start explorer on a folder) or via `CheckitHost.Send("<command>")` — list any new command strings
  you need in your report (the lead wires them in C++).
- Sub-dialogs of the MFC page (colour pickers, font dialog, "display text" editors, presets...) become WinUI
  surfaces: a `ContentDialog`, a `Flyout` with the WinUI `ColorPicker`, a font picker built from a `ComboBox` /
  `AutoSuggestBox` of installed font families (enumerate them from the registry
  `HKLM\SOFTWARE\Microsoft\Windows NT\CurrentVersion\Fonts` and the HKCU equivalent, family name = value name without
  the " (TrueType)" / " (OpenType)" suffix and without weight words like " Bold"), plus size / bold / italic controls.
  Never a Win32 dialog. They must look like native Windows 11.

## Look

Follow the Figma frame you are given pixel for pixel (spacing, order, wording, which control). Figma frame
geometry: window 926x714, nav 248, content padding 24, cards radius 6, 4 apart, 16 px horizontal padding, two-line
rows 66 high, one-line 60, section headings 14 semibold with 24 above. Colours come from the theme (`Styles\Theme.xaml`),
light and dark both must work — never hard-code a colour except user data (e.g. a colour swatch).

## Building and checking — in YOUR OWN COPY (others work in parallel)

1. Copy the project: `robocopy D:\CheckIT\CheckIT.Settings D:\CheckIT\wui-<name> /E /XD bin obj` (PowerShell).
2. Add your files under `D:\CheckIT\wui-<name>\Pages\`. Do not change shared files (MainWindow, App, Theme,
   Services, Controls) — if you truly need a shared helper, put it in your own page folder file with a page-specific
   name and mention it.
3. Build: `$env:PATH = "C:\Program Files\dotnet;$env:PATH"; dotnet build D:\CheckIT\wui-<name>\CheckIT.Settings.csproj -c Release -p:Platform=x64 -nologo -v:q`
4. Render your page without touching the screen:
   `D:\CheckIT\wui-<name>\bin\x64\Release\net8.0-windows10.0.22621.0\win-x64\CheckIT.Settings.exe --checkit-dir C:\Users\User\Downloads\Compressed\TrafficMonitor --page <tag> --shot <png> --theme dark|light [--scroll N]`
   (use `Start-Process ... -Wait`). If the png is missing, read `%TEMP%\CheckIT.Settings.log` (crash log) or `<png>.err.txt`.
   Look at the png with the Read tool and compare with the Figma frame; iterate until it matches. Check light too.
5. Never run `Save()` against the real config for testing; the shot mode does not save. Do not launch the app
   without `--shot` (it would open a window on the user's screen).
6. Finally copy your page files (only your Pages\<Name>Page.* files and any page-private helper) back to
   `D:\CheckIT\CheckIT.Settings\Pages\`. Do not build in `D:\CheckIT\CheckIT.Settings` itself.

## Report

Files written; every config key you read/write (section/key/format); settings from the MFC page you could not port
and why; new TXT_WUI_* keys with English text; settings_context.ini sections/format you need; CheckitHost.Send
commands you need; paths of your final dark and light pngs.
