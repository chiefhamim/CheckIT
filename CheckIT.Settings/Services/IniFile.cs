using System;
using System.Collections.Generic;
using System.IO;
using System.Text;

namespace CheckIT.Settings;

/// <summary>
/// config.ini as CheckIT writes it (UTF-8 with BOM, CRLF, "key = value"). Keeps the order, comments and every key it
/// does not touch, so the file round-trips; only changed values are rewritten.
/// </summary>
public sealed class IniFile
{
    private readonly List<string> _lines = new();
    public string Path { get; }

    public IniFile(string path)
    {
        Path = path;
        if (File.Exists(path))
            _lines.AddRange(File.ReadAllLines(path, Encoding.UTF8));
    }

    public string Get(string section, string key, string fallback = "")
    {
        int i = Find(section, key, out _);
        if (i < 0)
            return fallback;
        var line = _lines[i];
        return line[(line.IndexOf('=') + 1)..].Trim();
    }

    public int GetInt(string section, string key, int fallback) =>
        int.TryParse(Get(section, key, ""), out var v) ? v : fallback;

    public bool GetBool(string section, string key, bool fallback)
    {
        var v = Get(section, key, "").ToLowerInvariant();
        return v switch { "true" or "1" => true, "false" or "0" => false, _ => fallback };
    }

    public void Set(string section, string key, string value)
    {
        int i = Find(section, key, out int sectionEnd);
        var line = $"{key} = {value}";
        if (i >= 0)
        {
            _lines[i] = line;
            return;
        }
        if (sectionEnd < 0)
        {
            _lines.Add($"[{section}]");
            _lines.Add(line);
        }
        else
            _lines.Insert(sectionEnd, line);
    }

    public void Set(string section, string key, bool value) => Set(section, key, value ? "true" : "false");
    public void Set(string section, string key, int value) => Set(section, key, value.ToString());

    /// <summary>Removes a whole section (header and keys), every occurrence.</summary>
    public void RemoveSection(string section)
    {
        int start = -1;
        for (int i = 0; i < _lines.Count; i++)
        {
            var t = _lines[i].Trim();
            bool header = t.StartsWith('[') && t.EndsWith(']');
            if (start < 0)
            {
                if (header && t[1..^1].Equals(section, StringComparison.OrdinalIgnoreCase))
                    start = i;
                continue;
            }
            if (header)
            {
                _lines.RemoveRange(start, i - start);
                i = start - 1;
                start = -1;
            }
        }
        if (start >= 0)
            _lines.RemoveRange(start, _lines.Count - start);
    }

    public void Save()
    {
        Directory.CreateDirectory(System.IO.Path.GetDirectoryName(Path)!);
        var tmp = Path + ".tmp";
        File.WriteAllText(tmp, string.Join("\r\n", _lines) + "\r\n", new UTF8Encoding(true));
        File.Move(tmp, Path, true);
    }

    /// <returns>the line index of the key, or -1; sectionEnd: where a new key of the section goes (-1: no section)</returns>
    private int Find(string section, string key, out int sectionEnd)
    {
        sectionEnd = -1;
        bool inSection = false;
        for (int i = 0; i < _lines.Count; i++)
        {
            var t = _lines[i].Trim();
            if (t.StartsWith('[') && t.EndsWith(']'))
            {
                if (inSection)
                {
                    sectionEnd = i;
                    return -1;
                }
                inSection = t[1..^1].Equals(section, StringComparison.OrdinalIgnoreCase);
                if (inSection)
                    sectionEnd = i + 1;
                continue;
            }
            if (!inSection)
                continue;
            sectionEnd = i + 1;
            int eq = t.IndexOf('=');
            if (eq > 0 && t[..eq].Trim().Equals(key, StringComparison.OrdinalIgnoreCase))
                return i;
        }
        return -1;
    }
}
