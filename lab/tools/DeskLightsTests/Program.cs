// Offline checks for the desk lights helper: scene parsing (all or nothing) and rendering. No device needed.
using DeskLights;
using GalleonLink;

int fail = 0;
void Expect(string name, bool ok) { Console.WriteLine($"{(ok ? "ok  " : "FAIL")} {name}"); if (!ok) fail++; }
bool Rejects(string line) { try { Protocol.Parse(line); return false; } catch (SceneException) { return true; } }

const string Nulls = "null,null,null,null,null,null,null,null,null,null,null";
string SceneJson(string fkeys = $"[{{\"color\":\"#2563eb\",\"effect\":\"steady\"}},{Nulls}]", string dial = "{\"color\":\"#f59e0b\",\"effect\":\"steady\"}",
    string typing = "{\"glow\":\"#ffffff\",\"fadeMs\":350}", string extra = "", string @base = "\"#172554\"") =>
    $"{{\"type\":\"scene\",\"seq\":12,\"base\":{@base},\"fkeys\":{fkeys},\"leftDial\":{dial},\"typing\":{typing}{extra}}}";

// Parsing: the happy path.
var (kind, scene) = Protocol.Parse(SceneJson());
Expect("scene parses", kind == Protocol.Kind.Scene && scene is not null);
Expect("scene: seq, base, F1, dial, glow", scene!.Seq == 12 && scene.Base == Rgb.Hex("#172554") && scene.FKeys[0] == new Zone(Rgb.Hex("#2563eb"), Effect.Steady)
    && scene.FKeys[1] is null && scene.LeftDial.Effect == Effect.Steady && scene.Glow == Rgb.Hex("#ffffff") && scene.FadeMs == 350);
Expect("hello protocol 2", Protocol.Parse("{\"type\":\"hello\",\"client\":\"streamdeck-info\",\"protocol\":2}").kind == Protocol.Kind.Hello);
Expect("hello protocol 1", Protocol.Parse("{\"type\":\"hello\",\"client\":\"streamdeck-info\",\"protocol\":1}").kind == Protocol.Kind.Hello);
Expect("heartbeat", Protocol.Parse("{\"type\":\"heartbeat\"}").kind == Protocol.Kind.Heartbeat);
Expect("unknown type is ignored, not an error", Protocol.Parse("{\"type\":\"future-thing\"}").kind == Protocol.Kind.Unknown);
Expect("dial off needs no color", Protocol.Parse(SceneJson(dial: "{\"effect\":\"off\"}")).scene!.LeftDial.Effect == Effect.Off);
Expect("F-key pulse", Protocol.Parse(SceneJson(fkeys: $"[{{\"color\":\"#ef4444\",\"effect\":\"pulse\"}},{Nulls}]")).scene!.FKeys[0]!.Effect == Effect.Pulse);
Expect("fadeMs 0 allowed (glow off)", Protocol.Parse(SceneJson(typing: "{\"glow\":\"#ffffff\",\"fadeMs\":0}")).scene!.FadeMs == 0);

// Parsing: everything that must be rejected whole.
Expect("rejects: not JSON", Rejects("{scene"));
Expect("rejects: no type", Rejects("{\"seq\":1}"));
Expect("rejects: hello protocol 3", Rejects("{\"type\":\"hello\",\"protocol\":3}"));
Expect("rejects: hello protocol 0 / missing / fractional", Rejects("{\"type\":\"hello\",\"protocol\":0}") && Rejects("{\"type\":\"hello\"}") && Rejects("{\"type\":\"hello\",\"protocol\":1.5}"));
Expect("rejects: 11 fkeys", Rejects(SceneJson(fkeys: $"[{Nulls}]")));
Expect("rejects: 13 fkeys", Rejects(SceneJson(fkeys: $"[null,null,{Nulls}]")));
Expect("rejects: bad base color", Rejects(SceneJson(@base: "\"#12345\"")));
Expect("rejects: base color without #", Rejects(SceneJson(@base: "\"1234567\"")));
Expect("rejects: non-hex color", Rejects(SceneJson(@base: "\"#gggggg\"")));
Expect("rejects: F-key effect off", Rejects(SceneJson(fkeys: $"[{{\"color\":\"#2563eb\",\"effect\":\"off\"}},{Nulls}]")));
Expect("rejects: unknown effect", Rejects(SceneJson(dial: "{\"color\":\"#f59e0b\",\"effect\":\"strobe\"}")));
Expect("rejects: dial steady without color", Rejects(SceneJson(dial: "{\"effect\":\"steady\"}")));
Expect("rejects: unknown zone field", Rejects(SceneJson(extra: ",\"bogus\":1")));
Expect("rejects: fadeMs over 3000", Rejects(SceneJson(typing: "{\"glow\":\"#ffffff\",\"fadeMs\":5000}")));
Expect("rejects: negative fadeMs", Rejects(SceneJson(typing: "{\"glow\":\"#ffffff\",\"fadeMs\":-1}")));
Expect("rejects: missing typing", Rejects("{\"type\":\"scene\",\"seq\":1,\"base\":\"#000000\",\"fkeys\":[null," + Nulls + "],\"leftDial\":{\"effect\":\"off\"}}"));
Expect("rejects: fkeys entry not an object", Rejects(SceneJson(fkeys: $"[\"#2563eb\",{Nulls}]")));
Expect("rejects: over 64 KiB", Rejects(new string(' ', Protocol.MaxLine + 1)));

