using System;
using System.IO;
using System.Text;
using Microsoft.UI.Dispatching;

namespace CheckIT.Settings;

/// <summary>
/// Requests from the running CheckIT while this window is open: CheckIT writes &lt;config dir&gt;\settings_request.ini
/// ([request] page=, action=, seq=) and brings the window to the front. A request is acted on once, when its seq is new;
/// the one already in the file when the app starts is only remembered (the command line wins at start-up).
/// </summary>
public sealed class SettingsRequest : IDisposable
{
    public const string FileName = "settings_request.ini";

    private readonly string _path;
    private readonly DispatcherQueue _queue;
    private readonly Action<string, string?> _onRequest;
    private readonly DispatcherQueueTimer _debounce;
    private FileSystemWatcher? _watcher;
    private string _lastSeq;
    private int _retries;

    public SettingsRequest(DispatcherQueue queue, Action<string, string?> onRequest)
    {
        _path = Path.Combine(CheckitHost.ConfigDir, FileName);
        _queue = queue;
        _onRequest = onRequest;
        _lastSeq = Read()?.Seq ?? "";

        // Writers touch the file more than once (truncate, write, close): act once things settle
        _debounce = queue.CreateTimer();
        _debounce.Interval = TimeSpan.FromMilliseconds(120);
        _debounce.IsRepeating = false;
        _debounce.Tick += (s, e) => Check();

        try
        {
            if (!Directory.Exists(CheckitHost.ConfigDir))
                return;
            _watcher = new FileSystemWatcher(CheckitHost.ConfigDir, FileName)
            {
                NotifyFilter = NotifyFilters.LastWrite | NotifyFilters.FileName | NotifyFilters.Size | NotifyFilters.CreationTime,
                IncludeSubdirectories = false,
            };
            _watcher.Changed += OnFileEvent;
            _watcher.Created += OnFileEvent;
            _watcher.Renamed += OnFileEvent;
            _watcher.EnableRaisingEvents = true;
        }
        catch (Exception)
        {
            // no watcher (folder not reachable): requests only arrive through the command line
            _watcher = null;
        }
    }

    private void OnFileEvent(object sender, FileSystemEventArgs e) =>
        _queue.TryEnqueue(() =>
        {
            _retries = 0;
            _debounce.Stop();
            _debounce.Start();
        });

    private void Check()
    {
        var request = Read();
        if (request == null)
        {
            // still being written (locked) or half written: look again shortly, a few times
            if (File.Exists(_path) && ++_retries <= 5)
                _debounce.Start();
            return;
        }
        if (request.Seq.Length == 0 || request.Seq == _lastSeq)
            return;
        _lastSeq = request.Seq;
        if (request.Page.Length > 0 || request.Action != null)
            _onRequest(request.Page, request.Action);
    }

    private sealed record Request(string Page, string? Action, string Seq);

    /// <summary>The request in the file, or null when it is missing, locked or has no [request] section yet.</summary>
    private Request? Read()
    {
        try
        {
            if (!File.Exists(_path))
                return null;
            string text;
            using (var fs = new FileStream(_path, FileMode.Open, FileAccess.Read, FileShare.ReadWrite | FileShare.Delete))
            using (var reader = new StreamReader(fs, Encoding.UTF8, detectEncodingFromByteOrderMarks: true))
                text = reader.ReadToEnd();
            string page = "", seq = "";
            string? action = null;
            bool inRequest = false, found = false;
            foreach (var raw in text.Split('\n'))
            {
                var line = raw.Trim().TrimStart('﻿');
                if (line.StartsWith('[') && line.EndsWith(']'))
                {
                    inRequest = line[1..^1].Trim().Equals("request", StringComparison.OrdinalIgnoreCase);
                    found |= inRequest;
                    continue;
                }
                int eq = line.IndexOf('=');
                if (!inRequest || eq <= 0 || line[0] == ';')
                    continue;
                var key = line[..eq].Trim().ToLowerInvariant();
                var value = line[(eq + 1)..].Trim();
                if (value.Length >= 2 && value[0] == '"' && value[^1] == '"')
                    value = value[1..^1];
                switch (key)
                {
                    case "page": page = value; break;
                    case "action": action = value.Length > 0 ? value : null; break;
                    case "seq": seq = value; break;
                }
            }
            return found ? new Request(page, action, seq) : null;
        }
        catch (Exception)
        {
            return null;
        }
    }

    public void Dispose()
    {
        _debounce.Stop();
        if (_watcher != null)
        {
            _watcher.EnableRaisingEvents = false;
            _watcher.Dispose();
            _watcher = null;
        }
    }
}
