using System;
using System.Collections.Generic;
using System.Globalization;
using System.IO;
using System.Text;

namespace CheckIT.Settings;

/// <summary>
/// Texts come from the same language files as the rest of CheckIT (language\*.ini, [text] KEY = "value"), so one
/// translation covers both. The file is chosen like CheckIT does: the configured language, else the Windows UI language.
/// </summary>
public static class Loc
{
    private static readonly Dictionary<string, string> _texts = new(StringComparer.Ordinal);

    public static string LanguageFile { get; private set; } = "";

    public static void Load(string languageDir, string configuredBcp47)
    {
        _texts.Clear();
        if (!Directory.Exists(languageDir))
            return;
        string want = string.IsNullOrEmpty(configuredBcp47) ? CultureInfo.CurrentUICulture.Name : configuredBcp47;
        string? best = null, english = null, prefix = null;
        foreach (var file in Directory.GetFiles(languageDir, "*.ini"))
        {
            string bcp = ReadGeneral(file, "BCP_47");
            if (bcp.Equals("en-US", StringComparison.OrdinalIgnoreCase))
                english = file;
            if (bcp.Equals(want, StringComparison.OrdinalIgnoreCase))
                best = file;
            else if (prefix == null && bcp.Length >= 2 && want.Length >= 2 && string.Equals(bcp[..2], want[..2], StringComparison.OrdinalIgnoreCase))
                prefix = file;
        }
        if (english != null)
            ReadTexts(english);             // fallback for keys a translation lacks
        string? chosen = best ?? prefix;
        if (chosen != null && chosen != english)
            ReadTexts(chosen);
        LanguageFile = chosen ?? english ?? "";
    }

    /// <summary>The text of a key, with Win32 mnemonics removed ("Open fol&amp;der" becomes "Open folder").</summary>
    public static string T(string key, string fallback) =>
        StripMnemonic(_texts.TryGetValue(key, out var value) && value.Length > 0 ? value : fallback);

    private static string StripMnemonic(string s)
    {
        if (s.IndexOf('&') < 0)
            return s;
        var sb = new StringBuilder(s.Length);
        for (int i = 0; i < s.Length; i++)
        {
            if (s[i] == '&' && i + 1 < s.Length)
            {
                if (s[i + 1] == '&') { sb.Append('&'); i++; continue; }
                if (!char.IsWhiteSpace(s[i + 1])) continue;     // "&x": mnemonic marker; "a & b" stays
            }
            sb.Append(s[i]);
        }
        return sb.ToString();
    }

    /// <summary>"&amp;Import..." style mnemonics removed; "&lt;%1%&gt;" placeholders filled.</summary>
    public static string Clean(string text, params string[] args)
    {
        var s = text.Replace("&&", "\u0001").Replace("&", "").Replace("\u0001", "&");
        for (int i = 0; i < args.Length; i++)
            s = s.Replace($"<%{i + 1}%>", args[i]);
        return s;
    }

    public static IEnumerable<(string File, string Bcp47, string DisplayName)> Languages(string languageDir)
    {
        if (!Directory.Exists(languageDir))
            yield break;
        foreach (var file in Directory.GetFiles(languageDir, "*.ini"))
        {
            string bcp = ReadGeneral(file, "BCP_47");
            if (bcp.Length > 0)
                yield return (file, bcp, ReadGeneral(file, "DISPLAY_NAME"));
        }
    }

    private static string ReadGeneral(string file, string key)
    {
        bool inGeneral = false;
        foreach (var raw in File.ReadLines(file, Encoding.UTF8))
        {
            var line = raw.Trim();
            if (line.StartsWith('['))
            {
                if (inGeneral)
                    break;
                inGeneral = line.Equals("[general]", StringComparison.OrdinalIgnoreCase);
                continue;
            }
            if (inGeneral && TrySplit(line, out var k, out var v) && k == key)
                return v;
        }
        return "";
    }

    private static void ReadTexts(string file)
    {
        bool inText = false;
        foreach (var raw in File.ReadLines(file, Encoding.UTF8))
        {
            var line = raw.Trim();
            if (line.StartsWith('['))
            {
                inText = line.Equals("[text]", StringComparison.OrdinalIgnoreCase);
                continue;
            }
            if (inText && TrySplit(line, out var k, out var v))
                _texts[k] = v.Replace("\\n", "\n").Replace("\\r", "");
        }
    }

    private static bool TrySplit(string line, out string key, out string value)
    {
        key = value = "";
        if (line.Length == 0 || line[0] == ';')
            return false;
        int eq = line.IndexOf('=');
        if (eq <= 0)
            return false;
        key = line[..eq].Trim();
        value = line[(eq + 1)..].Trim();
        if (value.Length >= 2 && value[0] == '"' && value[^1] == '"')
            value = value[1..^1];
        return true;
    }
}