// Rendering.
var t0 = TimeSpan.FromSeconds(100);
var noPresses = new Dictionary<byte, TimeSpan>();
var frame = Renderer.KeyFrame(scene, noPresses, t0);
Rgb At(byte[] f, int led) => new(f[2 + 3 * led], f[3 + 3 * led], f[4 + 3 * led]);
Expect("render: F1 (0x3A) gets its color", At(frame, 0x3A) == Rgb.Hex("#2563eb"));
Expect("render: F2 (null) gets the base", At(frame, 0x3B) == Rgb.Hex("#172554"));
Expect("render: a letter gets the base", At(frame, 0x04) == Rgb.Hex("#172554"));
Expect("render: F12 is LED 0x45", Renderer.F1 + 11 == 0x45);
Expect("render: steady scene isn't animating", !Renderer.KeysAnimating(scene, noPresses, t0));

var press = new Dictionary<byte, TimeSpan> { [0x04] = t0 };
Expect("glow: pressed key is the glow color at once", At(Renderer.KeyFrame(scene, press, t0), 0x04) == Rgb.Hex("#ffffff"));
var half = At(Renderer.KeyFrame(scene, press, t0 + TimeSpan.FromMilliseconds(175)), 0x04);
Expect("glow: halfway through the fade it's halfway back", half.R is > 130 and < 145);
Expect("glow: after the fade it's the base again", At(Renderer.KeyFrame(scene, press, t0 + TimeSpan.FromMilliseconds(350)), 0x04) == Rgb.Hex("#172554"));
Expect("glow: animating while fading, not after", Renderer.KeysAnimating(scene, press, t0 + TimeSpan.FromMilliseconds(100)) && !Renderer.KeysAnimating(scene, press, t0 + TimeSpan.FromMilliseconds(400)));
var onF1 = new Dictionary<byte, TimeSpan> { [0x3A] = t0 };
Expect("glow: fades back to the F-key color, not the base", At(Renderer.KeyFrame(scene, onF1, t0 + TimeSpan.FromMilliseconds(349)), 0x3A).B > 0xE0);
var off = scene with { FadeMs = 0 };
Expect("glow: fadeMs 0 draws no glow", At(Renderer.KeyFrame(off, press, t0), 0x04) == Rgb.Hex("#172554"));
Expect("glow: a press on a non-LED index is ignored", Renderer.KeyFrame(scene, new Dictionary<byte, TimeSpan> { [200] = t0 }, t0).Length == 440);

var pulsing = scene with { FKeys = [new Zone(Rgb.Hex("#ef4444"), Effect.Pulse), .. new Zone?[11]] };
Expect("pulse: full brightness at the start of a period", At(Renderer.KeyFrame(pulsing, noPresses, TimeSpan.FromSeconds(10)), 0x3A) == Rgb.Hex("#ef4444"));
Expect("pulse: 35% halfway", At(Renderer.KeyFrame(pulsing, noPresses, TimeSpan.FromSeconds(10.5)), 0x3A) == Renderer.Scale(Rgb.Hex("#ef4444"), 0.35));
Expect("pulse: animating", Renderer.KeysAnimating(pulsing, noPresses, t0));
Expect("dial: off is dark", Renderer.Dial(new Zone(Rgb.Black, Effect.Off), scene, t0) == Rgb.Black);
Expect("dial: steady is its color", Renderer.Dial(new Zone(Rgb.Hex("#f59e0b"), Effect.Steady), scene, t0) == Rgb.Hex("#f59e0b"));


