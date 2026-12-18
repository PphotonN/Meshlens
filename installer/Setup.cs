// Meshlens Setup. Built by installer\build-installer.ps1 with the C# compiler that ships with
// Windows (.NET Framework 4.x, C# 5), so it runs on every Windows 10/11 without anything else.
// The same file is compiled twice:
//   Uninstall.exe  (/define:UNINSTALLER)  goes into the program folder
//   Meshlens-Setup-<version>.exe          carries the program and Uninstall.exe as payload.zip
//
// Per user, no administrator rights:
//   program        %LOCALAPPDATA%\Programs\Meshlens (or the folder chosen)
//   Apps entry     HKCU\Software\Microsoft\Windows\CurrentVersion\Uninstall\Meshlens → Uninstall.exe
//   Start menu     %APPDATA%\Microsoft\Windows\Start Menu\Programs\Meshlens.lnk
//   thumbnails     COM class + IThumbnailProvider handler for every format (HKCU\Software\Classes)
//   Open with      ProgID Meshlens.Model and Applications\Meshlens.exe
//   Default apps   Capabilities in HKCU\Software\Meshlens + RegisteredApplications, so Settings lists Meshlens;
//                  "default viewer" runs Meshlens.exe --make-default (free formats + Settings for the rest)
//   settings       HKCU\Software\Meshlens (language, units, window; what Setup changed, to undo it)
//
// Explorer is never restarted: that breaks virtual desktops and desktop replacements.
//
// Setup command line:     /S silent with defaults · /D=<folder> · /NOLAUNCH · /NOTHUMBS · /DEFAULT
// Uninstall command line: /S silent

using System;
using System.Collections.Generic;
using System.Diagnostics;
using System.Drawing;
using System.Globalization;
using System.IO;
using System.IO.Compression;
using System.Reflection;
using System.Runtime.InteropServices;
using System.Text;
using System.Threading;
using System.Windows.Forms;
using Microsoft.Win32;

#if UNINSTALLER
[assembly: AssemblyTitle("Meshlens Uninstall")]
#else
[assembly: AssemblyTitle("Meshlens Setup")]
#endif
[assembly: AssemblyProduct("Meshlens")]
[assembly: AssemblyCompany("PphotonN")]
[assembly: AssemblyCopyright("Copyright © PphotonN · GPL-3.0")]

namespace MeshlensSetup
{
    internal static class Program
    {
        [STAThread]
        private static int Main(string[] args)
        {
            try { SetProcessDpiAwareness(2); } catch { }
            Application.EnableVisualStyles();
            Application.SetCompatibleTextRenderingDefault(false);
#if UNINSTALLER
            bool silent = false;
            foreach (string a in args) if (a.ToUpperInvariant() == "/S") silent = true;
            return Uninstaller.Run(args, silent);
#else
            var o = new Options(args);
            if (o.Silent)
            {
                try { Installer.Install(o, null); return 0; }
                catch (Exception ex) { Console.Error.WriteLine(ex.Message); return 1; }
            }
            Application.Run(new SetupForm(o));
            return 0;
#endif
        }

        [DllImport("shcore.dll")]
        private static extern int SetProcessDpiAwareness(int value);
    }

    internal static class L
    {
        public static readonly bool Uk = CultureInfo.CurrentUICulture.TwoLetterISOLanguageName == "uk";
        public static string T(string uk, string en) { return Uk ? uk : en; }
    }

    /// <summary>Everything that is written outside the program folder, and how to take it back.</summary>
    internal static class Shell
    {
        public const string Clsid = "{615551DF-79AD-4C22-9EBF-56C1D568ABE9}";
        public const string ThumbHandler = "{e357fccd-a995-4576-b01f-234630154e96}"; // IThumbnailProvider
        public const string ProgId = "Meshlens.Model";
        public const string AppKey = @"Software\Meshlens";
        public const string BackupKey = @"Software\Meshlens\Replaced";
        public const string UninstallKey = @"Software\Microsoft\Windows\CurrentVersion\Uninstall\Meshlens";
        public const string ApprovedKey = @"Software\Microsoft\Windows\CurrentVersion\Shell Extensions\Approved";
        public const string CapabilitiesKey = @"Software\Meshlens\Capabilities";
        public const string RegisteredAppsKey = @"Software\RegisteredApplications";
        public const string ToastsKey = @"Software\Microsoft\Windows\CurrentVersion\ApplicationAssociationToasts";
        public const string Exe = "Meshlens.exe", Dll = "MeshlensThumb.dll", Uninstaller = "Uninstall.exe";

