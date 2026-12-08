// Desk lights helper ("the hands"): started by Windows at login, it shows the plugin's scene on the Galleon's keys
// (GalleonLink) and dials (Dynamic Lighting), and draws the typing glow itself. See lab/DESK-LIGHTS-PROTOCOL.md.
// With settings.json {"keyboard":"off"} the keyboard side (Guard, Raw Input, GalleonLink) never starts: see KeyboardSide.
// Safety comes from GalleonLink.Keyboard (release on exit/suspend/sign-out, yield to Web Hub, reconnect, 20 fps cap)
// plus Guard, which releases the keys if this process dies without doing it.
using System.Diagnostics;
using GalleonLink;
using DeskLights;

const string PipeName = "desk-lights";
var pluginQuietAfter = TimeSpan.FromSeconds(30);

using var single = new Mutex(true, @"Local\DeskLightsHelper", out var first);
if (!first) return 0;   // already running (startup task + the plugin's restart attempt)

var logs = Path.Combine(Environment.GetFolderPath(Environment.SpecialFolder.LocalApplicationData), "DeskLights", "logs");
Directory.CreateDirectory(logs);
foreach (var old in new DirectoryInfo(logs).GetFiles("helper-*.log").OrderByDescending(f => f.Name).Skip(14)) old.Delete();
using var log = new Log(Path.Combine(logs, $"helper-{DateTime.Now:yyyyMMdd-HHmmss}.log")) { Wire = false };
log.Note($"desk lights helper starting (pid {Environment.ProcessId})");

using var stop = new CancellationTokenSource();
Microsoft.Win32.SystemEvents.SessionEnding += (_, _) => stop.Cancel();
AppDomain.CurrentDomain.ProcessExit += (_, _) => stop.Cancel();

var clock = Stopwatch.StartNew();
var gate = new object();
var scene = Scene.Initial;
var applied = scene;                   // the last scene from the plugin (used again when it comes back)
var lastLine = TimeSpan.MinValue;      // when the plugin last said anything
var stale = true;
string? lastError = null;
var presses = new Dictionary<byte, TimeSpan>();
using var wake = new SemaphoreSlim(0);

// The keyboard side (Guard, Raw Input typing glow, GalleonLink) sits behind the setting. With keyboard off none of it starts.
var settings = SettingsFile.Load(SettingsFile.DefaultPath());
log.Note($"keyboard mode: {(settings.Keyboard == KeyboardOwner.External ? "off (external)" : "driven")} ({settings.Why})");
var side = new KeyboardSide(settings.Keyboard, StartGuard,
    () =>
    {
        var raw = new RawKeys((usage, _) => { lock (gate) presses[usage] = clock.Elapsed; wake.Release(); });
        log.Note(raw.Failed ?? "typing glow: listening for key presses (Raw Input)");
        return raw;
    },
    () => Keyboard.Connect(log), log.Note);
side.StartGuard();

using var dials = new Dials(log);
using var mouse = new Mouse(log);
using var presence = new Presence();
PipeServer? pipe = null;
string lastStatus = "";

// idleSeconds is sampled whenever a status is built: up to 30 s old by the time the plugin reads it, unless
// the status was sent for another reason. A status goes out at once on lock/unlock and when idle crosses 600 s.
(string line, string key) Status()
{
    var keys = side.State;
    var idle = Presence.IdleSeconds();
    lock (gate)
    {
        long? seq = stale ? null : applied.Seq;
        return (Protocol.Status(keys, dials.State, mouse.State, seq, lastError, idle, presence.Locked),
                Protocol.StatusKey(keys, dials.State, mouse.State, seq, lastError, idle, presence.Locked));
    }
}

void PushStatus(bool force = false)
{
    var (line, key) = Status();
    if (!force && key == lastStatus) return;
    lastStatus = key;
    pipe?.Send(line);
}

void OnLine(string line)
{
    try
    {
        var (kind, parsed) = Protocol.Parse(line);
        lock (gate)
        {
            lastLine = clock.Elapsed;
            if (kind == Protocol.Kind.Scene && parsed is not null)
            {
                if (stale) log.Note("plugin scene received: showing it");
                applied = scene = Scene.Adopt(ReferenceEquals(applied, Scene.Initial) ? null : applied, parsed, clock.Elapsed);
                stale = false; lastError = null;
            }
        }
        if (kind == Protocol.Kind.Unknown) log.Note("pipe: ignored a line of unknown type");
        wake.Release();
    }
    catch (SceneException e)
    {
        lock (gate) { lastLine = clock.Elapsed; lastError = e.Message; }
        log.Note($"pipe: rejected a line: {e.Message}");
    }
    PushStatus();
}

pipe = new PipeServer(PipeName, log, OnLine, () => Status().line);
var pipeTask = pipe.Run(stop.Token);

dials.Changed += () => PushStatus();
mouse.Changed += () => PushStatus();
presence.Changed += () => { log.Note($"session {(presence.Locked ? "locked" : "unlocked")}"); PushStatus(); wake.Release(); };
dials.Start();

side.StartTyping();
side.StartConnecting(stop.Token, () => { PushStatus(); wake.Release(); });

var lastStatusTick = TimeSpan.Zero;
try
{
    while (!stop.IsCancellationRequested)
    {
        Scene s; Dictionary<byte, TimeSpan> p;
        var now = clock.Elapsed;
        lock (gate)
        {
            if (!stale && now - lastLine > pluginQuietAfter)
            {
                stale = true;
                scene = Scene.Neutral(applied.Glow, applied.FadeMs);
                log.Note("plugin quiet for 30 s: neutral scene (base and typing keep going)");
            }
            foreach (var old in presses.Where(kv => (now - kv.Value).TotalMilliseconds > 3000).Select(kv => kv.Key).ToList()) presses.Remove(old);
            s = scene; p = new Dictionary<byte, TimeSpan>(presses);
        }

        dials.Set(Renderer.Dial(s.LeftDial, s, now), Renderer.Dial(s.RightDial, s, now));
        mouse.Set(s.Mouse is { } mz ? Renderer.Dial(mz, s, now) : null);

        await side.Show(() => Renderer.KeyFrame(s, p, now), now);

        if (now - lastStatusTick > TimeSpan.FromSeconds(30)) { lastStatusTick = now; PushStatus(force: true); } else PushStatus();

        var animating = side.KeysAnimating(s, p, now) || Renderer.DevicesAnimating(s, now);
        await wake.WaitAsync(animating ? TimeSpan.FromMilliseconds(50) : TimeSpan.FromMilliseconds(500), stop.Token).ContinueWith(_ => { });
    }
}
finally
{
    log.Note(side.External ? "stopping: releasing the dials and mouse (keyboard is external, nothing to release)" : "stopping: releasing the keys and dials");
    side.Dispose();
    dials.Dispose();
    mouse.Dispose();
}
await pipeTask.ContinueWith(_ => { });
return 0;

void StartGuard()
{
    var guard = Path.Combine(AppContext.BaseDirectory, "Guard.exe");
    if (!File.Exists(guard)) { log.Note("guard: Guard.exe not found next to the helper; running without it"); return; }
    try
    {
        Process.Start(new ProcessStartInfo(guard, Environment.ProcessId.ToString()) { UseShellExecute = false, CreateNoWindow = true });
        log.Note("guard started");
    }
    catch (Exception e) { log.Note($"guard: could not start: {e.Message}"); }
}