// ---- Protocol v2 ----
Expect("v1 scene: v2 fields take their defaults", scene.RightDial.Effect == Effect.Off && scene.Copilot is null && scene.Strip is null
    && scene.KeysLevel == 1.0 && scene.Mouse is null);
string Nulls16(int n) => string.Join(",", Enumerable.Repeat("null", n));
var strip16 = $"[\"#ff0000\",{Nulls16(14)},\"#00ff00\"]";
var v2 = Protocol.Parse(SceneJson(extra: $",\"rightDial\":{{\"color\":\"#f59e0b\",\"effect\":\"breathe\"}},\"copilot\":{{\"color\":\"#ef4444\",\"effect\":\"pulse\"}}," +
    $"\"strip\":{strip16},\"keysLevel\":0.4,\"mouse\":{{\"color\":\"#ff0000\",\"effect\":\"blink\"}}")).scene!;
Expect("v2: rightDial breathe", v2.RightDial.Effect == Effect.Breathe && v2.RightDial.Color == Rgb.Hex("#f59e0b"));
Expect("v2: copilot pulse", v2.Copilot == new Zone(Rgb.Hex("#ef4444"), Effect.Pulse));
Expect("v2: strip parsed (first, null middle, last)", v2.Strip!.Length == 16 && v2.Strip[0] == Rgb.Hex("#ff0000") && v2.Strip[1] is null && v2.Strip[15] == Rgb.Hex("#00ff00"));
Expect("v2: keysLevel", v2.KeysLevel == 0.4);
Expect("v2: mouse blink", v2.Mouse == new Zone(Rgb.Hex("#ff0000"), Effect.Blink));
Expect("v2: null copilot, strip and mouse mean absent", Protocol.Parse(SceneJson(extra: ",\"copilot\":null,\"strip\":null,\"mouse\":null")).scene is { Copilot: null, Strip: null, Mouse: null });
Expect("v2: mouse off accepted", Protocol.Parse(SceneJson(extra: ",\"mouse\":{\"effect\":\"off\"}")).scene!.Mouse!.Effect == Effect.Off);
Expect("v2: blink on a dial is accepted (dials go dark after)", Protocol.Parse(SceneJson(dial: "{\"color\":\"#22c55e\",\"effect\":\"blink\"}")).scene!.LeftDial.Effect == Effect.Blink);
Expect("v2: F-key breathe and blink accepted", Protocol.Parse(SceneJson(fkeys: $"[{{\"color\":\"#2563eb\",\"effect\":\"breathe\"}},{{\"color\":\"#2563eb\",\"effect\":\"blink\"}},{Nulls16(10)}]")).scene!.FKeys[1]!.Effect == Effect.Blink);
Expect("v2: keysLevel bounds 0.1 and 1.0 accepted", Protocol.Parse(SceneJson(extra: ",\"keysLevel\":0.1")).scene!.KeysLevel == 0.1 && Protocol.Parse(SceneJson(extra: ",\"keysLevel\":1")).scene!.KeysLevel == 1.0);
Expect("rejects: strip with 15 entries", Rejects(SceneJson(extra: $",\"strip\":[{Nulls16(15)}]")));
Expect("rejects: strip with 17 entries", Rejects(SceneJson(extra: $",\"strip\":[{Nulls16(17)}]")));
Expect("rejects: strip not an array", Rejects(SceneJson(extra: ",\"strip\":\"#ffffff\"")));
Expect("rejects: strip entry bad color", Rejects(SceneJson(extra: $",\"strip\":[\"#12345\",{Nulls16(15)}]")));
Expect("rejects: strip entry is an object", Rejects(SceneJson(extra: $",\"strip\":[{{\"color\":\"#ffffff\",\"effect\":\"steady\"}},{Nulls16(15)}]")));
Expect("rejects: keysLevel 0.09", Rejects(SceneJson(extra: ",\"keysLevel\":0.09")));
Expect("rejects: keysLevel 1.01", Rejects(SceneJson(extra: ",\"keysLevel\":1.01")));
Expect("rejects: keysLevel 0", Rejects(SceneJson(extra: ",\"keysLevel\":0")));
Expect("rejects: keysLevel as a string", Rejects(SceneJson(extra: ",\"keysLevel\":\"0.5\"")));
Expect("rejects: keysLevel null", Rejects(SceneJson(extra: ",\"keysLevel\":null")));
Expect("rejects: rightDial null", Rejects(SceneJson(extra: ",\"rightDial\":null")));
Expect("rejects: rightDial unknown effect", Rejects(SceneJson(extra: ",\"rightDial\":{\"color\":\"#fff000\",\"effect\":\"strobe\"}")));
Expect("rejects: rightDial steady without color", Rejects(SceneJson(extra: ",\"rightDial\":{\"effect\":\"steady\"}")));
Expect("rejects: copilot a string", Rejects(SceneJson(extra: ",\"copilot\":\"#ffffff\"")));
Expect("rejects: mouse blink without color", Rejects(SceneJson(extra: ",\"mouse\":{\"effect\":\"blink\"}")));
Expect("rejects: F-key off still rejected", Rejects(SceneJson(fkeys: $"[{{\"effect\":\"off\"}},{Nulls}]")));
Expect("rejects: one bad v2 field sinks the whole scene", Rejects(SceneJson(extra: ",\"rightDial\":{\"effect\":\"off\"},\"keysLevel\":5")));

