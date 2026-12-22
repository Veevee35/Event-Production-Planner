// Copyright TSAV. All Rights Reserved.
using System;
using System.Diagnostics;
using System.IO;
using System.Reflection;
using System.Text;
static partial class Converter {
    static string BlenderPath() {
#if PORTABLE_MODEL_TOOL
        string[] choices=OperatingSystem.IsMacOS()?
            new[]{"/Applications/Blender.app/Contents/MacOS/Blender",
                Path.Combine(Environment.GetFolderPath(Environment.SpecialFolder.UserProfile),"Applications/Blender.app/Contents/MacOS/Blender")}:
            new[]{"/usr/bin/blender","/usr/local/bin/blender","/snap/bin/blender","/opt/blender/blender"};
        foreach(string path in choices)if(File.Exists(path))return path;
#else
        var root=Path.Combine(Environment.GetFolderPath(Environment.SpecialFolder.ProgramFiles),"Blender Foundation");
        if(!Directory.Exists(root))return null;
        string[] folders=Directory.GetDirectories(root,"Blender *");
        Array.Sort(folders,StringComparer.OrdinalIgnoreCase);Array.Reverse(folders);
        foreach(string folder in folders){
            var path=Path.Combine(folder,"blender.exe");
            if(File.Exists(path))return path;
        }
#endif
        return null;
    }
    static int Blender(string file,string target) {
        var exe=BlenderPath();
#if PORTABLE_MODEL_TOOL
        Require(exe!=null,"FBX, PLY, USD, ABC and BLEND require Blender in its default location. You can export GLB or OBJ instead.");
#else
        Require(exe!=null,"FBX, PLY, USD, ABC and BLEND require Blender under Program Files. You can export GLB or OBJ instead.");
#endif
        string script=Path.Combine(Path.GetTempPath(),"TSAV-Bridge-"+Guid.NewGuid().ToString("N")+".py");
        try {
            using(Stream input=Assembly.GetExecutingAssembly().GetManifestResourceStream("BlenderBridge.py"))
            using(FileStream output=File.Open(script,FileMode.CreateNew,FileAccess.Write,FileShare.None))input.CopyTo(output);
            file=Path.GetFullPath(file);
            target=Path.GetFullPath(target);
            var start=new ProcessStartInfo {
                FileName=exe,
#if !PORTABLE_MODEL_TOOL
                Arguments="--background --factory-startup --disable-autoexec --python-exit-code 1 --python \""+script+"\" -- \""+file+"\" \""+target+"\"",
#endif
                WorkingDirectory=Path.GetDirectoryName(exe),
                UseShellExecute=false,
                CreateNoWindow=true,
                WindowStyle=ProcessWindowStyle.Hidden,
                RedirectStandardOutput=true,
                RedirectStandardError=true
            };
#if PORTABLE_MODEL_TOOL
            foreach(string arg in new[]{"--background","--factory-startup","--disable-autoexec","--python-exit-code","1","--python",script,"--",file,target})
                start.ArgumentList.Add(arg);
#endif
            using(var process=new Process {StartInfo=start}){
                StringBuilder errors=new StringBuilder();
                DataReceivedEventHandler log=delegate(object source,DataReceivedEventArgs e){
                    if(e.Data!=null && e.Data.Contains("ValueError:"))lock(errors)errors.AppendLine(e.Data.Substring(e.Data.IndexOf("ValueError:")+11));
                };
                process.OutputDataReceived+=log;
                process.ErrorDataReceived+=log;
                process.Start();
                process.BeginOutputReadLine();process.BeginErrorReadLine();
                if(!process.WaitForExit(180000)){
                    process.Kill();
                    Require(false,"Conversion exceeded three minutes. Export a smaller GLB and try again.");
                }
                process.WaitForExit();
                Require(process.ExitCode==0 && File.Exists(target) && new FileInfo(target).Length>16,
                    errors.Length==0?"Blender could not convert the model. Check your installed version, or export a GLB.":errors.ToString().Trim());
            }
            return 0;
        } finally {File.Delete(script);}
    }
}
