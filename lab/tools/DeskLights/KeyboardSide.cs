// Everything the helper does to the keyboard, behind one switch. In External mode (settings: keyboard off) none of it
// happens: no Guard, no Raw Input / typing glow, no HID link, no frames, nothing to release. Dials and mouse are not
// part of this class and run the same either way. The three things it starts are passed in as delegates so tests can
// prove External mode never calls them.
using GalleonLink;

namespace DeskLights;

public sealed class KeyboardSide(KeyboardOwner owner, Action startGuard, Func<IDisposable> startTyping, Func<Task<Keyboard>> connect, Action<string> note) : IDisposable
{
    IDisposable? _typing;
    byte[]? _lastFrame;
    TimeSpan _lastSent = TimeSpan.MinValue;
    volatile Keyboard? _kb;

    public bool External => owner == KeyboardOwner.External;
    public Keyboard? Kb => _kb;

    // The `keys` value in status. "external" = another program owns the keyboard; this helper never touches it.
    public string State
    {
        get
        {
            if (External) return "external";
            var kb = _kb;
            return kb is null ? "absent" : kb.Frozen ? "frozen" : !kb.Connected ? "unplugged" : kb.Yielded ? "yielded" : "live";
        }
    }

    public void StartGuard() { if (!External) startGuard(); }

    public void StartTyping() { if (!External) _typing = startTyping(); }

    // Connect, and keep trying while the keyboard is absent (not plugged in at login).
    public void StartConnecting(CancellationToken stop, Action onConnected)
    {
        if (External) { note("keyboard: off by setting; this helper does not touch the keyboard"); return; }
        _ = Task.Run(async () =>
        {
            while (!stop.IsCancellationRequested && _kb is null)
            {
                try { _kb = await connect(); note("keyboard connected"); onConnected(); }
                catch (IOException e) { note($"keyboard: {e.Message}; retrying in 10 s"); await Task.Delay(10_000, stop).ContinueWith(_ => { }); }
            }
        });
    }

    // Send on change, and at least once a second so the keys come back by themselves after a yield or replug.
    // `makeFrame` is only called when there is a keyboard to show it on.
    public async Task Show(Func<byte[]> makeFrame, TimeSpan now)
    {
        if (External || _kb is not { } k) return;
        var frame = makeFrame();
        if ((_lastFrame is null || !frame.AsSpan().SequenceEqual(_lastFrame) || now - _lastSent > TimeSpan.FromSeconds(1)) && await k.Show(frame))
        {
            _lastFrame = frame; _lastSent = now;
        }
    }

    // Whether the keys need the 20 fps cadence. Never, when the keyboard is not ours.
    public bool KeysAnimating(Scene s, IReadOnlyDictionary<byte, TimeSpan> presses, TimeSpan now) =>
        !External && Renderer.KeysAnimating(s, presses, now);

    public void Dispose()
    {
        _kb?.Dispose();
        _typing?.Dispose();
    }
}