// v2 rendering. 4 s breathe cycle: 100% at 0, 20% at 2 s, 60% at 1 s.
Expect("breathe: full at the start of a cycle", Renderer.BreatheLevel(TimeSpan.FromSeconds(8)) > 0.9999);
Expect("breathe: 20% halfway", Math.Abs(Renderer.BreatheLevel(TimeSpan.FromSeconds(10)) - 0.2) < 1e-9);
Expect("breathe: 60% a quarter in", Math.Abs(Renderer.BreatheLevel(TimeSpan.FromSeconds(9)) - 0.6) < 1e-9);
var amber = Rgb.Hex("#f59e0b");
var breathing = scene with { RightDial = new Zone(amber, Effect.Breathe) };
Expect("breathe: dial colour at 20% halfway", Renderer.Dial(breathing.RightDial, breathing, TimeSpan.FromSeconds(10)) == Renderer.Scale(amber, 0.2));
Expect("breathe: animating", Renderer.DevicesAnimating(breathing, t0) && !Renderer.DevicesAnimating(scene, t0));
var bk = scene with { FKeys = [new Zone(Rgb.Hex("#ef4444"), Effect.Breathe), .. new Zone?[11]] };
Expect("breathe: F-key at 20% halfway", At(Renderer.KeyFrame(bk, noPresses, TimeSpan.FromSeconds(10)), 0x3A) == Renderer.Scale(Rgb.Hex("#ef4444"), 0.2) && Renderer.KeysAnimating(bk, noPresses, t0));

// blink: the scene arrived at 50 s.
var green = Rgb.Hex("#22c55e");
var arrive = TimeSpan.FromSeconds(50);
var blinky = Scene.Adopt(null, scene with { Seq = 30, FKeys = [new Zone(green, Effect.Blink), .. new Zone?[11]], Copilot = new Zone(green, Effect.Blink),
    LeftDial = new Zone(green, Effect.Blink), Mouse = new Zone(green, Effect.Blink) }, arrive);
Expect("blink: Adopt stamps the arrival time", blinky.ReceivedAt == arrive);
Expect("blink: F-key on at arrival", At(Renderer.KeyFrame(blinky, noPresses, arrive), 0x3A) == green);
Expect("blink: F-key still on at 599 ms", At(Renderer.KeyFrame(blinky, noPresses, arrive + TimeSpan.FromMilliseconds(599)), 0x3A) == green);
Expect("blink: F-key back to base at 600 ms", At(Renderer.KeyFrame(blinky, noPresses, arrive + TimeSpan.FromMilliseconds(600)), 0x3A) == Rgb.Hex("#172554"));
Expect("blink: copilot on, then base", At(Renderer.KeyFrame(blinky, noPresses, arrive), 0x81) == green && At(Renderer.KeyFrame(blinky, noPresses, arrive + TimeSpan.FromSeconds(1)), 0x81) == Rgb.Hex("#172554"));
Expect("blink: dial and mouse on, then dark", Renderer.Dial(blinky.LeftDial, blinky, arrive) == green && Renderer.Dial(blinky.Mouse!, blinky, arrive) == green
    && Renderer.Dial(blinky.LeftDial, blinky, arrive + TimeSpan.FromSeconds(1)) == Rgb.Black && Renderer.Dial(blinky.Mouse!, blinky, arrive + TimeSpan.FromSeconds(1)) == Rgb.Black);
