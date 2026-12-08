// The helper's one setting: whether it drives the keyboard. File: %APPDATA%\DeskLights\settings.json, read once at start.
//   {"keyboard":"off"}   the helper leaves the keyboard completely alone (another program, e.g. GalleonCore's daemon, owns it)
//   {"keyboard":"on"}    the helper drives the keyboard (today's behaviour)
// Absent file, or a valid JSON object without "keyboard": on. Anything else: off (see Parse for why).
// A change needs a helper restart: the keyboard side (Guard, Raw Input, the HID link) is decided once at start.
using System.Text.Json;

namespace DeskLights;

public enum KeyboardOwner { Driven, External }

public sealed record Settings(KeyboardOwner Keyboard, string Why)
{
    public static readonly Settings Default = new(KeyboardOwner.Driven, "no settings file: driving the keyboard");
}

public static class SettingsFile
{
    public const string FileName = "settings.json";
    public const int MaxBytes = 4096;

    public static string DefaultPath() =>
        Path.Combine(Environment.GetFolderPath(Environment.SpecialFolder.ApplicationData), "DeskLights", FileName);

    // text == null means the file does not exist.
    //
    // Which way to fail: a file that EXISTS but cannot be understood fails to External (keyboard off), not to Driven.
    // The two outcomes are not equally bad. A wrong "off" leaves the keys dark or on the daemon's own lighting until
    // the file is fixed and the helper restarted: visible, harmless, and status says keys:"external". A wrong "on" can
    // put two programs on the keyboard at once (the helper's HID writes, its Guard release and typing glow against
    // galleond's), which is the one thing the switch exists to prevent. Someone who writes a settings file is moving
    // away from the default, so an unreadable file is more likely a damaged "off" than a damaged "on". Only a missing
    // file means "nobody asked for anything": today's behaviour.
    public static Settings Parse(string? text)
    {
        if (text is null) return Settings.Default;
        if (text.Length > MaxBytes) return Fail("settings file too large");
        JsonDocument doc;
        try { doc = JsonDocument.Parse(text); }
        catch (JsonException e) { return Fail($"settings file is not JSON ({e.Message})"); }
        using (doc)
        {
            var root = doc.RootElement;
            if (root.ValueKind != JsonValueKind.Object) return Fail("settings file is not a JSON object");
            if (!root.TryGetProperty("keyboard", out var k)) return new(KeyboardOwner.Driven, "settings file has no \"keyboard\": driving the keyboard");
            if (k.ValueKind == JsonValueKind.String)
                switch (k.GetString()!.Trim().ToLowerInvariant())
                {
                    case "on": return new(KeyboardOwner.Driven, "settings: keyboard on");
                    case "off": return new(KeyboardOwner.External, "settings: keyboard off");
                }
            return Fail("settings \"keyboard\" must be \"on\" or \"off\"");
        }
    }

    static Settings Fail(string why) => new(KeyboardOwner.External, $"{why}: keyboard left alone");

    // Missing file or folder: absent. A read that fails (file locked, being written) is retried briefly; if it still
    // fails the file exists but cannot be read, which fails safe like a malformed one.
    public static Settings Load(string path, int tries = 3, int retryMs = 100)
    {
        for (int i = 0; ; i++)
        {
            try { return Parse(File.ReadAllText(path)); }
            catch (Exception e) when (e is FileNotFoundException or DirectoryNotFoundException) { return Settings.Default; }
            catch (Exception e) when (e is IOException or UnauthorizedAccessException)
            {
                if (i + 1 >= tries) return Fail($"settings file unreadable ({e.Message})");
                Thread.Sleep(retryMs);
            }
        }
    }
}
