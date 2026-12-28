using System;
using System.IO;
using System.Diagnostics;
using System.Drawing;
using System.Text;
using System.Linq;

class LauncherTests
{
    static void Check(bool ok, string message)
    {
        if (!ok) throw new Exception(message);
    }

    static void Reject(Action action)
    {
        try { action(); } catch (ArgumentException) { return; }
        throw new Exception("Unexpectedly accepted invalid input");
    }

    public static void Main(string[] args)
    {
        if (args[0] == "--handoff" || args[0] == "--child") {
            using (var session = new PlayerInstance(args[1])) {
                Check(Environment.GetEnvironmentVariable("BOTF_INSTANCE_HANDLE") == null, "Consumed handoff");
                try {
                    using (new PlayerInstance(args[1])) throw new Exception("Duplicate accepted");
                } catch (InvalidOperationException error) {
                    Check(error.Message == PlayerInstance.AlreadyOpen, "Duplicate message");
                }
                if (args[0] == "--handoff") {
                    var start = new ProcessStartInfo(typeof(LauncherTests).Assembly.Location, "--child " + args[1]) {
                        UseShellExecute = false, CreateNoWindow = true
                    };
                    using (var child = session.Start(start)) {
                        Check(child.WaitForExit(10000) && child.ExitCode == 0, "Game handoff");
                    }
                }
            }
            return;
        }
        var releases = Encoding.UTF8.GetBytes(
            @"[{""tag_name"":""installer-v9.0.0"",""draft"":true},{""tag_name"":""other-v1""}," +
            @"{""tag_name"":""installer-v0.2.9""},{""tag_name"":""installer-v0.2.10"",""prerelease"":true}]");
        var newest = Updates.Newest(new MemoryStream(releases), new Version("0.2.8"));
        Check(newest.prerelease && newest.tag_name == "installer-v0.2.10", "Numeric release order");
        Check(Updates.Newest(new MemoryStream(releases), new Version("0.2.10")) == null, "No downgrade");
        Check(Updates.Number("installer-v0.2.12/other") == null, "Refuse invalid tags");
        try { Updates.Package(newest); throw new Exception("Accepted missing asset"); }
        catch (InvalidDataException) {}
        var asset = new Updates.Asset {
            name = "Bonds-of-the-Force-Installer-Windows-v0.2.10.zip", size = 3,
            digest = "sha256:ba7816bf8f01cfea414140de5dae2223b00361a396177a9cb410ff61f20015ad"
        };
        newest.assets = new[] {asset};
        Updates.Verify(new MemoryStream(Encoding.ASCII.GetBytes("abc")), Updates.Package(newest));
        foreach (var invalid in new[] {"ab", "abd"}) {
            try { Updates.Verify(new MemoryStream(Encoding.ASCII.GetBytes(invalid)), asset);
                  throw new Exception("Accepted corrupt download"); }
            catch (InvalidDataException) {}
        }
        asset.digest = null;
        try { Updates.Package(newest); throw new Exception("Accepted missing digest"); }
        catch (InvalidDataException) {}
        string root = args[0];
        string image = Path.Combine(root, "banner.jpg");
        using (var source = new Bitmap(4, 3)) source.Save(image, System.Drawing.Imaging.ImageFormat.Jpeg);
        using (var banner = Launcher.LoadBanner(image)) {
            File.Delete(image);
            Check(banner.Width == 4 && banner.Height == 3, "Banner detached from file");
        }
        string exe = Path.Combine(root, "game folder", "engine.exe");
        var request = Launcher.FirewallRequest(exe, 29001, "private");
        Check(request.FileName == Path.Combine(Environment.SystemDirectory, "netsh.exe"), "System utility");
        Check(request.Verb == "runas" && request.UseShellExecute, "Visible administrator consent");
        // Hosted runners can supply an 8.3 TEMP path. Windows expands it when
        // the request resolves the executable to its absolute path.
        Check(request.Arguments.EndsWith("dir=in action=allow program=\"" + Path.GetFullPath(exe) +
            "\" protocol=UDP localport=29001 profile=private"), "Scoped rule");
        Reject(() => Launcher.FirewallRequest(exe, 0, "private"));
        Reject(() => Launcher.FirewallRequest(exe, 65536, "private"));
        Reject(() => Launcher.FirewallRequest(exe, 27015, "any"));
        var rule = new { Enabled = true, Direction = 1, Action = 1, Protocol = 17, Profiles = 2,
            LocalPorts = "29001", ApplicationName = exe, RemoteAddresses = "*", LocalAddresses = "*",
            RemotePorts = "*", InterfaceTypes = "All", ServiceName = "" };
        Check(Launcher.Matches(rule, exe, 29001, 2), "Existing rule");
        Check(!Launcher.Matches(rule, exe, 27015, 2), "Unrelated port");
        Check(!Launcher.Matches(rule, exe, 29001, 4), "Different network");
        Check(!Launcher.Matches(rule, exe + "x", 29001, 2), "Different executable");
        Check(Launcher.Arguments("host", 29001, null, "log").Contains("--host 29001 "), "Host port");
        Check(Launcher.Arguments("join", 0, "[::1]:29001", "log").StartsWith("--join [::1]:29001 "), "Join");
        Check(!Launcher.Arguments("solo", 0, null, "log").Contains("--host"), "Solo");
        Reject(() => Launcher.Arguments("join", 0, "abc --host", "log"));
        string config = Path.Combine(root, "reone.cfg");
        File.WriteAllText(Path.Combine(root, "chitin.key"), "");
        File.WriteAllLines(config, new[] {"game=" + root, "coop-name=Alex", "width=1920", "height=1080",
            "[Game Options]", "width=1"}, Encoding.Default);
        Launcher.PrepareConfig(root);
        var first = File.ReadAllLines(config, Encoding.Default);
        Check(first.Contains("coop-name=Alex") && first.Contains("borderless=1") &&
            first.Last() == "width=1", "Preserve custom settings");
        Launcher.PrepareConfig(root);
        Check(first.SequenceEqual(File.ReadAllLines(config, Encoding.Default)), "Idempotent settings");
        Check(Launcher.FormatReleaseTitle("release v0.2.24\n") == "KotOR: Bonds of the Force - v0.2.24", "Release title");
        Check(Launcher.FormatReleaseTitle("build 60e97b1\n") == "KotOR: Bonds of the Force - 60e97b1", "Build title");
        var res = Launcher.DisplayResolution();
        Check(res.Width >= 640 && res.Height >= 480, "Physical display resolution");
    }
}