Expect("blink: animating during and just after, then not", Renderer.KeysAnimating(blinky, noPresses, arrive + TimeSpan.FromMilliseconds(300))
    && Renderer.DevicesAnimating(blinky, arrive + TimeSpan.FromMilliseconds(650)) && !Renderer.KeysAnimating(blinky, noPresses, arrive + TimeSpan.FromSeconds(2)) && !Renderer.DevicesAnimating(blinky, arrive + TimeSpan.FromSeconds(2)));
Expect("blink: not on before the scene arrived", Renderer.Dial(blinky.LeftDial, blinky, arrive - TimeSpan.FromSeconds(1)) == Rgb.Black);
Expect("blink: same seq re-sent keeps the first arrival (no second blink)", Scene.Adopt(blinky, blinky with { ReceivedAt = TimeSpan.Zero }, arrive + TimeSpan.FromSeconds(5)).ReceivedAt == arrive);
Expect("blink: a new seq restarts the clock", Scene.Adopt(blinky, blinky with { Seq = 31 }, arrive + TimeSpan.FromSeconds(5)).ReceivedAt == arrive + TimeSpan.FromSeconds(5));

// copilot, strip, keysLevel.
var cop = scene with { Copilot = new Zone(Rgb.Hex("#ef4444"), Effect.Steady) };
Expect("copilot: LED 0x81 gets its colour, 0x80 and 0x82 stay base", At(Renderer.KeyFrame(cop, noPresses, t0), 0x81) == Rgb.Hex("#ef4444")
    && At(Renderer.KeyFrame(cop, noPresses, t0), 0x80) == Rgb.Hex("#172554") && At(Renderer.KeyFrame(cop, noPresses, t0), 0x82) == Rgb.Hex("#172554"));
Expect("copilot: off is dark", At(Renderer.KeyFrame(scene with { Copilot = Zone.Dark }, noPresses, t0), 0x81) == Rgb.Black);
var stripScene = scene with { Strip = [Rgb.Hex("#ff0000"), null, .. new Rgb?[13], Rgb.Hex("#0000ff")] };
var sf = Renderer.KeyFrame(stripScene, noPresses, t0);
Expect("strip: first is LED 0x82, last is 0x91, null entries stay base, neighbours untouched",
    At(sf, 0x82) == Rgb.Hex("#ff0000") && At(sf, 0x83) == Rgb.Hex("#172554") && At(sf, 0x91) == Rgb.Hex("#0000ff") && At(sf, 0x90) == Rgb.Hex("#172554"));
Expect("strip: frame is still 146 LEDs", sf.Length == 2 + 3 * 146 && Frames.Leds == 146);
var dim = scene with { KeysLevel = 0.4, FKeys = [new Zone(Rgb.Hex("#2563eb"), Effect.Steady), .. new Zone?[11]], Copilot = new Zone(Rgb.Hex("#ef4444"), Effect.Steady),
    Strip = [Rgb.Hex("#ff0000"), .. new Rgb?[15]] };
var df = Renderer.KeyFrame(dim, noPresses, t0);
Expect("keysLevel: scales the base", At(df, 0x04) == Renderer.Scale(Rgb.Hex("#172554"), 0.4));
Expect("keysLevel: does not touch F-keys, copilot or strip colours", At(df, 0x3A) == Rgb.Hex("#2563eb") && At(df, 0x81) == Rgb.Hex("#ef4444") && At(df, 0x82) == Rgb.Hex("#ff0000"));
Expect("keysLevel: strip null entries show the dimmed base", At(df, 0x83) == Renderer.Scale(Rgb.Hex("#172554"), 0.4));
Expect("keysLevel: a typing glow starts white and ends at the dimmed base", At(Renderer.KeyFrame(dim, press, t0), 0x04) == Rgb.Hex("#ffffff")
    && At(Renderer.KeyFrame(dim, press, t0 + TimeSpan.FromMilliseconds(350)), 0x04) == Renderer.Scale(Rgb.Hex("#172554"), 0.4));