        public static readonly string[] Extensions =
        {
            ".fbx", ".glb", ".gltf", ".obj", ".dae", ".3ds", ".stl", ".ply", ".3mf", ".x", ".ms3d", ".md2", ".md3", ".md5mesh",
            ".mdl", ".smd", ".b3d", ".lwo", ".lws", ".ase", ".ac", ".off", ".iqm", ".x3d", ".pmx", ".ogex", ".cob", ".q3o", ".xgl", ".zgl",
        };

        private static RegistryKey CU { get { return Registry.CurrentUser; } }

        private static void Set(string path, string name, object value)
        {
            using (var k = CU.CreateSubKey(path)) k.SetValue(name ?? "", value);
        }

        public static string InstalledFolder()
        {
            using (var k = CU.OpenSubKey(UninstallKey))
            {
                var v = k == null ? null : k.GetValue("InstallLocation") as string;
                return string.IsNullOrEmpty(v) ? null : v;
            }
        }

        public static string InstalledVersion()
        {
            using (var k = CU.OpenSubKey(UninstallKey)) return k == null ? null : k.GetValue("DisplayVersion") as string;
        }

        public static bool ThumbnailsRegistered()
        {
            using (var k = CU.OpenSubKey(@"Software\Classes\CLSID\" + Clsid)) return k != null;
        }

        /// <summary>A thumbnail handler of another program in HKCU is remembered once, so Uninstall can put it back.</summary>
        private static void TakeHandler(string path)
        {
            using (var k = CU.OpenSubKey(path))
            {
                var old = k == null ? null : k.GetValue("") as string;
                if (!string.IsNullOrEmpty(old) && !string.Equals(old, Clsid, StringComparison.OrdinalIgnoreCase))
                    using (var b = CU.CreateSubKey(BackupKey))
                        if (b.GetValue(path) == null) b.SetValue(path, old);
            }
            Set(path, "", Clsid);
        }

        private static void GiveBackHandler(string path)
        {
            string old = null;
            using (var b = CU.OpenSubKey(BackupKey)) if (b != null) old = b.GetValue(path) as string;
            using (var k = CU.OpenSubKey(path))
            {
                if (k == null) return;
                if (!string.Equals(k.GetValue("") as string, Clsid, StringComparison.OrdinalIgnoreCase)) return; // someone else's now
            }
            if (old != null) Set(path, "", old);
            else CU.DeleteSubKeyTree(path, false);
        }

        public static void Register(string folder, string version, bool thumbnails)
        {
            string exe = Path.Combine(folder, Exe), dll = Path.Combine(folder, Dll);
            string open = "\"" + exe + "\" \"%1\"";
            string type = L.T("3D-модель", "3D model");

            Set(@"Software\Classes\" + ProgId, "", type);
            Set(@"Software\Classes\" + ProgId, "FriendlyTypeName", type);
            Set(@"Software\Classes\" + ProgId + @"\DefaultIcon", "", "\"" + exe + "\",0");
            Set(@"Software\Classes\" + ProgId + @"\shell\open\command", "", open);
            Set(@"Software\Classes\Applications\" + Exe, "FriendlyAppName", "Meshlens");
            Set(@"Software\Classes\Applications\" + Exe + @"\DefaultIcon", "", "\"" + exe + "\",0");
            Set(@"Software\Classes\Applications\" + Exe + @"\shell\open\command", "", open);

            if (thumbnails)
            {
                Set(@"Software\Classes\CLSID\" + Clsid, "", "Meshlens Thumbnail Provider");
                Set(@"Software\Classes\CLSID\" + Clsid + @"\InprocServer32", "", dll);
                Set(@"Software\Classes\CLSID\" + Clsid + @"\InprocServer32", "ThreadingModel", "Apartment");
                Set(ApprovedKey, Clsid, "Meshlens Thumbnail Provider");
                Set(@"Software\Classes\" + ProgId + @"\ShellEx\" + ThumbHandler, "", Clsid);
            }
            else UnregisterThumbnails();

            foreach (string e in Extensions)
            {
                if (thumbnails)
                {
                    TakeHandler(@"Software\Classes\" + e + @"\ShellEx\" + ThumbHandler);
                    TakeHandler(@"Software\Classes\SystemFileAssociations\" + e + @"\ShellEx\" + ThumbHandler);
                }
                Set(@"Software\Classes\" + e + @"\OpenWithProgids", ProgId, "");
                Set(@"Software\Classes\Applications\" + Exe + @"\SupportedTypes", e, "");
                Set(CapabilitiesKey + @"\FileAssociations", e, ProgId);
            }
            Set(CapabilitiesKey, "ApplicationName", "Meshlens");
            Set(CapabilitiesKey, "ApplicationDescription", L.T("Швидкий перегляд 3D-моделей", "Fast 3D model viewer"));
            Set(CapabilitiesKey, "ApplicationIcon", "\"" + exe + "\",0");
            Set(RegisteredAppsKey, "Meshlens", CapabilitiesKey);
            Set(AppKey, "InstallDir", folder);
            Set(AppKey, "Extensions", string.Join(";", Extensions));

            long size = 0;
            foreach (var f in Directory.GetFiles(folder, "*", SearchOption.AllDirectories)) size += new FileInfo(f).Length;
            using (var key = CU.CreateSubKey(UninstallKey))
            {
                string un = Path.Combine(folder, Uninstaller);
                key.SetValue("DisplayName", "Meshlens");
                key.SetValue("DisplayVersion", version);
                key.SetValue("Publisher", "PphotonN");
                key.SetValue("DisplayIcon", exe + ",0");
                key.SetValue("InstallLocation", folder);
                key.SetValue("UninstallString", "\"" + un + "\"");
                key.SetValue("QuietUninstallString", "\"" + un + "\" /S");
                key.SetValue("URLInfoAbout", "https://github.com/PphotonN/Meshlens");
                key.SetValue("EstimatedSize", (int)(size / 1024), RegistryValueKind.DWord);
                key.SetValue("NoModify", 1, RegistryValueKind.DWord);
                key.SetValue("NoRepair", 1, RegistryValueKind.DWord);
                key.SetValue("InstallDate", DateTime.Now.ToString("yyyyMMdd"));
            }
            Notify();
        }

        private static void UnregisterThumbnails()
        {
            foreach (string e in Extensions)
            {
                GiveBackHandler(@"Software\Classes\" + e + @"\ShellEx\" + ThumbHandler);
                GiveBackHandler(@"Software\Classes\SystemFileAssociations\" + e + @"\ShellEx\" + ThumbHandler);
            }
            CU.DeleteSubKeyTree(@"Software\Classes\CLSID\" + Clsid, false);
            CU.DeleteSubKeyTree(@"Software\Classes\" + ProgId + @"\ShellEx", false);
            using (var k = CU.OpenSubKey(ApprovedKey, true)) if (k != null) k.DeleteValue(Clsid, false);
        }

        public static void Unregister()
        {
            UnregisterThumbnails();
            foreach (string e in Extensions)
            {
                // a format Meshlens took as default goes back to what it had (or to nothing)
                string cls = @"Software\Classes\" + e;
                string old = null;
                using (var b = CU.OpenSubKey(BackupKey)) if (b != null) old = b.GetValue(cls) as string;
                using (var k = CU.OpenSubKey(cls, true))
                    if (k != null && string.Equals(k.GetValue("") as string, ProgId, StringComparison.OrdinalIgnoreCase))
                    {
                        if (old != null) k.SetValue("", old);
                        else k.DeleteValue("", false);
                    }
                using (var t = CU.OpenSubKey(ToastsKey, true)) if (t != null) t.DeleteValue(ProgId + "_" + e, false);
                using (var k = CU.OpenSubKey(@"Software\Classes\" + e + @"\OpenWithProgids", true))
                    if (k != null) k.DeleteValue(ProgId, false);
            }
            CU.DeleteSubKeyTree(@"Software\Classes\" + ProgId, false);
            CU.DeleteSubKeyTree(@"Software\Classes\Applications\" + Exe, false);
            using (var r = CU.OpenSubKey(RegisteredAppsKey, true)) if (r != null) r.DeleteValue("Meshlens", false);
            CU.DeleteSubKeyTree(AppKey, false);
            CU.DeleteSubKeyTree(UninstallKey, false);
            try { File.Delete(StartMenuLink); } catch { }
            Notify();
        }

        public static string StartMenuLink
        {
            get { return Path.Combine(Environment.GetFolderPath(Environment.SpecialFolder.Programs), "Meshlens.lnk"); }
        }

        /// <summary>A .lnk through the Windows Script Host shell object (present on every Windows).</summary>
        public static void Shortcut(string lnk, string exe, string workDir)
        {
            Type type = Type.GetTypeFromProgID("WScript.Shell");
            object shell = Activator.CreateInstance(type);
            try
            {
                object link = type.InvokeMember("CreateShortcut", BindingFlags.InvokeMethod, null, shell, new object[] { lnk });
                Type lt = link.GetType();
                lt.InvokeMember("TargetPath", BindingFlags.SetProperty, null, link, new object[] { exe });
                lt.InvokeMember("WorkingDirectory", BindingFlags.SetProperty, null, link, new object[] { workDir });
                lt.InvokeMember("IconLocation", BindingFlags.SetProperty, null, link, new object[] { exe + ",0" });
                lt.InvokeMember("Description", BindingFlags.SetProperty, null, link, new object[] { L.T("Перегляд 3D-моделей", "3D model viewer") });
                lt.InvokeMember("Save", BindingFlags.InvokeMethod, null, link, null);
                Marshal.FinalReleaseComObject(link);
            }
            finally { Marshal.FinalReleaseComObject(shell); }
        }

        /// <summary>Tells Explorer that associations changed; it picks up the thumbnail handler without a restart.</summary>
        public static void Notify() { SHChangeNotify(0x08000000, 0, IntPtr.Zero, IntPtr.Zero); }

        /// <summary>Asks open Meshlens windows from this folder to close, then ends what is left.</summary>
        public static void StopViewer(string folder)
        {
            foreach (var p in Process.GetProcessesByName("Meshlens"))
            {
                try
                {
                    if (!string.Equals(Path.GetDirectoryName(p.MainModule.FileName), folder.TrimEnd('\\'), StringComparison.OrdinalIgnoreCase)) continue;
                    p.CloseMainWindow();
                    if (!p.WaitForExit(5000)) { p.Kill(); p.WaitForExit(5000); }
                }
                catch { }
            }
        }

        /// <summary>
        /// Writes a file even when the old one is in use: a thumbnail DLL stays loaded in Explorer's
        /// thumbnail host, and Windows lets a loaded file be renamed but not overwritten.
        /// </summary>
        public static void Put(string path, Stream data)
        {
            if (File.Exists(path))
            {
                try { File.Delete(path); }
                catch (Exception)
                {
                    File.Move(path, path + ".old-" + DateTime.Now.Ticks.ToString("x"));
                }
            }
            using (var f = File.Create(path)) data.CopyTo(f);
        }

        /// <summary>Leftovers of files that were in use before (the next run gets them).</summary>
        public static void CleanOld(string folder)
        {
            try { foreach (var f in Directory.GetFiles(folder, "*.old-*")) { try { File.Delete(f); } catch { } } }
            catch { }
        }

        [DllImport("shell32.dll")]
        private static extern void SHChangeNotify(int eventId, int flags, IntPtr item1, IntPtr item2);
    }

#if UNINSTALLER
    internal static class Uninstaller
    {
        public static int Run(string[] args, bool silent)
        {
            string self = Application.ExecutablePath;
            string folder = Shell.InstalledFolder() ?? Path.GetDirectoryName(self);
            bool fromTemp = false;
            foreach (string a in args) if (a.ToUpperInvariant() == "/FROMTEMP") fromTemp = true;

            if (!fromTemp)
            {
                if (!silent && MessageBox.Show(L.T("Видалити Meshlens і його мініатюри в Провіднику?", "Remove Meshlens and its Explorer thumbnails?"),
                        "Meshlens", MessageBoxButtons.OKCancel, MessageBoxIcon.Question) != DialogResult.OK) return 1;
                // A running exe cannot delete its own folder: continue from a copy in %TEMP%.
                string tmp = Path.Combine(Path.GetTempPath(), "Meshlens-Uninstall-" + Guid.NewGuid().ToString("N").Substring(0, 8) + ".exe");
                File.Copy(self, tmp, true);
                var p = Process.Start(new ProcessStartInfo(tmp, "/FROMTEMP" + (silent ? " /S" : "") + " \"/D=" + folder + "\"") { UseShellExecute = false });
                if (silent) { p.WaitForExit(); return p.ExitCode; }
                return 0;
            }
            foreach (string a in args) if (a.ToUpperInvariant().StartsWith("/D=")) folder = a.Substring(3).Trim('"');

            string error = null;
            try
            {
                Shell.StopViewer(folder);
                Shell.Unregister();
                RemoveFolder(folder);
            }
            catch (Exception ex) { error = ex.Message; }

            // the temp copy removes itself a moment after it exits
            Process.Start(new ProcessStartInfo("cmd.exe", "/c ping 127.0.0.1 -n 3 > nul & del /q \"" + self + "\"")
            { CreateNoWindow = true, UseShellExecute = false, WindowStyle = ProcessWindowStyle.Hidden });

            if (!silent)
            {
                if (error != null) MessageBox.Show(L.T("Не вдалося повністю видалити Meshlens.\n\n", "Meshlens could not be removed completely.\n\n") + error, "Meshlens", MessageBoxButtons.OK, MessageBoxIcon.Warning);
                else MessageBox.Show(L.T("Meshlens видалено.", "Meshlens has been removed."), "Meshlens", MessageBoxButtons.OK, MessageBoxIcon.Information);
            }
            return error == null ? 0 : 1;
        }

        /// <summary>Only the files Setup put there; a DLL still loaded by Explorer is moved to %TEMP% instead.</summary>
        private static void RemoveFolder(string folder)
        {
            if (!Directory.Exists(folder)) return;
            string trash = Path.Combine(Path.GetTempPath(), "Meshlens-removed-" + DateTime.Now.Ticks.ToString("x"));
            foreach (var f in Directory.GetFiles(folder))
            {
                string name = Path.GetFileName(f);
                bool ours = name.Equals(Shell.Exe, StringComparison.OrdinalIgnoreCase) || name.Equals(Shell.Dll, StringComparison.OrdinalIgnoreCase)
                    || name.Equals(Shell.Uninstaller, StringComparison.OrdinalIgnoreCase) || name.Contains(".old-")
                    || name.Equals("install.json", StringComparison.OrdinalIgnoreCase) || name.Equals("LICENSE.txt", StringComparison.OrdinalIgnoreCase)
                    || name.Equals("THIRD-PARTY-NOTICES.txt", StringComparison.OrdinalIgnoreCase);
                if (!ours) continue;
                try { File.Delete(f); }
                catch
                {
                    try { Directory.CreateDirectory(trash); File.Move(f, Path.Combine(trash, name)); } catch { }
                }
            }
            try { Directory.Delete(folder, false); } catch { } // left if the user put something else there
        }
    }
#else
    internal sealed class Options
    {
        public bool Silent, Launch = true, StartMenu = true, Thumbnails = true, Default = true;
        public string Folder;
        private bool DefaultAsked;

        public Options(string[] args)
        {
            string existing = Shell.InstalledFolder();
            Folder = existing ?? Path.Combine(Environment.GetFolderPath(Environment.SpecialFolder.LocalApplicationData), "Programs", "Meshlens");
            // an update keeps the earlier choice
            if (existing != null) { Thumbnails = Shell.ThumbnailsRegistered(); Default = false; } // an update does not ask again
            foreach (string a in args)
            {
                string u = a.ToUpperInvariant();
                if (u == "/S") Silent = true;
                else if (u == "/NOLAUNCH") Launch = false;
                else if (u == "/NOTHUMBS") Thumbnails = false;
                else if (u == "/DEFAULT") DefaultAsked = true;
                else if (u.StartsWith("/D=")) Folder = Path.GetFullPath(a.Substring(3).Trim('"'));
            }
            if (Silent) { Launch = false; Default = DefaultAsked; } // silent: only when asked for
        }
    }

    internal static class Installer
    {
        public static string Version
        {
            get
            {
                using (var s = Assembly.GetExecutingAssembly().GetManifestResourceStream("version.txt"))
                using (var r = new StreamReader(s)) return r.ReadToEnd().Trim();
            }
        }

        /// <summary>Runs every step; progress (0..1, text) goes to report when there is a window.</summary>
        public static void Install(Options o, Action<double, string> report)
        {
            if (report == null) report = delegate { };
            string target = o.Folder.TrimEnd('\\');
            string old = Shell.InstalledFolder();

            report(0.05, L.T("Закриваємо Meshlens, якщо він відкритий…", "Closing Meshlens if it is open…"));
            Shell.StopViewer(target);
            Directory.CreateDirectory(target);
            Shell.CleanOld(target);

            report(0.1, L.T("Розпаковування…", "Extracting…"));
            using (var payload = Assembly.GetExecutingAssembly().GetManifestResourceStream("payload.zip"))
            using (var zip = new ZipArchive(payload, ZipArchiveMode.Read))
            {
                int done = 0, count = zip.Entries.Count;
                foreach (var entry in zip.Entries)
                {
                    string path = Path.GetFullPath(Path.Combine(target, entry.FullName));
                    if (!path.StartsWith(target + "\\", StringComparison.OrdinalIgnoreCase)) continue;
                    if (entry.FullName.EndsWith("/")) { Directory.CreateDirectory(path); continue; }
                    Directory.CreateDirectory(Path.GetDirectoryName(path));
                    using (var s = entry.Open()) Shell.Put(path, s);
                    report(0.1 + 0.75 * ++done / count, L.T("Розпаковування…", "Extracting…"));
                }
            }
            File.WriteAllText(Path.Combine(target, "install.json"),
                "{ \"version\": \"" + Version + "\", \"installed\": \"" + DateTime.UtcNow.ToString("o") + "\" }", new UTF8Encoding(false));

            report(0.9, L.T("Реєстрація…", "Registering…"));
            Shell.Register(target, Version, o.Thumbnails);
            string exe = Path.Combine(target, Shell.Exe);
            if (o.StartMenu) Shell.Shortcut(Shell.StartMenuLink, exe, target);
            else { try { File.Delete(Shell.StartMenuLink); } catch { } }
            if (o.Default)
            {
                report(0.95, L.T("Meshlens стає типовим переглядачем…", "Making Meshlens the default viewer…"));
                // the viewer does it (the same code as its settings button); formats the user gave to another
                // program can only change in Settings, which it opens on Meshlens's page
                try { using (var p = Process.Start(new ProcessStartInfo(exe, "--make-default") { UseShellExecute = false })) p.WaitForExit(15000); }
                catch { }
            }

            // installed somewhere else before: that copy is no longer registered
            if (old != null && !string.Equals(old.TrimEnd('\\'), target, StringComparison.OrdinalIgnoreCase))
            {
                foreach (string n in new[] { Shell.Exe, Shell.Dll, Shell.Uninstaller, "install.json", "LICENSE.txt", "THIRD-PARTY-NOTICES.txt" })
                {
                    try { File.Delete(Path.Combine(old, n)); } catch { }
                }
                try { Directory.Delete(old, false); } catch { }
            }

            report(1, L.T("Готово", "Done"));
            if (o.Launch) Process.Start(new ProcessStartInfo(exe) { WorkingDirectory = target, UseShellExecute = true });
        }
    }

    /// <summary>One window, laid out like a Windows 11 dialog; light or dark with the system.</summary>
    internal sealed class SetupForm : Form
    {
        private readonly Options options;
        private readonly bool dark;
        private readonly Color back, card, text, sub, accent, accentText, stroke;
        private readonly TextBox folder = new TextBox();
        private readonly CheckBox thumbnails = new CheckBox(), makeDefault = new CheckBox(), startMenu = new CheckBox(), launch = new CheckBox();
        private readonly Button install = new Button(), cancel = new Button(), browse = new Button();
        private readonly ProgressBar progress = new ProgressBar();
        private readonly Label status = new Label();
        private readonly Panel optionsPanel = new Panel();
        private bool working, finished;
        private float k = 1; // display scale: every size below is in 96-dpi pixels

        private int N(int v) { return (int)Math.Round(v * k); }
        private Rectangle R(int x, int y, int w, int h) { return new Rectangle(N(x), N(y), N(w), N(h)); }
        private Point P(int x, int y) { return new Point(N(x), N(y)); }
        private Size Z(int w, int h) { return new Size(N(w), N(h)); }

        public SetupForm(Options o)
        {
            options = o;
            dark = IsDark();
            back = dark ? Color.FromArgb(32, 32, 32) : Color.FromArgb(243, 243, 243);
            card = dark ? Color.FromArgb(43, 43, 43) : Color.White;
            text = dark ? Color.White : Color.FromArgb(27, 27, 27);
            sub = dark ? Color.FromArgb(200, 200, 200) : Color.FromArgb(96, 96, 96);
            accent = dark ? Color.FromArgb(76, 194, 255) : Color.FromArgb(0, 95, 184);
            accentText = dark ? Color.Black : Color.White;
            stroke = dark ? Color.FromArgb(60, 60, 60) : Color.FromArgb(229, 229, 229);

            string existing = Shell.InstalledVersion();
            Text = L.T("Meshlens — встановлення", "Meshlens Setup");
            Icon = Icon.ExtractAssociatedIcon(Application.ExecutablePath);
            Font = new Font("Segoe UI", 9.75f);
            FormBorderStyle = FormBorderStyle.FixedSingle;
            MaximizeBox = false;
            StartPosition = FormStartPosition.CenterScreen;
            BackColor = back;
            ForeColor = text;
            AutoScaleMode = AutoScaleMode.None;
            using (var g = CreateGraphics()) k = g.DpiX / 96f;
            ClientSize = Z(560, 460);

            var logo = new PictureBox { Image = new Icon(Icon, 64, 64).ToBitmap(), SizeMode = PictureBoxSizeMode.Zoom, Bounds = R(28, 26, 56, 56) };
            var title = new Label { Text = "Meshlens", Font = new Font("Segoe UI Variable Display", 20f, FontStyle.Bold), AutoSize = true, Location = P(95, 20), ForeColor = text };
            var subtitle = new Label
            {
                Text = L.T("Швидкий перегляд 3D-моделей і мініатюри в Провіднику", "Fast 3D model viewer with Explorer thumbnails"),
                AutoSize = true, Location = P(99, 64), ForeColor = sub,
            };
            var version = new Label
            {
                Text = L.T("Версія ", "Version ") + Installer.Version
                    + (existing != null ? L.T(" · зараз встановлено " + existing, " · installed now: " + existing) : ""),
                AutoSize = true, Location = P(99, 84), ForeColor = sub,
            };
            Controls.AddRange(new Control[] { logo, title, subtitle, version });

            optionsPanel.Bounds = R(24, 118, 512, 256);
            optionsPanel.BackColor = card;
            optionsPanel.Paint += (s, e) => { using (var pen = new Pen(stroke)) e.Graphics.DrawRectangle(pen, 0, 0, optionsPanel.Width - 1, optionsPanel.Height - 1); };
            Controls.Add(optionsPanel);

            var folderLabel = new Label { Text = L.T("Папка програми", "Program folder"), AutoSize = true, Location = P(18, 16), ForeColor = text, BackColor = card };
            folder.Text = o.Folder;
            folder.Bounds = R(20, 42, 370, 28);
            folder.BorderStyle = BorderStyle.FixedSingle;
            folder.BackColor = dark ? Color.FromArgb(55, 55, 55) : Color.FromArgb(251, 251, 251);
            folder.ForeColor = text;
            Style(browse, false);
            browse.Text = L.T("Змінити…", "Change…");
            browse.Bounds = R(398, 40, 96, 30);
            browse.Click += delegate { Browse(); };
            optionsPanel.Controls.AddRange(new Control[] { folderLabel, folder, browse });

            Check(thumbnails, L.T("Мініатюри 3D-моделей у Провіднику", "3D model thumbnails in Explorer"), o.Thumbnails, 86);
            Check(makeDefault, L.T("Відкривати 3D-файли в Meshlens (типовий переглядач)", "Open 3D files in Meshlens (default viewer)"), o.Default, 116);
            Check(startMenu, L.T("Ярлик у меню «Пуск»", "Shortcut in the Start menu"), o.StartMenu, 146);
            Check(launch, L.T("Запустити Meshlens після встановлення", "Start Meshlens when done"), o.Launch, 176);
            optionsPanel.Controls.Add(new Label
            {
                Text = L.T("Без прав адміністратора · лише для вашого облікового запису", "No administrator rights · for your account only"),
                AutoSize = true, Location = P(18, 220), ForeColor = sub, BackColor = card,
            });

            progress.Bounds = R(24, 388, 512, 6);
            progress.Visible = false;
            status.Bounds = R(24, 402, 286, 52);
            status.ForeColor = sub;
            Controls.AddRange(new Control[] { progress, status });

            Style(install, true);
            install.Text = existing != null ? L.T("Оновити", "Update") : L.T("Встановити", "Install");
            install.Bounds = R(316, 408, 120, 34);
            install.Click += delegate { if (finished) Close(); else Start(); };
            Style(cancel, false);
            cancel.Text = L.T("Скасувати", "Cancel");
            cancel.Bounds = R(444, 408, 92, 34);
            cancel.Click += delegate { Close(); };
            Controls.AddRange(new Control[] { install, cancel });
            AcceptButton = install;
            ActiveControl = install;
            CancelButton = cancel;
        }

        protected override void OnHandleCreated(EventArgs e)
        {
            base.OnHandleCreated(e);
            int on = dark ? 1 : 0;
            try { DwmSetWindowAttribute(Handle, 20, ref on, 4); } catch { } // dark title bar
        }

        protected override void OnFormClosing(FormClosingEventArgs e)
        {
            if (working) e.Cancel = true; // never half-installed
            base.OnFormClosing(e);
        }

        private void Check(CheckBox box, string label, bool value, int y)
        {
            box.Text = label;
            box.Checked = value;
            box.AutoSize = true;
            box.Location = P(20, y);
            box.ForeColor = text;
            box.BackColor = card;
            box.FlatStyle = FlatStyle.Standard; // System would draw the text black on the dark card
            optionsPanel.Controls.Add(box);
        }

        private void Style(Button b, bool primary)
        {
            b.FlatStyle = FlatStyle.Flat;
            b.FlatAppearance.BorderColor = primary ? accent : stroke;
            b.FlatAppearance.BorderSize = 1;
            b.BackColor = primary ? accent : (dark ? Color.FromArgb(55, 55, 55) : Color.FromArgb(251, 251, 251));
            b.ForeColor = primary ? accentText : text;
            b.UseVisualStyleBackColor = false;
            b.Cursor = Cursors.Default;
        }

        private void Browse()
        {
            using (var d = new FolderBrowserDialog { Description = L.T("Куди встановити Meshlens", "Where to install Meshlens"), SelectedPath = folder.Text })
            {
                if (d.ShowDialog(this) == DialogResult.OK)
                    folder.Text = Path.GetFileName(d.SelectedPath).Equals("Meshlens", StringComparison.OrdinalIgnoreCase) ? d.SelectedPath : Path.Combine(d.SelectedPath, "Meshlens");
            }
        }

        private void Start()
        {
            options.Folder = folder.Text.Trim();
            options.Thumbnails = thumbnails.Checked;
            options.Default = makeDefault.Checked;
            options.StartMenu = startMenu.Checked;
            options.Launch = launch.Checked;
            try { options.Folder = Path.GetFullPath(options.Folder); }
            catch { MessageBox.Show(this, L.T("Папку вказано неправильно.", "The folder is not valid."), Text, MessageBoxButtons.OK, MessageBoxIcon.Warning); return; }

            working = true;
            optionsPanel.Enabled = install.Enabled = cancel.Enabled = false;
            progress.Visible = true;
            var worker = new Thread(delegate ()
            {
                string error = null;
                try { Installer.Install(options, (p, s) => BeginInvoke(new Action(delegate { progress.Value = (int)(p * 100); status.Text = s; }))); }
                catch (Exception ex) { error = ex.Message; }
                BeginInvoke(new Action(delegate { Done(error); }));
            });
            worker.IsBackground = true;
            worker.Start();
        }

        private void Done(string error)
        {
            working = false;
            if (error != null)
            {
                progress.Visible = false;
                status.Text = "";
                optionsPanel.Enabled = install.Enabled = cancel.Enabled = true;
                MessageBox.Show(this, L.T("Не вдалося встановити Meshlens.\n\n", "Meshlens could not be installed.\n\n") + error, Text, MessageBoxButtons.OK, MessageBoxIcon.Error);
                return;
            }
            finished = true;
            progress.Value = 100;
            status.Text = L.T("Meshlens встановлено. Видалити його можна в Параметри → Програми.", "Meshlens is installed. Remove it in Settings → Apps.");
            install.Text = L.T("Готово", "Done");
            install.Enabled = true;
            cancel.Visible = false;
        }

        private static bool IsDark()
        {
            using (var key = Registry.CurrentUser.OpenSubKey(@"Software\Microsoft\Windows\CurrentVersion\Themes\Personalize"))
            {
                object v = key == null ? null : key.GetValue("AppsUseLightTheme");
                return v is int && (int)v == 0;
            }
        }

        [DllImport("dwmapi.dll")]
        private static extern int DwmSetWindowAttribute(IntPtr hwnd, int attribute, ref int value, int size);
    }
#endif
}