Expect("keysLevel 1.0 leaves the base exactly", At(Renderer.KeyFrame(scene with { KeysLevel = 1.0 }, noPresses, t0), 0x04) == Rgb.Hex("#172554"));

// status JSON shape.
using (var st = System.Text.Json.JsonDocument.Parse(Protocol.Status("live", "ours", "idle", 12, null, 42, false)))
{
    var r = st.RootElement;
    Expect("status: v2 shape", r.GetProperty("type").GetString() == "status" && r.GetProperty("protocol").GetInt32() == 2 && r.GetProperty("keys").GetString() == "live"
        && r.GetProperty("dials").GetString() == "ours" && r.GetProperty("mouse").GetString() == "idle" && r.GetProperty("seq").GetInt64() == 12
        && r.GetProperty("error").ValueKind == System.Text.Json.JsonValueKind.Null && r.GetProperty("idleSeconds").GetInt32() == 42 && r.GetProperty("locked").ValueKind == System.Text.Json.JsonValueKind.False);
    Expect("status: exactly the nine documented fields", r.EnumerateObject().Count() == 9);
}
using (var st = System.Text.Json.JsonDocument.Parse(Protocol.Status("absent", "absent", "absent", null, "boom", 700, true)))
    Expect("status: null seq, error text, locked true", st.RootElement.GetProperty("seq").ValueKind == System.Text.Json.JsonValueKind.Null
        && st.RootElement.GetProperty("error").GetString() == "boom" && st.RootElement.GetProperty("locked").GetBoolean());
string K(int idle, bool locked = false) => Protocol.StatusKey("live", "ours", "idle", 1, null, idle, locked);
Expect("status key: idle ticking under 600 s is no change", K(5) == K(500) && K(599) == K(0));
Expect("status key: crossing 600 s either way changes it", K(599) != K(600) && K(600) != K(0) && K(600) == K(9000));
Expect("status key: lock and unlock change it", K(5) != K(5, true));

var neutral = Scene.Neutral(Rgb.Hex("#ffffff"), 500);
Expect("neutral: teal base, no F-keys, dial off, glow kept", neutral.Base == Rgb.Hex("#115e59") && neutral.FKeys.All(z => z is null)
    && neutral.LeftDial.Effect == Effect.Off && neutral.FadeMs == 500);

// ---- Keyboard off (settings.json): the helper leaves the keyboard alone, dials and mouse go on ----
// Parsing. Absent = today's behaviour. A file that exists but cannot be understood fails SAFE: keyboard off (see SettingsFile.Parse).
bool Ext(string? text) => SettingsFile.Parse(text).Keyboard == KeyboardOwner.External;
Expect("settings: absent file means driven (today's behaviour)", SettingsFile.Parse(null).Keyboard == KeyboardOwner.Driven);
Expect("settings: keyboard on means driven", !Ext("{\"keyboard\":\"on\"}"));
Expect("settings: keyboard off means external", Ext("{\"keyboard\":\"off\"}"));
Expect("settings: case and spaces tolerated, surrounding spaces", Ext("{ \"keyboard\" : \" OFF \" }") && !Ext("{\"keyboard\":\"On\"}"));
Expect("settings: a valid object without keyboard means driven; other fields are ignored", !Ext("{}") && !Ext("{\"future\":1}") && Ext("{\"future\":1,\"keyboard\":\"off\"}"));
Expect("settings: malformed JSON fails safe to external", Ext("{\"keyboard\":\"on\"") && Ext("keyboard=on") && Ext("") && Ext("   ") && Ext("{\"keyboard\":\"on\",}"));
Expect("settings: not an object fails safe to external", Ext("[]") && Ext("\"on\"") && Ext("true") && Ext("null"));
Expect("settings: wrong type or unknown value fails safe to external", Ext("{\"keyboard\":true}") && Ext("{\"keyboard\":false}") && Ext("{\"keyboard\":null}") && Ext("{\"keyboard\":1}")
    && Ext("{\"keyboard\":\"yes\"}") && Ext("{\"keyboard\":\"\"}") && Ext("{\"keyboard\":[\"on\"]}"));
Expect("settings: oversized file fails safe to external", Ext("{\"keyboard\":\"on\",\"pad\":\"" + new string('x', SettingsFile.MaxBytes) + "\"}"));
Expect("settings: every failure says why", SettingsFile.Parse("nope").Why.Contains("keyboard left alone") && SettingsFile.Parse("{\"keyboard\":\"off\"}").Why.Length > 0);

// Loading from disk, in a scratch folder under the temp directory (never %APPDATA%).
var tmp = Path.Combine(Path.GetTempPath(), "desklights-tests-" + Guid.NewGuid().ToString("N"));
try
{
    Directory.CreateDirectory(tmp);
    Expect("settings: missing file is driven", SettingsFile.Load(Path.Combine(tmp, "settings.json")).Keyboard == KeyboardOwner.Driven);
    Expect("settings: missing folder is driven", SettingsFile.Load(Path.Combine(tmp, "nope", "settings.json")).Keyboard == KeyboardOwner.Driven);
    var f = Path.Combine(tmp, "settings.json");
    File.WriteAllText(f, "{\"keyboard\":\"off\"}");
    Expect("settings: file with off is external", SettingsFile.Load(f).Keyboard == KeyboardOwner.External);
    File.WriteAllText(f, "{\"keyboard\":\"on\"}", new System.Text.UTF8Encoding(true));
    Expect("settings: file with on (and a UTF-8 BOM) is driven", SettingsFile.Load(f).Keyboard == KeyboardOwner.Driven);
    File.WriteAllText(f, "{oops");
    Expect("settings: malformed file is external", SettingsFile.Load(f).Keyboard == KeyboardOwner.External);
    File.WriteAllBytes(f, []);
    Expect("settings: empty file is external", SettingsFile.Load(f).Keyboard == KeyboardOwner.External);
    using (new FileStream(f, FileMode.Open, FileAccess.ReadWrite, FileShare.None))
        Expect("settings: a file that exists but cannot be read is external", SettingsFile.Load(f, tries: 2, retryMs: 10).Keyboard == KeyboardOwner.External);
    Expect("settings: default path is under %APPDATA%\\DeskLights", SettingsFile.DefaultPath().EndsWith(Path.Combine("DeskLights", "settings.json")));
}
finally { try { Directory.Delete(tmp, true); } catch { } }

// The keyboard path. Counters stand in for Guard, Raw Input and the HID link: keyboard off must never call them.
int guardCalls = 0, typingCalls = 0, connectCalls = 0, notes = 0, connectedCb = 0;
KeyboardSide Side(KeyboardOwner m) => new(m, () => guardCalls++, () => { typingCalls++; return new Typing(); }, () => { connectCalls++; throw new IOException("no keyboard in the test"); }, _ => notes++);
// Control: driven mode does start all three (the connect delegate fails, so there is no Keyboard object and no device is touched).
using (var cts = new CancellationTokenSource())
{
    var driven = Side(KeyboardOwner.Driven);
    driven.StartGuard(); driven.StartTyping(); driven.StartConnecting(cts.Token, () => connectedCb++);
    for (int i = 0; i < 100 && connectCalls == 0; i++) Thread.Sleep(20);
    cts.Cancel();
    Expect("driven: guard, typing glow and the keyboard link are all started", guardCalls == 1 && typingCalls == 1 && connectCalls >= 1);
    Expect("driven: no keyboard yet reads as absent, and does not say external", !driven.External && driven.State == "absent");
    driven.Dispose();
    Expect("driven: disposing releases the typing glow", Typing.Disposed == 1);
}
guardCalls = typingCalls = connectCalls = notes = 0; Typing.Disposed = 0;
using (var cts = new CancellationTokenSource())
{
    var ext = Side(KeyboardOwner.External);
    ext.StartGuard(); ext.StartTyping(); ext.StartConnecting(cts.Token, () => connectedCb++);
    Thread.Sleep(150);
    int frames = 0;
    ext.Show(() => { frames++; return new byte[440]; }, TimeSpan.FromSeconds(5)).GetAwaiter().GetResult();
    ext.Show(() => { frames++; return new byte[440]; }, TimeSpan.FromSeconds(9)).GetAwaiter().GetResult();
    cts.Cancel();
    Expect("keyboard off: Guard is never started", guardCalls == 0);
    Expect("keyboard off: Raw Input / typing glow is never registered", typingCalls == 0);
    Expect("keyboard off: the keyboard link is never opened, and never retried", connectCalls == 0 && ext.Kb is null);
    Expect("keyboard off: no frame is ever built or sent (nothing is written, nothing to release)", frames == 0);
    Expect("keyboard off: it says so in the log and nothing else", notes == 1);
    Expect("keyboard off: status keys is external", ext.External && ext.State == "external");
    Expect("keyboard off: keys never ask for the 20 fps cadence", !ext.KeysAnimating(bk, noPresses, t0) && !ext.KeysAnimating(scene, press, t0)
        && Side(KeyboardOwner.Driven).KeysAnimating(bk, noPresses, t0));
    ext.Dispose();
    Expect("keyboard off: disposing touches nothing", Typing.Disposed == 0 && connectedCb == 0);
}

// Status line with keys:"external": same nine fields as always.
using (var st = System.Text.Json.JsonDocument.Parse(Protocol.Status("external", "ours", "ours", 12, null, 42, false)))
{
    var r = st.RootElement;
    Expect("status: keys external, other fields as today", r.GetProperty("keys").GetString() == "external" && r.GetProperty("dials").GetString() == "ours"
        && r.GetProperty("mouse").GetString() == "ours" && r.GetProperty("seq").GetInt64() == 12 && r.GetProperty("idleSeconds").GetInt32() == 42
        && r.GetProperty("locked").ValueKind == System.Text.Json.JsonValueKind.False && r.EnumerateObject().Count() == 9);
}

// Scenes are validated exactly as before and still drive the dials and the mouse; the keyboard fields are parsed, then ignored.
var full = Protocol.Parse(SceneJson(extra: $",\"rightDial\":{{\"color\":\"#f59e0b\",\"effect\":\"breathe\"}},\"copilot\":{{\"color\":\"#ef4444\",\"effect\":\"pulse\"}}," +
    $"\"strip\":{strip16},\"keysLevel\":0.4,\"mouse\":{{\"color\":\"#ff0000\",\"effect\":\"steady\"}}")).scene!;
var extSide = Side(KeyboardOwner.External);
Expect("keyboard off: a full scene still parses", full.Strip is not null && full.Copilot is not null && full.FKeys[0] is not null && full.FadeMs == 350);
Expect("keyboard off: left dial, right dial and mouse render as today", Renderer.Dial(full.LeftDial, full, t0) == amber
    && Renderer.Dial(full.RightDial, full, TimeSpan.FromSeconds(10)) == Renderer.Scale(amber, 0.2) && Renderer.Dial(full.Mouse!, full, t0) == Rgb.Hex("#ff0000"));
Expect("keyboard off: a breathing dial still asks for the fast cadence, a pulsing key does not", Renderer.DevicesAnimating(full, t0) && !extSide.KeysAnimating(full, noPresses, t0));
Expect("keyboard off: a bad scene is still rejected whole", Rejects(SceneJson(fkeys: $"[{Nulls}]")) && Rejects(SceneJson(extra: ",\"keysLevel\":5")) && Rejects(SceneJson(extra: ",\"bogus\":1")));
Expect("keyboard off: hello and heartbeat still accepted", Protocol.Parse("{\"type\":\"hello\",\"protocol\":2}").kind == Protocol.Kind.Hello && Protocol.Parse("{\"type\":\"heartbeat\"}").kind == Protocol.Kind.Heartbeat);
Expect("keyboard off: the stale fallback still darkens the left dial and drops the mouse", Renderer.Dial(neutral.LeftDial, neutral, t0) == Rgb.Black && neutral.Mouse is null && neutral.RightDial.Effect == Effect.Off);

Console.WriteLine(fail == 0 ? "DESKLIGHTS SELFTEST PASSED" : $"DESKLIGHTS SELFTEST FAILED: {fail}");
return fail == 0 ? 0 : 1;

sealed class Typing : IDisposable
{
    public static int Disposed;
    public void Dispose() => Disposed++;
}
